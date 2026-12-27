#include "LinearStaticSolver.h"
#include "ElementStatesManager.h"
#include "KinematicDofs.h"
#include "SparseSystemSolver.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {

struct ConstraintIndices {
    std::vector<std::size_t> freeIndices;
    std::vector<std::size_t> prescribedIndices;
};

ConstraintIndices collectConstraintIndices(const RawLinearSystem &system, std::size_t rows, std::size_t cols) {
    const auto &b = system.originalRhs;  // 原始右端项
    const auto &prescribed = system.prescribedValues;  // 约束条件
    const auto size = b.size();
    if (rows != size || cols != size || prescribed.size() != size)
        throw std::invalid_argument("Linear system and prescribed values must have matching dimensions");
    ConstraintIndices indices;
    for (std::size_t index = 0; index < size; ++index) {
        if (prescribed[index].has_value())
            indices.prescribedIndices.push_back(index);  // 约束条件索引
        else
            indices.freeIndices.push_back(index);  // 自由变量索引
    }
    return indices;
}

linalg::VectorX prescribedDisplacements(const RawLinearSystem &system, const ConstraintIndices &indices) {
    linalg::VectorX displacements(system.originalRhs.size(), 0.0);
    for (const auto dof : indices.prescribedIndices)
        displacements[dof] = *system.prescribedValues[dof];
    return displacements;
}

linalg::VectorX solveDenseByReduction(const linalg::MatrixX &A, const RawLinearSystem &system, const ConstraintIndices &indices) {
    const auto &b = system.originalRhs;
    const auto &prescribed = system.prescribedValues;
    const auto freeCount = indices.freeIndices.size();
    linalg::MatrixX reducedCoefficientMatrix(freeCount, freeCount);  // 初始化约化系数矩阵
    linalg::VectorX reducedRhs(freeCount);  // 初始化约化右端项
    for (std::size_t i = 0; i < freeCount; ++i) {
        const auto row = indices.freeIndices[i];
        reducedRhs[i] = b[row];
        for (const auto col : indices.prescribedIndices)
            reducedRhs[i] -= A(row, col) * prescribed[col].value();  // 计算约化右端项
        for (std::size_t j = 0; j < freeCount; ++j)
            reducedCoefficientMatrix(i, j) = A(row, indices.freeIndices[j]);  // 计算约化系数矩阵
    }

    const auto freeValues = linalg::solveCholesky(reducedCoefficientMatrix, reducedRhs);
    auto displacements = prescribedDisplacements(system, indices);
    for (std::size_t i = 0; i < freeCount; ++i)
        displacements[indices.freeIndices[i]] = freeValues[i];  // 自由变量解
    return displacements;
}

double penaltyCoefficient(double diagonalScale) {
    // 按原始系统的对角线量级选取罚参数, 零矩阵使用单位量级
    constexpr double penaltyMultiplier = 1e8;
    const double penalty = penaltyMultiplier * (diagonalScale == 0.0 ? 1.0 : diagonalScale);
    if (!std::isfinite(penalty))
        throw std::overflow_error("Penalty coefficient is too large");
    return penalty;
}

linalg::VectorX penaltyRhs(const RawLinearSystem &system, const std::vector<std::size_t> &prescribed, double penalty) {
    auto rhs = system.originalRhs;
    for (const auto dof : prescribed) {
        rhs[dof] += penalty * *system.prescribedValues[dof];
        if (!std::isfinite(rhs[dof]))
            throw std::overflow_error("Penalized linear system contains a non-finite value");
    }
    return rhs;
}

linalg::VectorX solveDenseByPenalty(const linalg::MatrixX &A, const RawLinearSystem &system, const ConstraintIndices &indices) {
    const auto &b = system.originalRhs;  // 原始右端项
    if (indices.prescribedIndices.empty())
        return linalg::solveCholesky(A, b);
    double diagonalScale = 0.0;
    for (std::size_t index = 0; index < A.rows(); ++index)
        diagonalScale = std::max(diagonalScale, std::abs(A(index, index)));  // 计算原始系统的对角线量级
    const double penalty = penaltyCoefficient(diagonalScale);
    auto penalizedCoefficientMatrix = A;
    for (const auto index : indices.prescribedIndices) {
        penalizedCoefficientMatrix(index, index) += penalty;
        if (!std::isfinite(penalizedCoefficientMatrix(index, index)))
            throw std::overflow_error("Penalized linear system contains a non-finite value");
    }
    return linalg::solveCholesky(penalizedCoefficientMatrix, penaltyRhs(system, indices.prescribedIndices, penalty));
}

}  // namespace

