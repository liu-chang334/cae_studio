#pragma once
#include "MeshData.h"
#include <stdexcept>
struct ElementFace {
    MeshId elementId;
    int number;
};
using Surface = std::vector<ElementFace>;
inline std::array<int, 3> tetFace(int face) {
    static constexpr std::array<int, 3> faces[] = {{0, 2, 1}, {0, 1, 3}, {1, 2, 3}, {2, 0, 3}};
    if (face < 1 || face > 4)
        throw std::invalid_argument("C3D4 face must be S1..S4");
    return faces[face - 1];
}
// Abaqus S1...S6 to zero-based local indices, outward orientation.
inline std::array<int, 4> hexFace(int face) {
    static constexpr std::array<int, 4> faces[] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}};
    if (face < 1 || face > 6)
        throw std::invalid_argument("C3D8 face must be S1..S6");
    return faces[face - 1];
}
