#pragma once

#include "ElasticResultFrame.h"
#include "OutputRequest.h"
#include "RawLinearSystem.h"

#include <optional>

namespace linalg {
class SparseSystemSolver;
}

/**
 * @brief 线性静力求解算法枚举
 */
enum class LinearStaticAlgorithm {
    Cholesky  // Cholesky分解
};

/**
 * @brief 线性静力求解约束条件处理方法枚举
 */
enum class LinearStaticConstraintMethod {
    Reduction,  // 约化法
    Penalty  // 惩罚法
};

/**
 * @brief 线性静力求解结果
 */
struct StaticReport {
    std::string backend, reason;
    std::size_t iterations = 0;
    double freeNorm = 0, relative = 0;
    std::string summary() const;
};

struct LinearStaticResult {
    linalg::VectorX displacements;  // 位移
    linalg::VectorX reactions;  // 支反力
    std::optional<ElasticResultFrame> elasticFrame;
    linalg::VectorX rotations;
    linalg::VectorX reactionMoments;
    StaticReport report;
};

/**
 * @brief 线性静力求解器
 */
class LinearStaticSolver {
public:
    // 供零移位模态步借用同一约化刚度分解。返回引用在下一次求解或重新分解前有效。
    const linalg::SparseSystemSolver &prepareReduction(const RawLinearSystem &system, linalg::SparseSolverMethod method);

    /**
     * @brief 求解线性静力问题
     * @param system 施加位移边界条件前的完整线性系统及各自由度的指定位移
     * @param algorithm 线性静力求解算法
     * @param constraintMethod 约束条件处理方法
     * @param fields 结果字段开关
     * @param sparseMethod 稀疏求解器方法
     * @return 求解结果
     */
    const LinearStaticResult &solve(const RawLinearSystem &system, LinearStaticAlgorithm algorithm = LinearStaticAlgorithm::Cholesky,
                                    LinearStaticConstraintMethod constraintMethod = LinearStaticConstraintMethod::Reduction,
                                    const ResultFields &fields = {true, true, true, true},
                                    linalg::SparseSolverMethod sparseMethod = linalg::SparseSolverMethod::EigenCholesky);

    /**
     * @brief 返回求解结果的引用
     */
    const std::optional<LinearStaticResult> &result() const noexcept { return result_; }

private:
    struct SparseFactorization;
    std::shared_ptr<const SparseFactorization> sparseFactorization_;

    /**
     * @brief 线性静力求解结果
     */
    std::optional<LinearStaticResult> result_;
};
