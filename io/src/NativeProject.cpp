#include "NativeProject.h"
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
void NativeProject::save(const QString &path) const {
    require(part.base == cad::Base::Block && part.holes.size() <= 1, "原生工程仅支持长方体或单孔板");
    QJsonArray holes;
    for (auto &h : part.holes)
        holes.append(QJsonArray{h.x, h.y, h.radius});
    QJsonObject doc{{"format", "CAEStudio"},
                    {"version", 1},
                    {"name", name},
                    {"base", "block"},
                    {"dimensions", QJsonArray{part.length, part.width, part.height}},
                    {"holes", holes},
                    {"solidSection", section},
                    {"E", study.elastic.youngModulus},
                    {"nu", study.elastic.poissonRatio},
                    {"identityInstance", instance},
                    {"staticStep", step},
                    {"fixed", QString::fromStdString(study.fixed)},
                    {"loaded", QString::fromStdString(study.driven)},
                    {"pressure", study.pressure},
                    {"MPa", study.magnitude},
                    {"direction", study.direction},
                    {"displacement", study.displacement},
                    {"seed", study.seed},
                    {"chord", study.chord},
                    {"meshed", meshed},
                    {"backend", backend},
                    {"lastReport", lastReport}};
    auto bytes = QJsonDocument(doc).toJson();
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
    require(o["format"] == "CAEStudio" && o["version"].toInt() == 1 && o["base"] == "block", "工程格式或版本无效");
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
    project.meshed = flag("meshed");
    s.elastic = {number("E"), number("nu")};
    s.seed = number("seed");
    s.chord = number("chord");
    s.pressure = flag("pressure");
    s.magnitude = number("MPa");
    s.direction = o["direction"].toInt();
    s.displacement = number("displacement");
    require(s.elastic.youngModulus > 0 && s.elastic.poissonRatio > -1 && s.elastic.poissonRatio < .5, "材料参数无效");
    require(s.seed > 0 && s.chord > 0 && s.direction >= 1 && s.direction <= 3, "网格或位移参数无效");
    require(o["fixed"].isString() && o["loaded"].isString(), "工程缺少区域定义，请重新选面");
    s.fixed = o["fixed"].toString().toStdString();
    s.driven = o["loaded"].toString().toStdString();
    project.backend = o["backend"].toString();
    project.lastReport = o["lastReport"].toString();
    require(project.backend == "Native CSR PCG" || project.backend == "Eigen Cholesky" || project.backend == "PARDISO",
            "未知静力求解器");
    return project;
}
