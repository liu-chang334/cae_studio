#include "StepAnalysis.h"

#include "AnalysisProblemBuilder.h"
#include "ExplicitDynamicsSolver.h"
#include "FEModel.h"
#include "PardisoSolver.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <stdexcept>
#include <utility>

namespace {

/**
 * @brief 在首次装配前检查整组分析步,保留输入顺序
 * @param model 模型
 * @return 可求解的分析步列表
 */
std::vector<const AnalysisStep *> executableSteps(const FEModel &model) {
    if (model.steps.empty())
        throw std::invalid_argument("模型缺少分析步");

    std::vector<const AnalysisStep *> steps;
    bool explicitDynamics = false;
    bool staticPerturbation = false;
    for (const auto &step : model.steps) {
        const auto type = step.type();
        steps.push_back(&step);
        if (type == AnalysisType::ExplicitDynamics)
            explicitDynamics = true;
        if (type == AnalysisType::Static && step.isPerturbation())
            staticPerturbation = true;
    }
    if (explicitDynamics && steps.size() != 1)
        throw std::invalid_argument("显式动力求解目前仅支持一个动力步");
    if (staticPerturbation && model.matDatabase.hasPlasticity())
        throw std::invalid_argument("暂不支持含塑性材料的静力扰动步");
    return steps;
}

/**
 * @brief 将求解器的累计时间转为步内时间,并同步节点帧和材料帧
 * @param result 分析结果
 * @param frames 节点帧列表
 * @param material 材料帧列表
 * @param startTime 初始时间
 */
void appendHistory(StepResult &result, std::vector<DisplacementFrame> &frames, std::vector<ElasticResultFrame> &material,
                   double startTime) {
    if (result.fields.material() && material.size() != frames.size())
        throw std::logic_error("积分点结果与输出帧不匹配");
    result.frames.reserve(frames.size());
    for (std::size_t i = 0; i < frames.size(); ++i) {
        auto &frame = result.frames.emplace_back();
        frame.nodal = std::move(frames[i]);
        frame.nodal.time -= startTime;
        if (result.fields.material()) {
            frame.material = std::move(material[i]);
            frame.material.time = frame.nodal.time;
        }
    }
}

///@brief 每次 solveSteps 独立持有分解缓存和已收敛状态,跨步复用
class StepSolver {
public:
    StepSolver(const FEModel &model, LinearStaticConstraintMethod constraintMethod, linalg::MatrixStorage storage,
               linalg::SparseSolverMethod sparseMethod)
        : model_(model), constraintMethod_(constraintMethod), storage_(storage), sparseMethod_(sparseMethod) {}

    StepResult solve(const AnalysisStep &step, const AnalysisProblem &problem) {
        StepResult result{step.name, step.output.frequency == 0 ? ResultFields{} : step.output.fields, {}};
        std::visit([&](const auto &input) { solveProblem(input, step, result); }, problem);
        return result;
    }

private:
    bool canShareReduction(const AnalysisStep &modal) const {
        if (storage_ != linalg::MatrixStorage::Sparse || constraintMethod_ != LinearStaticConstraintMethod::Reduction ||
            sparseMethod_ == linalg::SparseSolverMethod::NativePcg || modal.boundaries.empty())
            return false;
        // 只有静力步也需要相同的约束位置时，才尝试零移位。实际缓存还会核对完整自由度集合。
        for (const auto &other : model_.steps)
            if (other.type() == AnalysisType::Static &&
                std::equal(modal.boundaries.begin(), modal.boundaries.end(), other.boundaries.begin(), other.boundaries.end(),
                           [](const auto &a, const auto &b) {
                               return a.degreeOfFreedom == b.degreeOfFreedom && a.target == b.target;
                           }))
                return true;
        return false;
    }

    void solveProblem(const ModalProblem &problem, const AnalysisStep &step, StepResult &result) {
        const auto direct = sparseMethod_ == linalg::SparseSolverMethod::NativePcg ? preferredDirectSolver(model_) : sparseMethod_;
        const linalg::SparseSystemSolver *factor = nullptr;
        if (canShareReduction(step)) {
            try {
                factor = &linearSolver_.prepareReduction(problem.system, direct);
            } catch (const std::domain_error &) {
                // 约束不足时 K 可能含刚体零模态，改由模态求解器移位分解。
            }
        }
        auto modes = solveModes(problem, direct, factor);
        result.fields = {result.fields.displacement};
        if (!result.fields.displacement)
            return;
        for (auto &mode : modes) {
            auto &frame = result.frames.emplace_back();
            frame.frequency = mode.frequency;
            frame.nodal.displacements = std::move(mode.displacements);
        }
    }

