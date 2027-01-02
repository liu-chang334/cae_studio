#include "Part.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
void near(double a, double b) { check(std::abs(a - b) < 1e-6 * std::max(1.0, std::abs(b)), "Incorrect geometric property"); }
void rejected(const cad::Parameters &p) {
    try {
        cad::build(p);
    } catch (const std::runtime_error &) {
        return;
    }
    throw std::runtime_error("Invalid part accepted");
}
}  // namespace
int main() {
    try {
        const double pi = std::acos(-1.0);
        cad::Parameters p;
        const auto box = cad::build(p);
        check(box.faces.size() == 6 && box.edges.size() == 12, "Incorrect box topology");
        near(box.volume, 150000);
        near(box.area, 19000);
        p.holes.push_back({50, 25, 10});
        const auto plate = cad::build(p);
        check(plate.faces.size() == 7 && plate.edges.size() == 14, "Incorrect hole topology");
        near(plate.volume, 150000 - 3000 * pi);
        near(plate.area, 19000 + 400 * pi);
        near(plate.center[0], 50);
        near(plate.center[1], 25);
        near(plate.center[2], 15);
        for (const auto &face : plate.faces) {
            check(!face.triangles.empty() && face.area > 0, "Empty face");
            for (auto tri : face.triangles)
                for (auto vertex : tri)
                    check(vertex >= 0 && std::size_t(vertex) < face.points.size(), "Invalid triangle");
        }
        p.holes.push_back({61, 25, 1});
        rejected(p);
        p.holes.back() = {95, 25, 6};
        rejected(p);
        p.holes.back() = {80, 25, 5};
        near(cad::build(p).volume, 150000 - 3750 * pi);
        p.base = cad::Base::Cylinder;
        p.holes = {{0, 0, 5}};
        near(cad::build(p).volume, pi * 600 * 30);
        p.base = cad::Base::Sphere;
        p.holes.clear();
        near(cad::build(p).volume, 4 * pi * 25 * 25 * 25 / 3);
        p.radius = -1;
        rejected(p);
        std::cout << "Geometry smoke test passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
