#pragma once

#include "Csr.h"

namespace linalg {

struct PcgStats {
    std::size_t iterations = 0;
    const char *reason = "zero RHS";
};
class NativeSparsePcg {
public:
    void factorize(const Csr &matrix);
    VectorX solve(const VectorX &rhs, PcgStats *stats = nullptr) const;

private:
    bool factorizeIncomplete(double shift);
    void multiplyScaled(const VectorX &x, VectorX &product) const;
    void applyPreconditioner(const VectorX &residual, VectorX &result) const;

    std::vector<std::size_t> rowOffsets_;
    std::vector<std::size_t> columns_;
    VectorX values_;
    VectorX scaling_;
    VectorX lower_;
    VectorX diagonal_;
};

}  // namespace linalg
