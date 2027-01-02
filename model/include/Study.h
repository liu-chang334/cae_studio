#pragma once
#include "FEModel.h"
#include "PartMesh.h"
namespace cae {
struct Study {
    double seed = 20, chord = .2;
    IsotropicElasticData elastic{210000, 0};
    std::string fixed, driven;
    int direction = 1;
    double displacement = .1;
    bool pressure = false;
    double magnitude = 1;
};
FEModel staticModel(const PartMesh &grid, const Study &study);
}  // namespace cae
