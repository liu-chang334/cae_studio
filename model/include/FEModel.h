#pragma once

#include "BoundaryData.h"
#include "LoadData.h"
#include "MaterialData.h"
#include "MeshData.h"
#include "OutputRequest.h"

#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

enum class AnalysisType { Static, ExplicitDynamics, Frequency };

struct ExplicitDynamicsStep {
    double duration = 0.0;
    std::optional<double> timeIncrement;
};

struct AnalysisStep {
    std::string name;
    AnalysisType type = AnalysisType::Static;
    bool perturbation = false;
    double duration = 1.0;
    std::optional<double> initialIncrement;
    std::optional<double> minimumIncrement;
    std::optional<double> maximumIncrement;
    std::optional<ExplicitDynamicsStep> explicitDynamics;
    std::vector<NodalLoad> loads;
    std::vector<NodalBoundary> boundaries;
    OutputRequest output;
};

struct KinematicCoupling {
    std::string name;
    MeshId referenceNode = 0;
    std::vector<MeshId> surfaceNodes;
};

/**
 * @brief 有限元模型数据
 * @details 包含网格数据, 集合信息, 材料数据, 分析步, 材料单元分配表
 */
struct FEModel {
    MeshData mesh;

    NodeSets nodeSets;
    std::map<std::string, std::vector<MeshId>> elemSets;

    std::vector<MaterialData> materials;

    std::unordered_map<MeshId, std::string> materialNameByElementId; // inp原始单元号->材料名称
    AnalysisType analysisType = AnalysisType::Static;
    std::optional<ExplicitDynamicsStep> explicitDynamicsStep;
    std::unordered_map<std::string, SmoothStepAmplitude> smoothStepAmplitudes;
    std::vector<AnalysisStep> steps;
    std::vector<KinematicCoupling> kinematicCouplings;

    const AnalysisStep *primaryStep() const {
        for (const auto &step : steps) {
            if (step.type != AnalysisType::Frequency)
                return &step;
        }
        return steps.empty() ? nullptr : &steps.front();
    }
};
