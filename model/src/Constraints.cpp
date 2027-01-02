#include "Study.h"
#include <cmath>
#include <numeric>
namespace cae {
namespace {
int supportRank(const PartMesh &grid, const Constraints &bc) {
    using Row = std::array<double, 6>;
    std::vector<Row> basis;
    double L = 0;
    for (auto &node : grid.mesh.nodes)
        for (double x : node.coordinates)
            L = std::max(L, std::abs(x));
    if (L == 0)
        return 0;
    for (auto &node : grid.mesh.nodes)
        for (int d = 0; d < 3; ++d) {
            if (!bc.count({node.id, d + 1}))
                continue;
            Row a{};
            a[d] = 1;
            int j = (d + 1) % 3, k = (d + 2) % 3;
            a[3 + j] = node.coordinates[k] / L;
            a[3 + k] = -node.coordinates[j] / L;
            for (int pass = 0; pass < 2; ++pass)
                for (auto &b : basis) {
                    double dot = std::inner_product(a.begin(), a.end(), b.begin(), 0.);
                    for (int i = 0; i < 6; ++i)
                        a[i] -= dot * b[i];
                }
            double norm = std::sqrt(std::inner_product(a.begin(), a.end(), a.begin(), 0.));
            if (norm > 1e-11) {
                for (double &x : a)
                    x /= norm;
                basis.push_back(a);
                if (basis.size() == 6)
                    return 6;
            }
        }
    return int(basis.size());
}
}  // namespace
Constraints constraints(const Study &s, const PartMesh *grid, bool requireSupport) {
    Constraints result;
    std::map<std::pair<QString, int>, Prescribed> geometry;
    for (auto &c : s.conditions)
        if (!c.load()) {
            auto r = s.find(c.region);
            if (!r || r->surface || !s.bound(*r) || r->roles.empty())
                throw ConditionError(c.id, (c.name + " 集合为空或失效").toStdString());
            auto source = c.name + " (" + r->name + ")";
            auto nodes = grid ? resolveRegion(*grid, s, *r).nodes : std::vector<MeshId>{};
            bool any = false;
            for (int i = 0; i < 3; ++i)
                if (c.u[i]) {
                    any = true;
                    double u = *c.u[i];
                    if (!std::isfinite(u) || (c.initial && u != 0.))
                        throw ConditionError(c.id, (source + " Initial 只允许零位移，数值必须有限").toStdString());
                    auto record = [&](Prescribed &v, QString where) {
                        if (!v.sources.empty() && v.value != u)
                            throw ConditionError(c.id, QString("Conflicting prescribed displacement · %1 与 %2 · %3 U%4")
                                                           .arg(v.sources.join(", "), source, where)
                                                           .arg(i + 1)
                                                           .toStdString());
                        v.value = u;
                        v.sources.append(source);
                    };
                    if (grid)
                        for (auto id : nodes)
                            record(result[{id, i + 1}], QString("节点 %1").arg(id));
                    else
                        for (auto &role : r->roles)
                            record(geometry[{role, i + 1}], role);
                }
            if (!any)
                throw ConditionError(c.id, (source + " 请至少指定一个位移分量").toStdString());
        }
    if (grid && requireSupport) {
        auto rank = supportRank(*grid, result);
        if (rank < 6)
            throw std::invalid_argument(QString("约束不足 · 刚体运动约束秩 %1/6，请补齐支承方向").arg(rank).toStdString());
    }
    return result;
}
}  // namespace cae