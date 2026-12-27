#include "ModalSolver.h"

#include "KinematicDofs.h"
#include "SparseSystemSolver.h"
#include "StiffnessAssembly.h"

#include VTK_EIGEN(Eigenvalues)

#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>

namespace {
using Eigen::Index;
using Eigen::MatrixXd;
using Eigen::VectorXd;
using linalg::SparseMatrixX;

SparseMatrixX assembleMass(const ModalProblem &problem) {
    const auto &elements = problem.system.elementDefinitions;
    auto matrix = makeStiffnessPattern(problem.physicalSize, elements);
    for (const auto &entry : elements) {
        try {
            addElementStiffness(matrix, entry.element->computeConsistentMass(), entry.globalDofs);
        } catch (const std::exception &error) {
            if (!entry.sourceId)
                throw;
            throw std::invalid_argument("单元 " + std::to_string(*entry.sourceId) + "：" + error.what());
        }
    }
    matrix.prune(0.0);
    // 对刚度和质量施加相同的 T^T A T 投影，再消去指定位移自由度。
    if (problem.system.kinematicDofs)
        matrix = problem.system.kinematicDofs->projectStiffness(matrix);
    return linalg::principalSubmatrix(matrix, problem.freeDofs);
}

struct Eigenpair {
    double value;
    VectorXd shape;
};

// 在原方程上检查 Ritz 对，舍入误差项允许刚体模态的恢复力为零。
std::vector<Eigenpair> extract(const SparseMatrixX &k, const SparseMatrixX &m, const MatrixXd &basis,
                               const MatrixXd &projection, Index size, Index count) {
    Eigen::SelfAdjointEigenSolver<MatrixXd> small(projection.topLeftCorner(size, size));
    if (small.info() != Eigen::Success)
        throw std::runtime_error("Lanczos 投影特征值分解失败");

    std::vector<Eigenpair> modes;
    for (Index i = 0; i < count; ++i) {
        VectorXd u = basis.leftCols(size) * small.eigenvectors().col(size - 1 - i);
        VectorXd mu = m * u;
        const double norm = std::sqrt(u.dot(mu));
        if (!(norm > 0.0) || !std::isfinite(norm))
            throw std::runtime_error("振型广义质量无效");
        u /= norm;
        mu /= norm;
        const VectorXd ku = k * u;
        const double lambda = u.dot(ku);
        const double roundoff = 5e-14 * (k.cwiseAbs() * u.cwiseAbs()).norm();
        const double residual = (ku - lambda * mu).norm();
        if (!std::isfinite(residual) || residual > 1e-7 * std::abs(lambda) * mu.norm() + roundoff)
            return {};
        const bool rigid = ku.norm() <= 2.0 * roundoff;
        if (!rigid && lambda < 0.0)
            throw std::runtime_error("模态分析得到负特征值，请检查模型刚度");
        modes.push_back({rigid ? 0.0 : lambda, std::move(u)});
    }
    std::sort(modes.begin(), modes.end(), [](const auto &a, const auto &b) { return a.value < b.value; });
    return modes;
}

std::vector<Eigenpair> lanczos(const SparseMatrixX &k, const SparseMatrixX &m, Index count,
                               const linalg::SparseSystemSolver &factor) {
    const Index n = k.rows();

    // 块 Lanczos 保留重根方向。按列扩展 Krylov 子空间，并作两遍完全重正交。
    const Index block = std::min<Index>(count, 8);
    const Index limit = std::min(n, std::max<Index>(96, 4 * count + 32));
    MatrixXd basis(n, limit);
    MatrixXd massBasis(n, limit);  // 缓存 M Q，供块回代、投影及两遍重正交复用
    MatrixXd projection = MatrixXd::Zero(limit, limit);
    std::mt19937 generator(42);
    std::normal_distribution<double> random;
    const auto append = [&](Index col, VectorXd v) {
        for (int attempt = 0; attempt < 3; ++attempt) {
            if (v.size() == 0 || attempt > 0)
                v = VectorXd::NullaryExpr(n, [&] { return random(generator); });
            const double initial = v.dot(m * v);
            for (int pass = 0; pass < 2 && col > 0; ++pass) {
                const VectorXd weights = massBasis.leftCols(col).transpose() * v;
                v.noalias() -= basis.leftCols(col) * weights;
            }
            massBasis.col(col).noalias() = m * v;
            const double squared = v.dot(massBasis.col(col));
            if (squared > initial * 1e-24 && std::isfinite(squared)) {
                basis.col(col) = v / std::sqrt(squared);
                massBasis.col(col) /= std::sqrt(squared);
                return;
            }
            // 不变子空间提前闭合时，从其质量正交补中补充方向。
        }
        throw std::runtime_error("Lanczos 质量正交化失败");
    };
    for (Index j = 0; j < block; ++j)
        append(j, {});

    for (Index j = 0; j < limit; j += block) {
        const Index width = std::min(block, limit - j);
        const Index size = j + width;
        const MatrixXd vectors = factor.solveBlock(massBasis.middleCols(j, width));
        projection.block(j, 0, width, size).noalias() = vectors.transpose() * massBasis.leftCols(size);
        if (size == limit || size >= 2 * count) {
            auto modes = extract(k, m, basis, projection, size, count);
            if (!modes.empty())
                return modes;
        }
        for (Index i = 0; i < width && size + i < limit; ++i)
            append(size + i, vectors.col(i));
    }
    return {};
}
}  // namespace

std::vector<NaturalMode> solveModes(const ModalProblem &problem, linalg::SparseSolverMethod method,
                                    const linalg::SparseSystemSolver *unshifted) {
    const auto &system = problem.system;
    const auto &full = std::get<RawLinearSystem::SparseCoefficients>(system.originalCoefficientMatrix);
    if (!full || method == linalg::SparseSolverMethod::NativePcg)
        throw std::invalid_argument("模态分析需要刚度矩阵及稀疏直接求解器");
    const auto mass = assembleMass(problem);
    if (!problem.modeCount || problem.modeCount > problem.freeDofs.size() || !(mass.diagonal().array() > 0.0).all())
        throw std::invalid_argument("请检查模态阶数和自由节点质量，排除无质量自由度");
    const auto stiffness = linalg::principalSubmatrix(*full, problem.freeDofs);
    const auto count = static_cast<Index>(problem.modeCount);
    std::vector<Eigenpair> pairs;
    if (unshifted)
        pairs = lanczos(stiffness, mass, count, *unshifted);
    if (pairs.empty()) {
        // 独立模态步与刚体模态保留负移位，移位分解不进入静力缓存。
        const double shift = 1e-8 * stiffness.diagonal().sum() / mass.diagonal().sum();
        const SparseMatrixX shifted = stiffness + shift * mass;
        linalg::SparseSystemSolver factor(shifted, method);
        factor.factorize(shifted);
        pairs = lanczos(stiffness, mass, count, factor);
    }
    if (pairs.empty())
        throw std::runtime_error("Lanczos 未达到特征对残差要求");
    std::vector<NaturalMode> modes;
    const auto size = system.prescribedValues.size();
    for (const auto &pair : pairs) {
        linalg::VectorX u(size, 0.0);
        for (std::size_t j = 0; j < problem.freeDofs.size(); ++j)
            u[problem.freeDofs[j]] = pair.shape[static_cast<Index>(j)];
        if (system.kinematicDofs)
            u = system.kinematicDofs->expandDisplacements(u);
        modes.push_back({std::sqrt(pair.value) / (2.0 * std::acos(-1.0)), std::move(u)});
    }
    return modes;
}
