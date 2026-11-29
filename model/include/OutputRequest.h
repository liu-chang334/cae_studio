#pragma once

#include <cstddef>
#include <optional>

struct ResultFields {
    bool displacement = false;
    bool reaction = false;
    bool strain = false;
    bool stress = false;

    bool material() const { return strain || stress; }
    bool any() const { return displacement || reaction || material(); }
};

struct OutputRequest {
    ResultFields fields{true, false, true, true};
    std::optional<std::size_t> frequency;
    std::optional<std::size_t> intervals;
};
