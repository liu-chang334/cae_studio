#pragma once

#include "Matrix.h"
#include <array>
#include <vector>

/**
 * @brief 单积分点或单节点应力应变状态
 * @details 全局坐标系voigt约定为11, 22, 33, 12, 13, 23, 剪应变使用工程剪应变约定
 */
struct StressStrainState {
    /// @brief 应力
    std::array<double, 6> stress{};

    /// @brief 应变
    std::array<double, 6> strain{};
};

/// @brief 单积分点应力应变状态
using IntegrationPointState = StressStrainState;

/// @brief 单积分点材料状态
struct MaterialPointState {
    IntegrationPointState fields;  // 应力应变状态
    std::vector<double> internalVariables;  // 与材料本构模型相关的内变量
    linalg::Matrix<6, 6> tangent{};  // 当前试算状态的算法一致切线(弹塑性矩阵), 工程剪应变约定
};

/// @brief 单个单元内所有积分点的材料状态
struct ElementState {
    explicit ElementState(std::size_t count) : committed(count), trial(count) {}

    /// @brief 提交试算状态
    void commit() noexcept {
        committed.swap(trial);
        committedHourglassAmplitudes.swap(trialHourglassAmplitudes);
    }
    /// @brief 回滚试算状态
    void revert() {
        trial = committed;
        trialHourglassAmplitudes = committedHourglassAmplitudes;
    }

    /// @brief 已提交状态数组
    /// @details 默认初始化为0
    std::vector<MaterialPointState> committed;
    /// @brief 试算状态数组
    /// @details 默认初始化为0
    std::vector<MaterialPointState> trial;

    // 减缩积分单元的沙漏模态幅值，每个模态按三个位移方向保存。
    std::vector<linalg::Vector<3>> committedHourglassAmplitudes;
    std::vector<linalg::Vector<3>> trialHourglassAmplitudes;
};
