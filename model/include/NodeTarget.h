#pragma once

#include "MeshData.h"

#include <stdexcept>
#include <string>
#include <variant>

/// @brief 节点作用对象, 可以是单节点(MeshId)或节点集(字符串)
using NodeTarget = std::variant<std::string, MeshId>;

template <typename Apply> void forEachTargetNode(const NodeSets &nodeSets, const NodeTarget &target, Apply apply) {
    if (const auto *nodeId = std::get_if<MeshId>(&target)) {
        apply(*nodeId);
        return;
    }
    const auto &name = std::get<std::string>(target);
    const auto set = nodeSets.find(name);
    if (set == nodeSets.end() || set->second.empty())
        throw std::invalid_argument("Unknown or empty node set: " + name);
    for (const auto nodeId : set->second)
        apply(nodeId);
}
