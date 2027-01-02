#pragma once

#include "NativeSparsePcg.h"
#include "PardisoSolver.h"
#include "SparseCholesky.h"

#include <optional>

namespace linalg {

class SparseSystemSolver {
public:
    SparseSystemSolver(const SparseMatrixX &pattern, SparseSolverMethod method) {
        switch (method) {
        case SparseSolverMethod::EigenCholesky:
            eigen_.emplace(pattern);
            break;
        case SparseSolverMethod::NativePcg:
            native_.emplace();
            break;
        case SparseSolverMethod::Pardiso:
            pardiso_.emplace();
            break;
        default:
            throw std::invalid_argument("Unknown sparse solver");
        }
    }

    void factorize(const SparseMatrixX &matrix) {
        if (eigen_)
            eigen_->factorize(matrix);
        else if (pardiso_)
            pardiso_->factorize(matrix);
        else {
            // Adapter for legacy penalty, nonlinear and coupled problems.
            Csr::Pattern pattern(matrix.rows());
            for (int c = 0; c < matrix.cols(); ++c)
                for (SparseMatrixX::InnerIterator it(matrix, c); it; ++it)
                    pattern[it.row()].push_back(c);
            Csr csr(std::move(pattern));
            for (int c = 0; c < matrix.cols(); ++c)
                for (SparseMatrixX::InnerIterator it(matrix, c); it; ++it)
                    csr.add(it.row(), c, it.value());
            native_->factorize(csr);
        }
    }

    VectorX solve(const VectorX &rhs, PcgStats *stats = nullptr) const {
        if (pardiso_)
            return pardiso_->solve(rhs);
        return eigen_ ? eigen_->solve(rhs) : native_->solve(rhs, stats);
    }

    Eigen::MatrixXd solveBlock(const Eigen::MatrixXd &rhs) const {
        if (pardiso_)
            return pardiso_->solveBlock(rhs);
        if (eigen_)
            return eigen_->solveBlock(rhs);
        throw std::invalid_argument("Block solves require a sparse direct solver");
    }

private:
    std::optional<SparseCholesky> eigen_;
    std::optional<NativeSparsePcg> native_;
    std::optional<PardisoSolver> pardiso_;
};

}  // namespace linalg
