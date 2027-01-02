#include "NativeSparsePcg.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace linalg;
int main() {
    NativeSparsePcg pcg;
    for (double scale : {1., 1e-10}) {
        Csr a({{0, 1}, {0, 1}});
        a.add(0, 0, 4);
        a.add(1, 1, 3 * scale);
        a.add(1, 0, std::sqrt(scale));
        a.add(0, 1, std::sqrt(scale));
        pcg.factorize(a);
        auto x = pcg.solve(a.multiply({1, 2}));
        if (!(std::abs(x[0] - 1) < 1e-10 && std::abs(x[1] - 2) < 1e-9 && pcg.solve({0, 0}) == VectorX{0, 0}))
            throw std::runtime_error("known solution");
        std::cout << "scale=" << scale << " x=" << x[0] << "," << x[1] << " zero RHS passed\n";
    }
    Csr bad({{0, 1}, {0, 1}});
    bad.add(0, 0, 1);
    bad.add(1, 1, 1);
    bad.add(0, 1, 2);
    bad.add(1, 0, 2);
    try {
        pcg.factorize(bad);
        pcg.solve({1, -1});
    } catch (const std::domain_error &e) {
        std::cout << e.what() << std::endl;
        return 0;
    }
    return 1;
}
