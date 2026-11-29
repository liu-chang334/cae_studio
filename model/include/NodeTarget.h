#pragma once

#include "MeshData.h"

#include <map>
#include <stdexcept>
#include <string>
#include <variant>

using NodeTarget = std::variant<std::string, MeshId>;

using NodeSets = std::map<std::string, std::vector<MeshId>>;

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
