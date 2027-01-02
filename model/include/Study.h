#pragma once
#include "FEModel.h"
#include "PartMesh.h"
#include <QStringList>
#include <QUuid>
#include <optional>
#include <stdexcept>
namespace cae {
inline QString newId() { return QUuid::createUuid().toString(QUuid::Id128); }
struct Region {
    QString id, name;
    bool surface = false;
    QStringList roles;
    QString owner, hole;
};
struct ConditionError : std::invalid_argument {
    QString object;
    ConditionError(QString id, const std::string &what) : std::invalid_argument(what), object(id) {}
};
struct Condition {
    QString id, name, region, type;
    bool initial = false;
    std::array<std::optional<double>, 3> u{};
    double pressure = 0;
    bool load() const { return type == "pressure"; }
};
struct Study {
    double seed = 20, chord = .2;
    IsotropicElasticData elastic{210000, 0};
    QString owner = newId(), hole = newId();
    QList<Region> regions;
    QList<Condition> conditions;
    Region makeRegion(QString name, bool surface, QStringList roles) const;
    const Region *find(QString id) const;
    const Condition *byId(QString id) const {
        for (auto &c : conditions)
            if (c.id == id)
                return &c;
        return nullptr;
    }
    const Condition *condition(QString type) const;
    bool bound(const Region &r) const;
    void validate() const;
};
struct ResolvedRegion {
    std::vector<MeshId> nodes;
    Surface faces;
};
ResolvedRegion resolveRegion(const PartMesh &grid, const Study &s, const Region &r);
struct Prescribed {
    double value;
    QStringList sources;
};
using Constraints = std::map<std::pair<MeshId, int>, Prescribed>;
Constraints constraints(const Study &s, const PartMesh *grid = nullptr, bool requireSupport = true);
QStringList normalOverlap(const Study &s, const Condition &a, const Condition &b);
void checkPressures(const Study &s, const PartMesh *grid);
FEModel staticModel(const PartMesh &grid, const Study &s, std::string material = "Material-1", std::string stepName = "Static-1");
}  // namespace cae
