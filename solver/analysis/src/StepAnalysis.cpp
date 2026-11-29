#include "StepAnalysis.h"

#include "AnalysisProblemBuilder.h"
#include "ExplicitDynamicsSolver.h"
#include "FEModel.h"

#include <algorithm>
#include <stdexcept>

std::vector<StepResult> solveSteps(const FEModel &model, LinearStaticConstraintMethod constraintMethod, linalg::MatrixStorage storage,
                                  linalg::SparseSolverMethod sparseMethod) {
    AnalysisStep implicitStep;
    implicitStep.name = "Step-1";
    implicitStep.type = model.analysisType;
    implicitStep.explicitDynamics = model.explicitDynamicsStep;
    implicitStep.loads = model.loads;
    implicitStep.boundaries = model.boundaries;
    const auto first = model.steps.empty() ? &implicitStep : model.steps.data();
    const auto count = model.steps.empty() ? 1 : model.steps.size();
    const auto last = first + count;
    const auto executable = std::count_if(first, last, [](const AnalysisStep &step) { return step.type != AnalysisType::Frequency; });
    const bool explicitDynamics = std::any_of(first, last, [](const AnalysisStep &step) {
        return step.type == AnalysisType::ExplicitDynamics;
    });
    if (executable == 0)
        throw std::invalid_argument("当前没有可求解的分析步，暂不支持模态求解");
    if (explicitDynamics && executable != 1)
        throw std::invalid_argument("显式动力求解目前仅支持一个动力步");
    const bool plastic = std::any_of(model.materials.begin(), model.materials.end(),
                                     [](const MaterialData &material) { return material.plasticity.has_value(); });
    if (plastic && std::any_of(first, last, [](const AnalysisStep &step) {
            return step.type == AnalysisType::Static && step.perturbation;
        }))
        throw std::invalid_argument("暂不支持含塑性材料的静力扰动步");

    AnalysisProblemBuilder builder(model);
    std::optional<RawLinearSystem> linearSystem;
    LinearStaticSolver linearSolver;
    std::optional<AnalysisContext> nonlinearContext;
    std::vector<StepResult> results;
    for (auto step = first; step != last; ++step) {
        if (step->type == AnalysisType::Frequency)
            continue;
        try {
            builder.setStepConditions(model, *step);
            const auto fields = step->output.frequency == 0 ? ResultFields{} : step->output.fields;
            StepResult result{step->name, fields, {}};
            const auto appendHistory = [&](auto &frames, auto &material, double startTime) {
                if (fields.material() && material.size() != frames.size())
                    throw std::logic_error("积分点结果与输出帧不匹配");
                for (std::size_t i = 0; i < frames.size(); ++i) {
                    auto &frame = result.frames.emplace_back();
                    frame.nodal = std::move(frames[i]);
                    frame.nodal.time -= startTime;
                    if (fields.material()) {
                        frame.material = std::move(material[i]);
                        frame.material.time = frame.nodal.time;
                    }
                }
            };
            if (step->type == AnalysisType::ExplicitDynamics) {
                auto solution = ExplicitDynamicsSolver{}.solve(builder.buildExplicitDynamicsProblem(), step->explicitDynamics.value(),
                                                                step->output.intervals.value_or(120), fields, step->output.frequency);
                appendHistory(solution.frames, solution.elasticFrames, 0.0);
            } else if (plastic) {
                if (!nonlinearContext)
                    nonlinearContext.emplace(builder.buildNonlinearStaticProblem());
                const double startTime = nonlinearContext->time;
                NonlinearStaticOptions options;
                options.matrixStorage = storage;
                options.sparseMethod = sparseMethod;
                options.duration = step->duration;
                if (step->initialIncrement)
                    options.initialIncrement = std::min(1.0, *step->initialIncrement / step->duration);
                if (step->maximumIncrement)
                    options.initialIncrement = std::min(options.initialIncrement, *step->maximumIncrement / step->duration);
                options.minimumIncrement = step->minimumIncrement ? *step->minimumIncrement / step->duration
                                                                   : std::min(options.minimumIncrement, options.initialIncrement);
                options.outputFrequency = step->output.frequency.value_or(1);
                options.fields = fields;
                auto solution = NonlinearStaticSolver{}.solve(*nonlinearContext, builder.nodalForces(),
                                                              builder.prescribedDisplacements(), options);
                appendHistory(solution.frames, solution.materialFrames, startTime);
            } else {
                if (!linearSystem) {
                    linearSystem = builder.buildLinearStaticSystem(storage);
                } else {
                    linearSystem->originalRhs = builder.nodalForces();
                    linearSystem->prescribedValues = builder.prescribedDisplacements();
                }
                const auto &solution = linearSolver.solve(*linearSystem, LinearStaticAlgorithm::Cholesky, constraintMethod, fields,
                                                          sparseMethod);
                if (fields.any()) {
                    auto &frame = result.frames.emplace_back();
                    frame.nodal.time = step->perturbation ? 0.0 : step->duration;
                    if (fields.displacement)
                        frame.nodal.displacements = solution.displacements;
                    frame.nodal.reactions = solution.reactions;
                    frame.nodal.rotations = solution.rotations;
                    frame.nodal.reactionMoments = solution.reactionMoments;
                    if (solution.elasticFrame) {
                        frame.material = *solution.elasticFrame;
                        frame.material.time = frame.nodal.time;
                    }
                }
            }
            results.push_back(std::move(result));
        } catch (const std::exception &error) {
            throw std::runtime_error("分析步 " + step->name + "：" + error.what());
        }
    }
    return results;
}