    void solveProblem(const RawLinearSystem &system, const AnalysisStep &step, StepResult &result) {
        const auto &solution =
            linearSolver_.solve(system, LinearStaticAlgorithm::Cholesky, constraintMethod_, result.fields, sparseMethod_);
        result.report = solution.report;
        if (!result.fields.any())
            return;

        auto &frame = result.frames.emplace_back();
        frame.nodal.time = step.isPerturbation() ? 0.0 : step.duration;
        if (result.fields.displacement)
            frame.nodal.displacements = solution.displacements;
        frame.nodal.reactions = solution.reactions;
        frame.nodal.rotations = solution.rotations;
        frame.nodal.reactionMoments = solution.reactionMoments;
        if (solution.elasticFrame) {
            frame.material = *solution.elasticFrame;
            frame.material.time = frame.nodal.time;
        }
    }

    void solveProblem(const NonlinearStaticProblem &problem, const AnalysisStep &step, StepResult &result) {
        if (!nonlinearContext_)
            nonlinearContext_.emplace(problem);
        const double startTime = nonlinearContext_->time;
        const auto &parameters = std::get<StaticStep>(step.parameters);
        NonlinearStaticOptions options;
        options.matrixStorage = storage_;
        options.sparseMethod = sparseMethod_;
        options.duration = step.duration;
        // 输入增量是步内时间，求解器使用相对于本步时长的比例。
        if (parameters.initialIncrement)
            options.initialIncrement = std::min(1.0, *parameters.initialIncrement / step.duration);
        if (parameters.maximumIncrement)
            options.initialIncrement = std::min(options.initialIncrement, *parameters.maximumIncrement / step.duration);
        options.minimumIncrement = parameters.minimumIncrement ? *parameters.minimumIncrement / step.duration
                                                               : std::min(options.minimumIncrement, options.initialIncrement);
        options.outputFrequency = step.output.frequency.value_or(1);
        options.fields = result.fields;

        auto solution = NonlinearStaticSolver{}.solve(*nonlinearContext_, problem.loads, problem.prescribedDisplacements, options);
        appendHistory(result, solution.frames, solution.materialFrames, startTime);
    }

    void solveProblem(const ExplicitDynamicsProblem &problem, const AnalysisStep &step, StepResult &result) {
        const auto &parameters = std::get<ExplicitDynamicsStep>(step.parameters);
        auto solution = ExplicitDynamicsSolver{}.solve(problem, step.duration, parameters.timeIncrement,
                                                       step.output.intervals.value_or(120), result.fields, step.output.frequency);
        appendHistory(result, solution.frames, solution.elasticFrames, 0.0);
    }

    const FEModel &model_;
    LinearStaticConstraintMethod constraintMethod_;
    linalg::MatrixStorage storage_;
    linalg::SparseSolverMethod sparseMethod_;
    LinearStaticSolver linearSolver_;
    std::optional<AnalysisContext> nonlinearContext_;
};

}  // namespace

linalg::SparseSolverMethod preferredDirectSolver(const FEModel &model) {
    if (model.mesh.nodes.size() >= 3000 && !model.matDatabase.hasPlasticity() && linalg::PardisoSolver::available())
        return linalg::SparseSolverMethod::Pardiso;
    return linalg::SparseSolverMethod::EigenCholesky;
}

std::vector<StepResult> solveSteps(const FEModel &model, LinearStaticConstraintMethod constraintMethod, linalg::MatrixStorage storage,
                                   linalg::SparseSolverMethod sparseMethod, const StepTiming &timing) {
    const auto steps = executableSteps(model);
    if (sparseMethod == linalg::SparseSolverMethod::NativePcg && storage != linalg::MatrixStorage::Sparse)
        throw std::invalid_argument("Native PCG requires sparse storage");
    std::optional<AnalysisProblemBuilder> builder;
    StepSolver solver(model, constraintMethod, storage, sparseMethod);
    std::vector<StepResult> results;
    results.reserve(steps.size());
    for (const auto *step : steps) {
        try {
            const auto start = std::chrono::steady_clock::now();
            if (!builder)
                builder.emplace(model, storage, steps.size() == 1 && step->type() == AnalysisType::Static &&
                                sparseMethod == linalg::SparseSolverMethod::NativePcg &&
                                constraintMethod == LinearStaticConstraintMethod::Reduction);
            results.push_back(solver.solve(*step, builder->build(*step)));
            if (timing)
                timing(step->name, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
        } catch (const std::exception &error) {
            throw std::runtime_error("分析步 " + step->name + "：" + error.what());
        }
    }
    return results;
}
