#include "NativeSparsePcg.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <sstream>
#include <stdexcept>

namespace linalg {
void NativeSparsePcg::factorize(const Csr &matrix) {
    auto n = matrix.size();
    scaling_.resize(n);
    rowOffsets_.assign(1, 0);
    values_.clear();
    columns_.clear();
    for (std::size_t i = 0; i < n; ++i) {
        double d = matrix.get(i, i);
        if (!(d > 0 && std::isfinite(d)))
            throw std::domain_error("Native PCG requires a finite positive diagonal");
        scaling_[i] = 1 / std::sqrt(d);
    }
    for (std::size_t i = 0; i < n; ++i) {
        matrix.row(i, [&](auto j, double a) {
            if (std::abs((a - matrix.get(j, i)) * scaling_[i] * scaling_[j]) > 1e-10)
                throw std::domain_error("Native PCG requires symmetric stiffness");
            if (j < i) {
                columns_.push_back(j);
                values_.push_back(a * scaling_[j] * scaling_[i]);
            }
        });
        rowOffsets_.push_back(values_.size());
    }
    // 对缩放后的矩阵建立零填充 LDL^T。移位只作用于预条件器。
    lower_.resize(values_.size());
    diagonal_.resize(n);
    for (const double shift : {0.0, 0.001, 0.01, 0.1, 0.5, 1.0, 4.0})
        if (factorizeIncomplete(shift))
            return;
    throw std::domain_error("Native PCG could not build an incomplete Cholesky preconditioner");
}

bool NativeSparsePcg::factorizeIncomplete(double shift) {
    for (std::size_t row = 0; row < scaling_.size(); ++row) {
        double pivot = 1.0 + shift;
        for (auto entry = rowOffsets_[row]; entry < rowOffsets_[row + 1]; ++entry) {
            const auto col = columns_[entry];
            double value = values_[entry];
            auto left = rowOffsets_[row];
            auto right = rowOffsets_[col];
            while (left < entry && right < rowOffsets_[col + 1]) {
                if (columns_[left] < columns_[right])
                    ++left;
                else if (columns_[left] > columns_[right])
                    ++right;
                else {
                    value -= lower_[left] * diagonal_[columns_[left]] * lower_[right];
                    ++left;
                    ++right;
                }
            }
            lower_[entry] = value / diagonal_[col];
            pivot -= lower_[entry] * value;
        }
        if (!std::isfinite(pivot) || pivot <= 1e-12)
            return false;
        diagonal_[row] = pivot;
    }
    return true;
}

void NativeSparsePcg::multiplyScaled(const VectorX &x, VectorX &product) const {
    product = x;
    for (std::size_t row = 0; row < x.size(); ++row) {
        for (auto entry = rowOffsets_[row]; entry < rowOffsets_[row + 1]; ++entry) {
            const auto col = columns_[entry];
            product[row] += values_[entry] * x[col];
            product[col] += values_[entry] * x[row];
        }
    }
}

void NativeSparsePcg::applyPreconditioner(const VectorX &residual, VectorX &result) const {
    result = residual;
    for (std::size_t row = 0; row < result.size(); ++row)
        for (auto entry = rowOffsets_[row]; entry < rowOffsets_[row + 1]; ++entry)
            result[row] -= lower_[entry] * result[columns_[entry]];
    for (std::size_t row = 0; row < result.size(); ++row)
        result[row] /= diagonal_[row];
    for (std::size_t row = result.size(); row-- > 0;)
        for (auto entry = rowOffsets_[row]; entry < rowOffsets_[row + 1]; ++entry)
            result[columns_[entry]] -= lower_[entry] * result[row];
}

VectorX NativeSparsePcg::solve(const VectorX &rhs, PcgStats *stats) const {
    if (stats)
        *stats = {};
    const auto n = scaling_.size();
    if (rhs.size() != n)
        throw std::invalid_argument("Native PCG system dimensions do not match");
    VectorX scaledRhs(n);
    for (std::size_t i = 0; i < n; ++i)
        scaledRhs[i] = scaling_[i] * rhs[i];
    const double rhsNormSquared = dot(scaledRhs, scaledRhs);
    if (!std::isfinite(rhsNormSquared))
        throw std::domain_error("Native PCG right-hand side is not finite after scaling");
    VectorX solution(n, 0.0);
    if (rhsNormSquared == 0.0)
        return solution;

    constexpr double relativeTolerance = 1e-11;
    const double toleranceSquared = rhsNormSquared * (relativeTolerance * relativeTolerance);
    const auto maxIterations = std::clamp<std::size_t>(2 * n, 100, 20000);
    VectorX residual = scaledRhs;
    VectorX preconditioned, product;
    applyPreconditioner(residual, preconditioned);
    auto direction = preconditioned;
    double rho = dot(residual, preconditioned);
    for (std::size_t iteration = 0; iteration < maxIterations; ++iteration) {
        multiplyScaled(direction, product);
        const double curvature = dot(direction, product);
        if (!std::isfinite(rho) || rho <= 0.0 || !std::isfinite(curvature) || curvature <= 0.0)
            throw std::domain_error("Native PCG non-positive curvature/preconditioner at iteration " + std::to_string(iteration + 1));
        const double alpha = rho / curvature;
        for (std::size_t i = 0; i < n; ++i) {
            solution[i] += alpha * direction[i];
            residual[i] -= alpha * product[i];
        }
        bool restart = false;
        if (dot(residual, residual) <= toleranceSquared) {
            // 重新计算真实残差，防止递推残差的舍入误差造成过早收敛。
            multiplyScaled(solution, product);
            for (std::size_t i = 0; i < n; ++i)
                residual[i] = scaledRhs[i] - product[i];
            if (dot(residual, residual) <= toleranceSquared) {
                for (std::size_t i = 0; i < n; ++i) {
                    solution[i] *= scaling_[i];
                    if (!std::isfinite(solution[i]))
                        throw std::domain_error("Native PCG solution is not finite");
                }
                if (stats)
                    *stats = {iteration + 1, "converged"};
                return solution;
            }
            restart = true;
        }
        applyPreconditioner(residual, preconditioned);
        const double nextRho = dot(residual, preconditioned);
        const double beta = restart ? 0.0 : nextRho / rho;
        for (std::size_t i = 0; i < n; ++i)
            direction[i] = preconditioned[i] + beta * direction[i];
        rho = nextRho;
    }
    std::ostringstream error;
    error << "Native PCG did not converge after " << maxIterations << " iterations (relative residual "
          << std::sqrt(dot(residual, residual) / rhsNormSquared) << ')';
    throw std::runtime_error(error.str());
}

}  // namespace linalg
