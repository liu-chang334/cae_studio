#pragma once
#include <cstddef>
#include <vector>
namespace linalg {
using VectorX = std::vector<double>;
double dot(const VectorX &a, const VectorX &b);
class Csr {
public:
    using Pattern = std::vector<std::vector<std::size_t>>;
    explicit Csr(Pattern rows);
    std::size_t size() const { return offsets_.size() - 1; }
    void add(std::size_t row, std::size_t col, double v);
    double get(std::size_t row, std::size_t col) const;
    template <class Fn> void row(std::size_t r, Fn fn) const {
        for (auto k = offsets_.at(r); k < offsets_.at(r + 1); ++k)
            fn(columns_[k], values_[k]);
    }
    VectorX multiply(const VectorX &v) const;
    Csr principal(const std::vector<std::size_t> &free) const;

private:
    std::size_t find(std::size_t r, std::size_t c) const;
    std::vector<std::size_t> offsets_{0}, columns_;
    VectorX values_;
};
}  // namespace linalg
