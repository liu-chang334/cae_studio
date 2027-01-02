#pragma once

#include "DisplacementFrame.h"
#include "ElasticResultFrame.h"
#include "LinearStaticSolver.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

struct FEModel;

/// @brief 单帧的时间和结果
struct FieldResultFrame {
    DisplacementFrame nodal;
    ElasticResultFrame material;
    // 模态帧按阶次排列，允许零频和重频。振型采用 MASS 归一化。
    std::optional<double> frequency;
};

/// @brief 单步的结果(包含若干帧)
struct StepResult {
    std::string name;  // 分析步名
    ResultFields fields;  // 结果字段开关
    std::vector<FieldResultFrame> frames;  // 逐帧结果
    StaticReport report;  // 作业日志，不改变已有结果格式
};

// 大型线弹性模型优先使用本机可用的并行直接法。
linalg::SparseSolverMethod preferredDirectSolver(const FEModel &model);
using StepTiming = std::function<void(const std::string &stepName, double seconds)>;

/**
 * @brief 有限元分析统一入口,按模型中的顺序执行可求解步并收集结果
 * @param model 有限元模型
 * @param constraintMethod 约束处理方法
 * @param storage 矩阵存储方式
 * @param sparseMethod 稀疏求解器方法
 * @param timing 每步完成后报告步名和耗时（秒），含该步问题构建
 * @return 各分析步结果
 */
std::vector<StepResult> solveSteps(const FEModel &model, LinearStaticConstraintMethod constraintMethod,
                                   linalg::MatrixStorage storage, linalg::SparseSolverMethod sparseMethod,
                                   const StepTiming &timing = {});

inline std::vector<StepResult> solveSteps(const FEModel &model, LinearStaticConstraintMethod constraintMethod,
                                          linalg::MatrixStorage storage = linalg::MatrixStorage::Sparse) {
    return solveSteps(model, constraintMethod, storage, preferredDirectSolver(model));
}
