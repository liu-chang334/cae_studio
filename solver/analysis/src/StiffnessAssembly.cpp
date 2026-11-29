#include "StiffnessAssembly.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

linalg::SparseMatrixX makeStiffnessPattern(std::size_t dofCount, const std::vector<AnalysisElement> &elements) {
    using Index = linalg::SparseMatrixX::StorageIndex;
    constexpr auto indexLimit = static_cast<std::size_t>(std::numeric_limits<Index>::max());
    if (dofCount > indexLimit)
        throw std::length_error("Too many DOFs for sparse stiffness assembly");

    // 先建立节点邻接表，再按每节点三个自由度生成压缩列结构。
    std::vector<std::vector<Index>> neighbors((dofCount + 2) / 3);
    for (const auto &element : elements) {
        const auto &dofs = element.globalDofs;
        for (std::size_t col = 0; col < dofs.size(); col += 3) {
            auto &rows = neighbors[dofs[col] / 3];
            for (std::size_t row = 0; row < dofs.size(); row += 3)
                rows.push_back(static_cast<Index>(dofs[row]));
        }
    }
    std::size_t entries = 0;
    for (auto &rows : neighbors) {
        std::sort(rows.begin(), rows.end());
        rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
        if (rows.size() > (indexLimit - entries) / 9)
            throw std::length_error("Too many entries for sparse stiffness assembly");
        entries += 9 * rows.size();
    }

    const auto size = static_cast<Index>(dofCount);
    linalg::SparseMatrixX matrix(size, size);
    matrix.reserve(static_cast<Eigen::Index>(entries));
    for (Index col = 0; col < size; ++col) {
        matrix.startVec(col);
        for (const auto firstRow : neighbors[col / 3])
            for (Index component = 0; component < 3; ++component)
                matrix.insertBack(firstRow + component, col) = 0.0;
    }
    matrix.finalize();
    return matrix;
}

namespace {
void checkStiffnessDimensions(const linalg::MatrixX &local, const std::vector<std::size_t> &dofs) {
    if (local.rows() != dofs.size() || local.cols() != dofs.size())
        throw std::logic_error("Element stiffness dimensions do not match element DOFs");
}

double stiffnessEntry(const linalg::MatrixX &local, std::size_t row, std::size_t col) {
    const double value = local(row, col);
    if (!std::isfinite(value))
        throw std::domain_error("Non-finite element stiffness");
    return value;
}
}  // namespace

void addElementStiffness(linalg::MatrixX &global, const linalg::MatrixX &local, const std::vector<std::size_t> &dofs) {
    checkStiffnessDimensions(local, dofs);
    for (std::size_t row = 0; row < dofs.size(); ++row)
        for (std::size_t col = 0; col < dofs.size(); ++col)
            global(dofs[row], dofs[col]) += stiffnessEntry(local, row, col);
}

void addElementStiffness(linalg::SparseMatrixX &global, const linalg::MatrixX &local, const std::vector<std::size_t> &dofs) {
    checkStiffnessDimensions(local, dofs);
    for (std::size_t col = 0; col < dofs.size(); ++col)
        for (std::size_t row = 0; row < dofs.size(); ++row)
            global.coeffRef(dofs[row], dofs[col]) += stiffnessEntry(local, row, col);
}
