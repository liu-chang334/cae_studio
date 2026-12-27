#include "SparseCholesky.h"

#include <stdexcept>

namespace linalg {

SparseMatrixX principalSubmatrix(const SparseMatrixX &matrix, const std::vector<std::size_t> &indices) {
    using Index = SparseMatrixX::StorageIndex;
    if (matrix.rows() != matrix.cols())
        throw std::invalid_argument("Principal submatrix requires a square matrix");
    const auto size = static_cast<std::size_t>(matrix.rows());
    std::vector<Index> reducedIndex(size, -1);
    for (std::size_t i = 0; i < indices.size(); ++i) {
        if (indices[i] >= size || (i > 0 && indices[i] <= indices[i - 1]))
            throw std::invalid_argument("Principal submatrix indices must be increasing and in range");
        reducedIndex[indices[i]] = static_cast<Index>(i);
    }

    const auto reducedSize = static_cast<Index>(indices.size());
    SparseMatrixX reduced(reducedSize, reducedSize);
    Eigen::Index entries = 0;
    for (const auto col : indices)
        for (SparseMatrixX::InnerIterator entry(matrix, static_cast<Eigen::Index>(col)); entry; ++entry)
            entries += reducedIndex[entry.row()] >= 0;
    reduced.reserve(entries);
    for (Index col = 0; col < reducedSize; ++col) {
        reduced.startVec(col);
        for (SparseMatrixX::InnerIterator entry(matrix, static_cast<Eigen::Index>(indices[col])); entry; ++entry) {
            const auto row = reducedIndex[entry.row()];
            if (row >= 0)
                reduced.insertBack(row, col) = entry.value();
        }
    }
    reduced.finalize();
    return reduced;
}

VectorX multiply(const SparseMatrixX &matrix, const VectorX &vector) {
    if (static_cast<std::size_t>(matrix.cols()) != vector.size())
        throw std::invalid_argument("Sparse matrix and vector dimensions do not match");
    VectorX result(static_cast<std::size_t>(matrix.rows()));
    Eigen::Map<Eigen::VectorXd>(result.data(), matrix.rows()).noalias() =
        matrix * Eigen::Map<const Eigen::VectorXd>(vector.data(), matrix.cols());
    return result;
}

SparseCholesky::SparseCholesky(const SparseMatrixX &pattern) {
    factor_.analyzePattern(pattern);
    if (factor_.info() != Eigen::Success)
        throw std::domain_error("Sparse Cholesky pattern analysis failed");
}

void SparseCholesky::factorize(const SparseMatrixX &matrix) {
    factor_.factorize(matrix);
    if (factor_.info() != Eigen::Success)
        throw std::domain_error("Sparse Cholesky requires positive finite pivots");
}

VectorX SparseCholesky::solve(const VectorX &rhs) const {
    if (rhs.size() != static_cast<std::size_t>(factor_.rows()))
        throw std::invalid_argument("Sparse Cholesky system dimensions do not match");
    const Eigen::VectorXd solution = factor_.solve(Eigen::Map<const Eigen::VectorXd>(rhs.data(), factor_.rows()));
    if (factor_.info() != Eigen::Success || !solution.allFinite())
        throw std::domain_error("Sparse Cholesky solution contains a non-finite value");
    return {solution.data(), solution.data() + solution.size()};
}

Eigen::MatrixXd SparseCholesky::solveBlock(const Eigen::MatrixXd &rhs) const {
    if (rhs.rows() != factor_.rows() || !rhs.cols())
        throw std::invalid_argument("Sparse Cholesky block dimensions do not match");
    Eigen::MatrixXd solution = factor_.solve(rhs);
    if (factor_.info() != Eigen::Success || !solution.allFinite())
        throw std::domain_error("Sparse Cholesky solution contains a non-finite value");
    return solution;
}

}  // namespace linalg
