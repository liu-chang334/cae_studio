#pragma once

#include "NodeTarget.h"

#include <string>
#include <unordered_map>
#include <vector>

struct AmplitudePoint {
    double time;
    double value;
};

using SmoothStepAmplitude = std::vector<AmplitudePoint>;
using AmplitudeMap = std::unordered_map<std::string, SmoothStepAmplitude>;

/**
 * @brief 作用于节点或节点集的集中载荷
 */
struct NodalLoad {
    /// @brief 载荷作用对象
    NodeTarget target;
    /// @brief 载荷作用的自由度方向
    int degreeOfFreedom = 0;
    /// @brief 载荷大小
    double magnitude = 0.0;
    /// @brief 幅值曲线名称
    std::string amplitudeName;
};
