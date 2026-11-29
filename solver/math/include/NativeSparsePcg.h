#pragma once

#include "SparseMatrix.h"

namespace linalg {

// 自编对角缩放、IC(0) 预条件和共轭梯度。Eigen 稀疏矩阵只作输入。
class NativeSparsePcg {
public:
    void factorize(const SparseMatrixX &matrix);
    VectorX solve(const VectorX &rhs) const;

private:
    bool factorizeIncomplete(double shift);
    void multiplyScaled(const VectorX &x, VectorX &product) const;
    void applyPreconditioner(const VectorX &residual, VectorX &result) const;

    std::vector<std::size_t> rowOffsets_;
    std::vector<SparseMatrixX::StorageIndex> columns_;
    VectorX values_;
    VectorX scaling_;
    VectorX lower_;
    VectorX diagonal_;
};

}  // namespace linalg
