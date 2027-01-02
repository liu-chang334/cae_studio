#include "Study.h"
#include <cmath>
namespace cae {
FEModel staticModel(const PartMesh &grid, const Study &s) {
    auto resolve = [&](const std::string &name) {
        auto set = grid.mesh.nodeSets.find(name);
        auto surface = grid.surfaces.find(name);
        if (set == grid.mesh.nodeSets.end() || set->second.empty() || surface == grid.surfaces.end() || surface->second.empty())
            throw std::invalid_argument("区域 " + name + " 无法解析，请重新选择几何面");
    };
    resolve(s.fixed);
    resolve(s.driven);
    if (s.driven == s.fixed || s.direction < 1 || s.direction > 3 || !std::isfinite(s.displacement))
        throw std::invalid_argument("位移边界无效或与固定面重合");
    if (!std::isfinite(s.elastic.youngModulus) ||
        !(s.elastic.youngModulus > 0 && s.elastic.poissonRatio > -1 && s.elastic.poissonRatio < .5))
        throw std::invalid_argument("材料弹性参数无效");
    FEModel model;
    model.mesh = grid.mesh;
    model.matDatabase.materials.push_back({"Material-1", s.elastic});
    for (const auto &e : model.mesh.elements)
        model.matDatabase.assignMaterial(e.id, "Material-1");
    auto &step = model.steps.emplace_back();
    step.name = "Static-1";
    step.output.fields = {true, true, true, true};
    for (int d = 1; d <= 3; ++d)
        step.boundaries.push_back({s.fixed, d, 0});
    if (s.pressure) {
        model.surfaces.emplace(s.driven, grid.surfaces.at(s.driven));
        step.pressures.push_back({s.driven, s.magnitude});
    } else {
        step.boundaries.push_back({s.driven, s.direction, s.displacement});
    }
    return model;
}
}  // namespace cae
