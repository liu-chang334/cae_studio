#pragma once

#include "Matrix.h"

/// @brief 单帧的时间和位移相关的节点结果
struct DisplacementFrame {
    double time = 0.0;
    linalg::VectorX displacements;
    linalg::VectorX reactions;
    linalg::VectorX rotations;
    linalg::VectorX reactionMoments;
};
