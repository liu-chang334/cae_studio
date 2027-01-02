#pragma once
#include "Study.h"
#include <QJsonObject>
namespace migration {
inline void importConditions(const QJsonObject &o, cae::Study &s, int version) {
    auto label = [&](QString key, QString fallback) {
        QString name = version == 1 ? fallback : o[key].toString().trimmed();
        if (name.isEmpty() || name.size() > 64)
            throw std::invalid_argument("旧版条件名称无效");
        return name;
    };
    auto fixed = label("fixedName", "BC-Fixed"), pressure = label("pressureName", "Pressure-1"),
         drive = label("displacementName", "BC-U");
    int d = o["direction"].toInt();
    if (!o["fixed"].isString() || !o["loaded"].isString() || !o["pressure"].isBool() || d < 1 || d > 3)
        throw std::invalid_argument("旧版条件无效");
    for (QString key : {"MPa", "displacement"})
        if (!o[key].isDouble() || std::abs(o[key].toDouble()) > 1e12)
            throw std::invalid_argument("旧版数值无效");
    auto add = [&](QString key, QString name, QString type) {
        auto role = o[key].toString();
        if (role.isEmpty())
            return;
        bool load = type == "pressure", fixed = type == "fixed";
        auto r = s.makeRegion(load ? "Surface-1" : fixed ? "Set-1" : "Set-2", load, {role});
        cae::Condition c{cae::newId(), name, r.id, type, fixed};
        if (fixed)
            c.u = {0., 0., 0.};
        else if (load)
            c.pressure = o["MPa"].toDouble();
        else
            c.u[d - 1] = o["displacement"].toDouble();
        s.regions.append(r);
        s.conditions.append(c);
    };
    add("fixed", fixed, "fixed");
    if (o["pressure"].toBool())
        add("loaded", pressure, "pressure");
    else
        add("loaded", drive, "displacement");
}
}  // namespace migration
