#pragma once

#include "RawLinearSystem.h"

namespace linalg {
class SparseSystemSolver;
}

struct ModalProblem {
    std::size_t physicalSize;
    RawLinearSystem system;
    std::vector<std::size_t> freeDofs;
    std::size_t modeCount;
};

struct NaturalMode {
    double frequency;  // 每单位时间的周期数
    linalg::VectorX displacements;  // 全节点平动，质量归一化
};

std::vector<NaturalMode> solveModes(const ModalProblem &problem,
                                    linalg::SparseSolverMethod method = linalg::SparseSolverMethod::EigenCholesky,
                                    const linalg::SparseSystemSolver *unshifted = nullptr);
