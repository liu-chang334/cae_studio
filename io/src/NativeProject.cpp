#include "NativeProject.h"
#include "ProjectMigration.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <cmath>
namespace {
void require(bool ok, const char *message) {
    if (!ok)
        throw std::invalid_argument(message);
}
}  // namespace
QJsonObject NativeProject::json() const {
    QJsonArray regions, conditions;
    for (auto &r : study.regions)
        regions.append(QJsonObject{{"id", r.id},
                                   {"name", r.name},
                                   {"surface", r.surface},
                                   {"roles", QJsonArray::fromStringList(r.roles)},
                                   {"owner", r.owner},
                                   {"hole", r.hole}});
    for (auto &c : study.conditions) {
        QJsonArray u;
        for (auto v : c.u)
            u.append(v ? QJsonValue(*v) : QJsonValue(QJsonValue::Null));
        conditions.append(QJsonObject{{"id", c.id},
                                      {"name", c.name},
                                      {"region", c.region},
                                      {"type", c.type},
                                      {"initial", c.initial},
                                      {"u", u},
                                      {"pressure", c.pressure}});
    }

    QJsonArray holes;
    for (auto &h : part.holes)
        holes.append(QJsonArray{h.x, h.y, h.radius});
    QJsonObject doc{{"format", "CAEStudio"},
                    {"version", 3},
                    {"material", material},
                    {"assigned", assigned},
                    {"materialName", materialName},
                    {"sectionName", sectionName},
                    {"instanceName", instanceName},
                    {"stepName", stepName},
                    {"name", name},
                    {"base", "block"},
                    {"dimensions", QJsonArray{part.length, part.width, part.height}},
                    {"holes", holes},
                    {"solidSection", section},
                    {"E", study.elastic.youngModulus},
                    {"nu", study.elastic.poissonRatio},
                    {"identityInstance", instance},
                    {"staticStep", step},
                    {"owner", study.owner},
                    {"hole", study.hole},
                    {"regions", regions},
                    {"conditions", conditions},
                    {"seed", study.seed},
                    {"chord", study.chord},
                    {"meshed", meshed},
                    {"jobName", jobName},
                    {"backend", backend},
                    {"lastReport", lastReport}};
    return doc;
}
void NativeProject::save(const QString &path, const QJsonObject &ref) const {
    require(part.base == cad::Base::Block && part.holes.size() <= 1, "原生工程仅支持长方体或单孔板");
    study.validate();
    auto doc = json();
    if (!ref.isEmpty())
        doc["result"] = ref;
    auto bytes = QJsonDocument(doc).toJson();
    require(bytes.size() < 1024 * 1024, "工程文件过大");
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit())
        throw std::runtime_error(f.errorString().toStdString());
}

NativeProject NativeProject::load(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        throw std::runtime_error(f.errorString().toStdString());
    require(f.size() < 1024 * 1024, "工程文件过大");
    const auto o = QJsonDocument::fromJson(f.readAll()).object();
    const int version = o["version"].toInt();
    require(o["format"] == "CAEStudio" && (version >= 1 && version <= 3) && o["base"] == "block", "工程格式或版本无效");
    NativeProject project;
    auto &p = project.part;
    auto &s = project.study;
    project.name = o["name"].toString().trimmed();
    require(!project.name.isEmpty() && project.name.size() <= 64, "部件名无效");
    auto d = o["dimensions"].toArray();
    auto holes = o["holes"].toArray();
    require(d.size() == 3 && o["holes"].isArray() && holes.size() <= 1, "仅支持单个长方体或单孔板");
    p.length = d[0].toDouble();
    p.width = d[1].toDouble();
    p.height = d[2].toDouble();
    for (auto entry : holes) {
        auto h = entry.toArray();
        require(h.size() == 3 && h[0].isDouble() && h[1].isDouble() && h[2].isDouble(), "无效通孔");
        p.holes.push_back({h[0].toDouble(), h[1].toDouble(), h[2].toDouble()});
    }
    auto flag = [&](QString key) {
        require(o[key].isBool(), "工程缺少布尔设置");
        return o[key].toBool();
    };
    auto number = [&](QString key) {
        require(o[key].isDouble() && std::abs(o[key].toDouble()) <= 1e12, "工程参数缺失或越界");
        return o[key].toDouble();
    };
    project.section = flag("solidSection");
    project.instance = flag("identityInstance");
    project.step = flag("staticStep");
    project.material = project.assigned = project.section;
    if (version >= 2) {
        project.material = flag("material");
        project.assigned = flag("assigned");
        require((!project.section || project.material) && (!project.assigned || project.section), "截面或材料引用无效");
        auto label = [&](QString key) {
            auto name = o[key].toString().trimmed();
            require(!name.isEmpty() && name.size() <= 64, "工程对象名称无效");
            return name;
        };
        project.materialName = label("materialName");
        project.sectionName = label("sectionName");
        project.instanceName = label("instanceName");
        project.stepName = label("stepName");
        require(project.stepName.compare("Initial", Qt::CaseInsensitive) != 0, "不能用 Initial 命名静力步");
    }
    project.meshed = flag("meshed");
    s.elastic = {number("E"), number("nu")};
    s.seed = number("seed");
    s.chord = number("chord");
    require(s.elastic.youngModulus > 0 && s.elastic.poissonRatio > -1 && s.elastic.poissonRatio < .5, "材料参数无效");
    require(s.seed > 0 && s.chord > 0, "网格参数无效");
    if (version < 3)
        migration::importConditions(o, s, version);
    else {
        s.owner = o["owner"].toString();
        s.hole = o["hole"].toString();
        require(o["regions"].isArray() && o["conditions"].isArray() && o["jobName"].isString(), "工程对象表无效");
        for (auto v : o["regions"].toArray()) {
            auto a = v.toObject();
            require(a["roles"].isArray() && a["surface"].isBool(), "区域类型无效");
            cae::Region r{a["id"].toString(),    a["name"].toString(), a["surface"].toBool(), {},
                          a["owner"].toString(), a["hole"].toString()};
            for (auto role : a["roles"].toArray())
                r.roles.append(role.toString());
            s.regions.append(r);
        }
        for (auto v : o["conditions"].toArray()) {
            auto a = v.toObject();
            auto u = a["u"].toArray();
            require(u.size() == 3 && a["initial"].isBool() && a["pressure"].isDouble(), "条件字段无效");
            cae::Condition c{a["id"].toString(), a["name"].toString(), a["region"].toString(), a["type"].toString(),
                             a["initial"].toBool()};
            for (int i = 0; i < 3; ++i) {
                require(u[i].isNull() || u[i].isDouble(), "位移分量无效");
                if (!u[i].isNull())
                    c.u[i] = u[i].toDouble();
            }
            c.pressure = a["pressure"].toDouble();
            s.conditions.append(c);
        }
    }
    s.validate();
    project.jobName = version == 1 ? "Job-1" : o["jobName"].toString().trimmed();
    require(project.jobName.size() <= 64, "作业名称无效");
    project.backend = o["backend"].toString();
    project.lastReport = o["lastReport"].toString();
    require(project.backend == "Native CSR PCG" || project.backend == "Eigen Cholesky" || project.backend == "PARDISO",
            "未知静力求解器");
    if (version == 3 && o.contains("result")) {
        project.result = o["result"].toObject();
        if (project.result.empty())
            project.result.insert("version", -1);
    }
    return project;
}
