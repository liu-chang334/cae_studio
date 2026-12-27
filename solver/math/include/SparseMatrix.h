#pragma once

#include "Matrix.h"

#include <vtk_eigen.h>
#include VTK_EIGEN(SparseCore)

namespace linalg {

enum class MatrixStorage { Sparse, Dense };
enum class SparseSolverMethod { EigenCholesky, NativePcg, Pardiso };
using SparseMatrixX = Eigen::SparseMatrix<double>;

// indices 必须按原矩阵下标严格递增。
SparseMatrixX principalSubmatrix(const SparseMatrixX &matrix, const std::vector<std::size_t> &indices);
VectorX multiply(const SparseMatrixX &matrix, const VectorX &vector);

}  // namespace linalg
