#pragma once

#include "ElementState.h"

using NodalStressStrainValues = std::array<double, 12>;

/// @brief 单帧的时间和应力应变相关的结果
/// @details 包含节点应力应变和积分点应力应变
struct ElasticResultFrame {
    double time = 0.0;
    std::vector<NodalStressStrainValues> nodes;
    std::vector<std::vector<IntegrationPointState>> integrationPoints;  // 按网格单元顺序排列
};
