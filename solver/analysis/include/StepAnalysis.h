#pragma once

#include "DisplacementFrame.h"
#include "ElasticResultFrame.h"
#include "LinearStaticSolver.h"

#include <string>
#include <vector>

struct FEModel;

/// @brief 单帧的时间和结果
struct FieldResultFrame {
    DisplacementFrame nodal;
    ElasticResultFrame material;
};

/// @brief 单步的结果(包含若干帧)
struct StepResult {
    std::string name;  // 分析步名
    ResultFields fields;  // 结果字段开关
    std::vector<FieldResultFrame> frames;  // 逐帧结果
};

/**
 * @brief 有限元分析统一入口,按模型中的顺序执行可求解步并收集结果
 * @param model 有限元模型
 * @param constraintMethod 约束处理方法
 * @param storage 矩阵存储方式
 * @param sparseMethod 稀疏求解器方法
 * @return 各分析步结果
 */
std::vector<StepResult> solveSteps(const FEModel &model, LinearStaticConstraintMethod constraintMethod,
                                   linalg::MatrixStorage storage = linalg::MatrixStorage::Sparse,
                                   linalg::SparseSolverMethod sparseMethod = linalg::SparseSolverMethod::EigenCholesky);
