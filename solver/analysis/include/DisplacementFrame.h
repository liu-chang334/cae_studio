#pragma once

#include "Matrix.h"

struct DisplacementFrame {
    double time = 0.0;
    linalg::VectorX displacements;
    linalg::VectorX reactions;
    linalg::VectorX rotations;
    linalg::VectorX reactionMoments;
};
