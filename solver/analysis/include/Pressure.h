#pragma once
#include "FEModel.h"
using Force = std::array<double, 3>;
std::map<MeshId, Force> pressureForces(const FEModel &model, const AnalysisStep &step);

// Scalar integral of N_i dA, independent of pressure direction or magnitude.
std::map<MeshId, double> surfaceWeights(const MeshData &mesh, const Surface &faces);
