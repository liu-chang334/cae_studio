#pragma once

#include "SparseMatrix.h"

#include <memory>

namespace linalg {

// oneMKL LP64 双精度对称正定直接解法。动态加载，未安装时仍可使用 Eigen。
class PardisoSolver {
public:
    static bool available();
#ifdef _WIN64
    static bool bundledRuntimeLoaded();
#endif
    PardisoSolver();
    ~PardisoSolver();
    void factorize(const SparseMatrixX &matrix);
    VectorX solve(const VectorX &rhs) const;
    Eigen::MatrixXd solveBlock(const Eigen::MatrixXd &rhs) const;

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace linalg
