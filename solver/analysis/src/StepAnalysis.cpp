#include "StepAnalysis.h"

#include "AnalysisProblemBuilder.h"
#include "ExplicitDynamicsSolver.h"
#include "FEModel.h"

#include <algorithm>
#include <stdexcept>

std::vector<StepResult> solveSteps(const FEModel &model, LinearStaticConstraintMethod constraintMethod, linalg::MatrixStorage storage,
                                   linalg::SparseSolverMethod sparseMethod) {
    if (model.steps.empty())
        throw std::invalid_argument("模型缺少分析步");

    const auto first = model.steps.begin();
    const auto last = model.steps.end();
    // 统计可求解分析步数量,排除暂不支持的模态分析步
    const auto executable =
        std::count_if(first, last, [](const AnalysisStep &step) { return step.type() != AnalysisType::Frequency; });
    // 判断是否包含显式动力分析步,找到后提前结束遍历
    const bool explicitDynamics =
        std::any_of(first, last, [](const AnalysisStep &step) { return step.type() == AnalysisType::ExplicitDynamics; });
    if (executable == 0)
        throw std::invalid_argument("当前没有可求解的分析步, 暂不支持模态求解");
    if (explicitDynamics && executable != 1)
        throw std::invalid_argument("显式动力求解目前仅支持一个动力步");

    // 判断材料库是否包含塑性材料
    const bool plastic = model.matDatabase.hasPlasticity();
    // 当前暂不支持含塑性材料的静力扰动分析
    if (plastic && std::any_of(first, last,
                               [](const AnalysisStep &step) { return step.type() == AnalysisType::Static && step.isPerturbation(); }))
        throw std::invalid_argument("暂不支持含塑性材料的静力扰动步");

    // 准备求解过程中需要的计算模型,方程组,求解器,分析状态以及结果容器

    // 计算模型构建器
    std::optional<AnalysisProblemBuilder> builder;
    std::optional<RawLinearSystem> linearSystem;
    LinearStaticSolver linearSolver;
    std::optional<AnalysisContext> nonlinearContext;
    std::vector<StepResult> results;

    // 遍历所有分析步,根据类型进行求解
    for (auto step = first; step != last; ++step) {
        if (step->type() == AnalysisType::Frequency)
            continue;  // 跳过模态分析步
        try {
            if (!builder)  // 首次构建计算模型
                builder.emplace(model);
            else  // 后续分析步复用单元和材料,仅更新分析类型及节点条件
                builder->setStepConditions(model, *step);
            // 确定当前分析步的输出字段,输出频率为0时关闭全部字段输出
            const auto fields = step->output.frequency == 0 ? ResultFields{} : step->output.fields;
            // 初始化当前分析步结果对象,结果帧数组初始为空
            StepResult result{step->name, fields, {}};
            // 局部函数,将求解器返回的节点结果和材料结果按帧合并,统一存储到当前分析步的 StepResult
            const auto appendHistory = [&](auto &frames, auto &material, double startTime) {
                if (fields.material() && material.size() != frames.size())  // 检查结果帧数量的一致性
                    throw std::logic_error("积分点结果与输出帧不匹配");
                for (std::size_t i = 0; i < frames.size(); ++i) {
                    auto &frame = result.frames.emplace_back();
                    frame.nodal = std::move(frames[i]);  // 将当前节点结果移动到目标帧中
                    frame.nodal.time -= startTime;  // 将累计分析时间转换为当前分析步的相对时间
                    if (fields.material()) {
                        frame.material = std::move(material[i]);  // 将当前材料结果移动到目标帧中
                        frame.material.time = frame.nodal.time;  // 同步节点结果与材料结果的时间
                    }
                }
            };
            // 处理显式动力分析步
            if (const auto *dynamics = std::get_if<ExplicitDynamicsStep>(&step->parameters)) {
                auto solution = ExplicitDynamicsSolver{}.solve(builder->buildExplicitDynamicsProblem(),  // 构建显式动力计算模型
                                                               step->duration,  // 当前分析步总时长
                                                               dynamics->timeIncrement,  // 指定积分时间步长,未指定时自动估算
                                                               step->output.intervals.value_or(120),  // 结果输出区间数量,默认120
                                                               fields,  // 结果输出字段
                                                               step->output.frequency  // 按积分步数指定的输出频率
                );
                appendHistory(solution.frames, solution.elasticFrames, 0.0);
            }
            // 材料非线性静力求解分支
            else if (plastic) {
                if (!nonlinearContext)  // 首次求解初始化非线性分析上下文
                    nonlinearContext.emplace(builder->buildNonlinearStaticProblem());
                const double startTime = nonlinearContext->time;
                NonlinearStaticOptions options;
                options.matrixStorage = storage;  // 切线刚度矩阵的存储方式
                options.sparseMethod = sparseMethod;  // 稀疏求解器方法
                options.duration = step->duration;  // 当前分析步的伪时间长度
                const auto &parameters = std::get<StaticStep>(step->parameters);  // 获取静力分析步参数
                if (parameters.initialIncrement)
                    options.initialIncrement = std::min(1.0, *parameters.initialIncrement / step->duration);
                if (parameters.maximumIncrement)
                    options.initialIncrement = std::min(options.initialIncrement, *parameters.maximumIncrement / step->duration);
                options.minimumIncrement = parameters.minimumIncrement ? *parameters.minimumIncrement / step->duration
                                                                       : std::min(options.minimumIncrement, options.initialIncrement);
                options.outputFrequency = step->output.frequency.value_or(1);
                options.fields = fields;
                auto solution = NonlinearStaticSolver{}.solve(*nonlinearContext,  // 上一次已收敛的计算状态
                                                              builder->nodalForces(),  // 当前分析步的目标节点载荷
                                                              builder->prescribedDisplacements(),  //	当前分析步的目标指定位移
                                                              options  // 非线性求解控制参数
                );
                appendHistory(solution.frames, solution.materialFrames, startTime);
            }
            // 线性静力求解分支
            else {
                if (!linearSystem) {
                    linearSystem = builder->buildLinearStaticSystem(storage);
                } else {
                    linearSystem->originalRhs = builder->nodalForces();
                    linearSystem->prescribedValues = builder->prescribedDisplacements();
                }
                const auto &solution = linearSolver.solve(*linearSystem,  // 原始线性方程组
                                                          LinearStaticAlgorithm::Cholesky,  // 线性静力算法枚举
                                                          constraintMethod,  //	位移约束处理方法
                                                          fields,  // 结果输出字段
                                                          sparseMethod  // 稀疏矩阵求解方法
                );
                if (fields.any()) {
                    auto &frame = result.frames.emplace_back();
                    frame.nodal.time = step->isPerturbation() ? 0.0 : step->duration;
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
