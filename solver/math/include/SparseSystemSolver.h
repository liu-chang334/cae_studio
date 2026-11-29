#pragma once

#include "NativeSparsePcg.h"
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
        default:
            throw std::invalid_argument("Unknown sparse solver");
        }
    }

    void factorize(const SparseMatrixX &matrix) {
        if (eigen_)
            eigen_->factorize(matrix);
        else
            native_->factorize(matrix);
    }

    VectorX solve(const VectorX &rhs) const { return eigen_ ? eigen_->solve(rhs) : native_->solve(rhs); }

private:
    std::optional<SparseCholesky> eigen_;
    std::optional<NativeSparsePcg> native_;
};

}  // namespace linalg
