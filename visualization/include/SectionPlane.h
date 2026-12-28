#pragma once

#include <array>

/// 显示坐标中的剖切面，保留 normal 指向的一侧。
struct SectionPlane {
    std::array<double, 3> origin{};
    std::array<double, 3> normal{0.0, 0.0, -1.0};
};
