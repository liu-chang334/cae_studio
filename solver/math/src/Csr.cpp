#include "Csr.h"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
namespace linalg {
double dot(const VectorX &a, const VectorX &b) {
    if (a.size() != b.size())
        throw std::invalid_argument("Dot product size mismatch");
    return std::inner_product(a.begin(), a.end(), b.begin(), 0.);
}
Csr::Csr(Pattern rows) {
    for (auto &r : rows) {
        std::sort(r.begin(), r.end());
        if (!r.empty() && r.back() >= rows.size())
            throw std::out_of_range("CSR column");
        columns_.insert(columns_.end(), r.begin(), std::unique(r.begin(), r.end()));
        offsets_.push_back(columns_.size());
    }
    values_.resize(columns_.size());
}
std::size_t Csr::find(std::size_t r, std::size_t c) const {
    auto end = columns_.begin() + offsets_.at(r + 1);
    auto it = std::lower_bound(columns_.begin() + offsets_.at(r), end, c);
    return it != end && *it == c ? std::size_t(it - columns_.begin()) : values_.size();
}
void Csr::add(std::size_t r, std::size_t c, double v) {
    auto &value = values_.at(find(r, c));
    value += v;
    if (!std::isfinite(value))
        throw std::domain_error("Nonfinite CSR value");
}
double Csr::get(std::size_t r, std::size_t c) const {
    auto i = find(r, c);
    return i < values_.size() ? values_[i] : 0.;
}
VectorX Csr::multiply(const VectorX &v) const {
    if (v.size() != size())
        throw std::invalid_argument("CSR vector size mismatch");
    VectorX y(size());
    for (std::size_t i = 0; i < size(); ++i)
        row(i, [&](auto c, double a) { y[i] += a * v[c]; });
    return y;
}
Csr Csr::principal(const std::vector<std::size_t> &free) const {
    std::vector<std::size_t> index(size(), size());
    Pattern rows(free.size());
    for (std::size_t i = 0; i < free.size(); ++i) {
        if (i && free[i] <= free[i - 1])
            throw std::invalid_argument("Unsorted free indices");
        index.at(free[i]) = i;
    }
    for (auto r : free)
        row(r, [&](auto c, double) {
            if (index[c] != size())
                rows[index[r]].push_back(index[c]);
        });
    Csr reduced(std::move(rows));
    std::size_t k = 0;
    for (auto r : free)
        row(r, [&](auto c, double v) {
            if (index[c] != size())
                reduced.values_[k++] = v;
        });
    return reduced;
}
}  // namespace linalg
