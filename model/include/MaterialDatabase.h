#pragma once

#include "MaterialData.h"
#include "MeshData.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

using ElementMaterialMap = std::unordered_map<MeshId, std::string>;

struct MaterialDatabase {
    std::vector<MaterialData> materials;
    /// @brief 单元材料分配表
    ElementMaterialMap materialNameByElementId;  // inp原始单元号->材料名称

    bool assignMaterial(MeshId elementId, const std::string &name) {
        const auto [it, inserted] = materialNameByElementId.try_emplace(elementId, name);
        return inserted || it->second == name;
    }

    const std::string &materialNameFor(MeshId elementId) const {
        const auto assignment = materialNameByElementId.find(elementId);
        if (assignment == materialNameByElementId.end())
            throw std::invalid_argument("Element" + std::to_string(elementId) + " has no material assignment");
        return assignment->second;
    }

    bool hasPlasticity() const {
        return std::any_of(materials.begin(), materials.end(),
                           [](const MaterialData &material) { return material.plasticity.has_value(); });
    }
};
