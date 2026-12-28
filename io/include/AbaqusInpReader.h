#pragma once

#include "FEModel.h"

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

enum class AbaqusReadMode {
    FullModel,  // 读取完整模型
    MeshOnly,  // 只读取网格数据
};

/**
 * @brief 单元拓扑和分析类型以及单元节点数
 */
struct ElementSectionInfo {
    CellTopology topology = CellTopology::Unknown;
    ElementFormulation formulation = ElementFormulation::Unspecified;
    std::size_t nodeCount = 0;
};

/// 与 model.steps 同序的导入信息。求解器只使用合并后的 AnalysisStep。
struct AbaqusStepInfo {
    std::size_t line = 0;
    std::string stepCard;
    std::string fieldCard;
    std::string inheritedOutputFrom;
    std::string baseStep;
    // 合并时本步定义排在继承的条件之前。
    std::size_t localLoads = 0;
    std::size_t localBoundaries = 0;
    bool replaceLoads = false;
    bool replaceBoundaries = false;
    bool historyRequested = false;
};

/**
 * @brief 保存读取Abaqus inp文件的结果
 * @details 包含网格数据, 错误信息, 警告信息
 * @note 通过success()方法判断是否成功读取文件
 */
struct AbaqusReadResult {
    FEModel model;
    std::string error;
    std::vector<std::string> warnings;
    std::vector<AbaqusStepInfo> stepInfo;

    bool success() const { return error.empty() && !model.mesh.nodes.empty() && !model.mesh.elements.empty(); }
};

/**
 * @brief 读取Abaqus inp文件
 * @details 通过read()方法读取文件, 并返回读取结果
 */
class AbaqusInpReader {
public:
    /**
     * @brief 读取Abaqus inp文件
     * @param path 文件路径
     * @return 读取结果, 包含网格数据, 错误信息, 警告信息
     */
    AbaqusReadResult read(const std::filesystem::path &path, AbaqusReadMode mode = AbaqusReadMode::FullModel) const;
};
