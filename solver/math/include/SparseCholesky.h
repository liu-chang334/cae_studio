#pragma once

#include "SparseMatrix.h"

#include VTK_EIGEN(SparseCholesky)

namespace linalg {

class SparseCholesky {
public:
    explicit SparseCholesky(const SparseMatrixX &pattern);

    // 后续分解可改变系数，非零位置须与 pattern 相同。
    void factorize(const SparseMatrixX &matrix);
    VectorX solve(const VectorX &rhs) const;
    Eigen::MatrixXd solveBlock(const Eigen::MatrixXd &rhs) const;

private:
    Eigen::SimplicialLLT<SparseMatrixX> factor_;
};

}  // namespace linalg