struct LinearStaticSolver::SparseFactorization {
    SparseFactorization(RawLinearSystem::SparseCoefficients coefficients, const ConstraintIndices &indices,
                        LinearStaticConstraintMethod method, linalg::SparseSolverMethod solver)
        : original(std::move(coefficients)), prescribed(indices.prescribedIndices), constraintMethod(method), sparseMethod(solver) {
        if (original->rows() == 0)
            return;
        if (prescribed.empty()) {
            factor.emplace(*original, sparseMethod).factorize(*original);
            return;
        }
        if (constraintMethod == LinearStaticConstraintMethod::Reduction) {
            if (indices.freeIndices.empty())
                return;
            const auto reduced = linalg::principalSubmatrix(*original, indices.freeIndices);
            factor.emplace(reduced, sparseMethod).factorize(reduced);
            return;
        }
        double diagonalScale = 0.0;
        for (Eigen::Index i = 0; i < original->rows(); ++i)
            diagonalScale = std::max(diagonalScale, std::abs(original->coeff(i, i)));
        penalty = penaltyCoefficient(diagonalScale);
        auto penalized = *original;
        for (const auto dof : prescribed) {
            auto &diagonal = penalized.coeffRef(dof, dof);
            diagonal += penalty;
            if (!std::isfinite(diagonal))
                throw std::overflow_error("Penalized linear system contains a non-finite value");
        }
        penalized.makeCompressed();
        factor.emplace(penalized, sparseMethod).factorize(penalized);
    }

    linalg::VectorX solve(const RawLinearSystem &system, const ConstraintIndices &indices) const {
        if (constraintMethod == LinearStaticConstraintMethod::Penalty) {
            if (!factor)
                return {};
            if (sparseMethod != linalg::SparseSolverMethod::NativePcg || prescribed.empty())
                return factor->solve(penaltyRhs(system, prescribed, penalty));
            // 以指定位移为基准求修正量，避免乘大数产生的大右端项掩盖自由自由度的残差。
            auto displacements = prescribedDisplacements(system, indices);
            auto residual = linalg::multiply(*original, displacements);
            for (std::size_t i = 0; i < residual.size(); ++i)
                residual[i] = system.originalRhs[i] - residual[i];
            const auto correction = factor->solve(residual);
            for (std::size_t i = 0; i < correction.size(); ++i)
                displacements[i] += correction[i];
            return displacements;
        }

        auto displacements = prescribedDisplacements(system, indices);
        if (!factor)
            return displacements;
        if (prescribed.empty())
            return factor->solve(system.originalRhs);
        const auto constrainedForces = linalg::multiply(*original, displacements);
        linalg::VectorX reducedRhs;
        reducedRhs.reserve(indices.freeIndices.size());
        for (const auto dof : indices.freeIndices)
            reducedRhs.push_back(system.originalRhs[dof] - constrainedForces[dof]);
        const auto reduced = factor->solve(reducedRhs);
        for (std::size_t i = 0; i < reduced.size(); ++i)
            displacements[indices.freeIndices[i]] = reduced[i];
        return displacements;
    }

    bool matches(const RawLinearSystem::SparseCoefficients &matrix, const ConstraintIndices &indices,
                 LinearStaticConstraintMethod method, linalg::SparseSolverMethod solver) const {
        return original == matrix && constraintMethod == method && sparseMethod == solver && prescribed == indices.prescribedIndices;
    }

    RawLinearSystem::SparseCoefficients original;
    std::vector<std::size_t> prescribed;
    LinearStaticConstraintMethod constraintMethod;
    linalg::SparseSolverMethod sparseMethod;
    double penalty = 0.0;
    std::optional<linalg::SparseSystemSolver> factor;
};

