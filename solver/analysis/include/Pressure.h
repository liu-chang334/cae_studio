#pragma once
#include "FEModel.h"
using Force = std::array<double, 3>;
std::map<MeshId, Force> pressureForces(const FEModel &model, const AnalysisStep &step);
