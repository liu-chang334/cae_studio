#pragma once

#include "BoundaryData.h"

#include <optional>
#include <unordered_map>

struct NodalConditionSymbol {
    std::array<double, 3> forces{};
    std::array<std::optional<double>, NodalBoundary::dofCount> prescribed{};
};

using ConditionSymbols = std::unordered_map<MeshId, NodalConditionSymbol>;

enum class LoadDisplayMode { Hidden, Arrows, Values };
