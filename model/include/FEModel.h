#pragma once

#include "BoundaryData.h"
#include "ElementFace.h"
#include "LoadData.h"
#include "MaterialDatabase.h"
#include "MeshData.h"
#include "OutputRequest.h"

#include <cstddef>
#include <optional>
#include <string>
#include <variant>
#include <vector>

enum class AnalysisType {
    Static,  // 静力分析
    ExplicitDynamics,  // 显式动力分析
    Frequency  // 模态分析
};

/// @brief 静力分析专用参数
struct StaticStep {
    static constexpr AnalysisType type = AnalysisType::Static;
    /// @brief 是否为线性扰动分析步
    bool perturbation = false;
    /// @brief 初始增量步长
    std::optional<double> initialIncrement;
    /// @brief 最小增量步长
    std::optional<double> minimumIncrement;
    /// @brief 最大增量步长
    std::optional<double> maximumIncrement;
};

/// @brief 显式动力分析专用参数
struct ExplicitDynamicsStep {
    static constexpr AnalysisType type = AnalysisType::ExplicitDynamics;
    /// @brief 指定的时间增量步长, 缺省时自动计算
    std::optional<double> timeIncrement;
};

/// @brief 模态分析专用参数
struct FrequencyStep {
    static constexpr AnalysisType type = AnalysisType::Frequency;
    /// @brief 请求提取的模态阶数
    std::optional<std::size_t> modeCount;
};

using StepParameters = std::variant<StaticStep, ExplicitDynamicsStep, FrequencyStep>;

/**
 * @brief 一个有限元分析步的完整定义
 */
struct UniformPressure { std::string surface; double value; };

struct AnalysisStep {
    /// @brief 分析步名称
    std::string name;
    /// @brief 分析步总时长
    double duration = 1.0;
    /// @brief 分析步专用参数，默认采用静力分析
    StepParameters parameters = StaticStep{};
    /// @brief 载荷数据
    std::vector<NodalLoad> loads;
    /// @brief 边界条件数据
    std::vector<NodalBoundary> boundaries;
    /// @brief 输出控制
    OutputRequest output;
    std::vector<UniformPressure> pressures;

    AnalysisType type() const {
        return std::visit([](const auto &params) { return params.type; }, parameters);
    }
    /// @brief 判断当前分析步是否属于扰动分析步
    bool isPerturbation() const {
        // 静力分析根据扰动标志判断
        if (const auto *params = std::get_if<StaticStep>(&parameters))
            return params->perturbation;
        // 模态分析属于扰动分析
        return type() == AnalysisType::Frequency;
    }
};

/// @brief 运动耦合约束
struct KinematicCoupling {
    /// @brief 耦合约束名称
    std::string name;
    /// @brief 参考节点ID
    MeshId referenceNode = 0;
    /// @brief 被耦合节点ID列表
    std::vector<MeshId> surfaceNodes;
};

/**
 * @brief 有限元模型顶层数据
 * @details 包含网格、材料数据库、幅值曲线、分析步和运动耦合约束
 */
struct FEModel {
    /// @brief 网格数据
    MeshData mesh;
    /// @brief 材料数据库
    MaterialDatabase matDatabase;
    /// @brief 幅值曲线映射表
    AmplitudeMap amplitudes;
    /// @brief 分析步数据
    std::vector<AnalysisStep> steps;
    /// @brief 运动耦合约束集合
    std::vector<KinematicCoupling> kinematicCouplings;
    std::map<std::string, Surface> surfaces;

    /// @brief 获取主要分析步, 优先选择第一个非模态分析步
    const AnalysisStep *primaryStep() const {
        for (const auto &step : steps) {
            if (step.type() != AnalysisType::Frequency)
                return &step;
        }
        return steps.empty() ? nullptr : &steps.front();
    }
};