const linalg::SparseSystemSolver &LinearStaticSolver::prepareReduction(const RawLinearSystem &system,
                                                                     linalg::SparseSolverMethod method) {
    const auto &matrix = std::get<RawLinearSystem::SparseCoefficients>(system.originalCoefficientMatrix);
    if (!matrix)
        throw std::invalid_argument("Modal reduction requires a stiffness matrix");
    const auto indices = collectConstraintIndices(system, matrix->rows(), matrix->cols());
    if (indices.freeIndices.empty() || method == linalg::SparseSolverMethod::NativePcg)
        throw std::invalid_argument("Modal reduction requires free DOFs and a direct solver");
    constexpr auto reduction = LinearStaticConstraintMethod::Reduction;
    if (!sparseFactorization_ || !sparseFactorization_->matches(matrix, indices, reduction, method)) {
        sparseFactorization_.reset();
        sparseFactorization_ = std::make_shared<SparseFactorization>(matrix, indices, reduction, method);
    }
    return sparseFactorization_->factor.value();
}

const LinearStaticResult &LinearStaticSolver::solve(const RawLinearSystem &system, LinearStaticAlgorithm algorithm,
                                                    LinearStaticConstraintMethod constraintMethod, const ResultFields &fields,
                                                    linalg::SparseSolverMethod sparseMethod) {
    // 01. 求解线性方程
    result_.reset();
    if (algorithm != LinearStaticAlgorithm::Cholesky)
        throw std::invalid_argument("Unsupported linear static algorithm");
    if (constraintMethod != LinearStaticConstraintMethod::Reduction && constraintMethod != LinearStaticConstraintMethod::Penalty)
        throw std::invalid_argument("Unsupported linear static constraint method");
    const auto *dense = std::get_if<linalg::MatrixX>(&system.originalCoefficientMatrix);  // 获取矩阵存储方法
    const auto sparse = dense ? nullptr : std::get<RawLinearSystem::SparseCoefficients>(system.originalCoefficientMatrix);
    if (!dense && !sparse)
        throw std::invalid_argument("Sparse system requires a coefficient matrix");
    const auto indices =
        collectConstraintIndices(system, dense ? dense->rows() : sparse->rows(), dense ? dense->cols() : sparse->cols());
    linalg::VectorX displacements;
    if (dense) {
        sparseFactorization_.reset();
        displacements = constraintMethod == LinearStaticConstraintMethod::Reduction ? solveDenseByReduction(*dense, system, indices)
                                                                                    : solveDenseByPenalty(*dense, system, indices);
    } else {
        if (!sparseFactorization_ || !sparseFactorization_->matches(sparse, indices, constraintMethod, sparseMethod)) {
            sparseFactorization_.reset();
            sparseFactorization_ = std::make_shared<SparseFactorization>(sparse, indices, constraintMethod, sparseMethod);
        }
        displacements = sparseFactorization_->solve(system, indices);
    }
    // 02. 计算反应力
    const auto &b = system.originalRhs;
    LinearStaticResult result{std::move(displacements), {}};
    if (fields.reaction || fields.reactionMoment) {
        result.reactions.assign(b.size(), 0.0);
        if (sparse && !indices.prescribedIndices.empty()) {
            const auto internal = linalg::multiply(*sparse, result.displacements);
            for (const auto row : indices.prescribedIndices)
                result.reactions[row] = internal[row] - b[row];
        } else if (dense) {
            for (const auto row : indices.prescribedIndices) {
                double reaction = -b[row];
                for (std::size_t col = 0; col < b.size(); ++col)
                    reaction += (*dense)(row, col) * result.displacements[col];
                result.reactions[row] = reaction;
            }
        }
    }
    if (const auto &kinematic = system.kinematicDofs) {
        if (fields.rotation)
            result.rotations = kinematic->referenceRotations(result.displacements, false);
        if (fields.reactionMoment)
            result.reactionMoments = kinematic->referenceRotations(result.reactions, true);
        result.displacements = kinematic->expandDisplacements(result.displacements);
        if (fields.reaction)
            result.reactions = kinematic->expandReactions(result.reactions);
    } else {
        if (fields.rotation)
            result.rotations.assign(b.size(), 0.0);
        if (fields.reactionMoment)
            result.reactionMoments.assign(b.size(), 0.0);
    }
    if (!fields.reaction)
        result.reactions.clear();
    // 03. 更新材料状态
    // 线弹性全量求解无材料历史；增量材料非线性由 AnalysisContext 持有持续状态。
    if (fields.material() && !system.elementDefinitions.empty()) {
        ElementStatesManager states(system.elementDefinitions, result.displacements.size());
        states.updateTrial(result.displacements, 0.0, !fields.stress);
        states.commit();  // 提交单元状态
        result.elasticFrame = states.snapshot(0.0, fields);
    }
    result_ = std::move(result);
    return *result_;
}
