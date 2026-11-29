#pragma once

#include "AnalysisElement.h"
#include "SparseMatrix.h"

linalg::SparseMatrixX makeStiffnessPattern(std::size_t dofCount, const std::vector<AnalysisElement> &elements);
void addElementStiffness(linalg::MatrixX &global, const linalg::MatrixX &local, const std::vector<std::size_t> &dofs);
void addElementStiffness(linalg::SparseMatrixX &global, const linalg::MatrixX &local, const std::vector<std::size_t> &dofs);
