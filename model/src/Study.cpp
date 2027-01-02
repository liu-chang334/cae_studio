#include "Study.h"
#include <QSet>
#include <cmath>
#include <set>
namespace cae {
Region Study::makeRegion(QString name, bool surface, QStringList roles) const {
    return {newId(), name, surface, roles, owner, roles.contains("Hole") ? hole : QString{}};
}
const Region *Study::find(QString id) const {
    for (auto &r : regions)
        if (r.id == id)
            return &r;
    return nullptr;
}
const Condition *Study::condition(QString type) const {
    for (auto &c : conditions)
        if (c.type == type)
            return &c;
    return nullptr;
}
bool Study::bound(const Region &r) const { return r.owner == owner && (!r.roles.contains("Hole") || r.hole == hole); }
void Study::validate() const {
    QSet<QString> ids, names;
    auto identity = [&](QString id, QString name, QString kind) {
        if (id.isEmpty() || id.size() > 128 || ids.contains(id) || name.trimmed().isEmpty() || name.size() > 64 ||
            names.contains(kind + name))
            throw std::invalid_argument(("无效或重复的 ID / 名称 " + name).toStdString());
        ids.insert(id);
        names.insert(kind + name);
    };
    identity(owner, "Part", "owner");
    identity(hole, "Hole", "feature");
    for (auto &r : regions) {
        identity(r.id, r.name, r.surface ? "surface" : "set");
        auto roles = r.roles;
        if (r.owner.isEmpty() || roles.removeDuplicates() || roles.contains("") || (roles.contains("Hole") && r.hole.isEmpty()))
            throw std::invalid_argument("区域成员或特征身份无效");
    }
    for (auto &c : conditions) {
        identity(c.id, c.name, c.load() ? "pressure" : "bc");
        auto r = find(c.region);
        if (!r || r->surface != c.load())
            throw std::invalid_argument((c.name + " 区域引用无效").toStdString());
        if (c.type != "fixed" && c.type != "displacement" && !c.load())
            throw std::invalid_argument("未知条件类型");
        if (!std::isfinite(c.pressure) || (c.load() && c.initial))
            throw std::invalid_argument("压力参数无效");
        for (auto u : c.u)
            if ((u && !std::isfinite(*u)) || (c.type == "fixed" && u != 0.) || (c.load() && u))
                throw std::invalid_argument("条件分量无效");
    }
}
ResolvedRegion resolveRegion(const PartMesh &grid, const Study &s, const Region &r) {
    if (!s.bound(r) || r.roles.empty())
        throw std::invalid_argument((r.name + " 区域失效或为空，请重选").toStdString());
    std::set<MeshId> ids;
    std::set<std::pair<MeshId, int>> faces;
    ResolvedRegion result;
    for (auto &role : r.roles) {
        auto k = role.toStdString();
        auto a = grid.mesh.nodeSets.find(k);
        auto b = grid.surfaces.find(k);
        if (a == grid.mesh.nodeSets.end() || a->second.empty() || b == grid.surfaces.end() || b->second.empty())
            throw std::invalid_argument((r.name + " 无法解析 " + role).toStdString());
        ids.insert(a->second.begin(), a->second.end());
        for (auto face : b->second)
            if (faces.emplace(face.elementId, face.number).second)
                result.faces.push_back(face);
    }
    result.nodes.assign(ids.begin(), ids.end());
    return result;
}
QStringList normalOverlap(const Study &s, const Condition &a, const Condition &b) {
    QStringList roles;
    if (a.load() == b.load())
        return roles;
    auto &bc = a.load() ? b : a;
    auto faces = s.find(a.region), other = s.find(b.region);
    if (!faces || !other || !s.bound(*faces) || !s.bound(*other))
        return roles;
    for (int j = 0; j < 6; ++j)
        if (bc.u[j / 2] && faces->roles.contains(sides[j]) && other->roles.contains(sides[j]))
            roles << sides[j];
    return roles;
}
void checkPressures(const Study &s, const PartMesh *grid) {
    std::map<std::pair<MeshId, int>, QString> previous;
    std::map<QString, QString> geometric;
    for (auto &c : s.conditions)
        if (c.load()) {
            auto r = s.find(c.region);
            if (!r || !s.bound(*r) || r->roles.empty() || !std::isfinite(c.pressure))
                throw ConditionError(c.id, (c.name + " 压力或表面无效").toStdString());
            for (auto &bc : s.conditions) {
                auto faces = normalOverlap(s, c, bc);
                if (!faces.empty())
                    throw ConditionError(c.id, (c.name + " 与 " + bc.name + " 法向位移冲突 · " + faces.join(", ")).toStdString());
            }
            QString label = c.name + " (" + r->name + ")";
            auto claim = [&](QString &old, QString location) {
                if (!old.isEmpty())
                    throw ConditionError(c.id, ("重复压力 · " + old + " 与 " + label + " · " + location).toStdString());
                old = label;
            };
            if (grid) {
                for (auto face : resolveRegion(*grid, s, *r).faces)
                    claim(previous[{face.elementId, face.number}], QString("单元 %1 S%2").arg(face.elementId).arg(face.number));
            } else
                for (auto &role : r->roles)
                    claim(geometric[role], role);
        }
}
FEModel staticModel(const PartMesh &grid, const Study &s, std::string material, std::string stepName) {
    s.validate();
    constraints(s, &grid);
    checkPressures(s, &grid);
    if (!std::isfinite(s.elastic.youngModulus) ||
        !(s.elastic.youngModulus > 0 && s.elastic.poissonRatio > -1 && s.elastic.poissonRatio < .5))
        throw std::invalid_argument("材料弹性参数无效");
    FEModel model;
    model.mesh = grid.mesh;
    model.matDatabase.materials.push_back({material, s.elastic});
    for (auto &e : model.mesh.elements)
        model.matDatabase.assignMaterial(e.id, material);
    auto &step = model.steps.emplace_back();
    step.name = stepName;
    step.output.fields = {true, true, true, true};
    for (auto &c : s.conditions) {
        auto &r = *s.find(c.region);
        auto region = resolveRegion(grid, s, r);
        auto key = r.roles.size() == 1 ? r.roles.front().toStdString() : "R_" + r.id.toStdString();
        if (!r.surface)
            model.mesh.nodeSets[key] = region.nodes;
        if (c.load()) {
            model.surfaces.emplace(key, region.faces);
            step.pressures.push_back({key, c.pressure});
        } else
            for (int i = 0; i < 3; ++i)
                if (c.u[i])
                    step.boundaries.push_back({key, i + 1, *c.u[i]});
    }
    return model;
}
}  // namespace cae
