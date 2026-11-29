#pragma once

#include "NodeTarget.h"

/**
 * @brief 作用于节点或节点集的平动或转动约束
 */
struct NodalBoundary {
    static constexpr int translationDofCount = 3;
    static constexpr int dofCount = 6;

    NodeTarget target;
    int degreeOfFreedom = 0;  // 1–3 对应 U1–U3，4–6 对应 R1–R3
    double displacement = 0.0;
};
