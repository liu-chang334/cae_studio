#include "RegionReport.h"
#include "Pressure.h"
#include <QFileInfo>
#include <QTemporaryFile>
#include <cmath>
#include <set>
namespace cae {
namespace {
QString csvLine(QStringList cells) {
    for (auto &v : cells)
        v = '"' + v.replace("\"", "\"\"") + '"';
    return cells.join(',') + "\r\n";
}
Force moment(const Force &x, const Force &f) {
    Force value{};
    for (int d = 0; d < 3; d++) {
        int j = (d + 1) % 3, k = (d + 2) % 3;
        value[d] = x[j] * f[k] - x[k] * f[j];
    }
    return value;
}
}  // namespace
Report regionReport(const ReportRequest &q, const QString &csv) {
    auto &m = q.model;
    auto &mesh = m.mesh;
    auto &frame = q.step.frames.at(q.frame);
    auto &fields = q.step.fields;
    bool all = q.region.isEmpty(), native = q.study && q.grid;
    QString title = "全模型";
    std::set<MeshId> nodes, elements;
    Surface surface;
    if (!all && native) {
        auto r = q.study->find(q.region);
        if (!r)
            throw std::invalid_argument("未知区域");
        title = r->name;
        auto resolved = resolveRegion(*q.grid, *q.study, *r);
        nodes.insert(resolved.nodes.begin(), resolved.nodes.end());
        if (r->surface)
            surface = resolved.faces;
    } else if (!all) {
        title = q.region.mid(2);
        if (q.region.startsWith("N:")) {
            auto &set = mesh.nodeSets.at(title.toStdString());
            nodes.insert(set.begin(), set.end());
        } else
            surface = m.surfaces.at(title.toStdString());
    }
    std::map<MeshId, double> weights;
    std::set<std::pair<MeshId, int>> selected;
    if (!surface.empty()) {
        weights = surfaceWeights(mesh, surface);
        for (auto &v : weights)
            nodes.insert(v.first);
        for (auto face : surface) {
            elements.insert(face.elementId);
            selected.emplace(face.elementId, face.number);
        }
    }
    if (!all && nodes.empty())
        throw std::invalid_argument("区域无可用节点");
    if (!all && surface.empty())
        for (auto &e : mesh.elements)
            for (auto id : e.nodeIds)
                if (nodes.count(id)) {
                    elements.insert(e.id);
                    break;
                }
    Report out;
    out.header = {"工况", "步", "帧", "区域", "变量", "分量", "单位", "数值", "采样位置", "节点ID", "单元ID", "积分点ID", "坐标系"};
    QTemporaryFile file(csv + ".XXXXXX");
    auto write = [&](const QStringList &line) {
        auto bytes = csvLine(line).toUtf8();
        if (file.write(bytes) != bytes.size())
            throw std::runtime_error("CSV 写入失败");
    };
    if (!csv.isEmpty()) {
        if (!csv.endsWith(".csv", Qt::CaseInsensitive) || QFileInfo::exists(csv) || !file.open())
            throw std::runtime_error("请指定可写的新 CSV 文件");
        write(out.header);
    }
    auto row = [&](QString var, QString component, QString unit, std::optional<double> value, QString position, QString node = {},
                   QString element = {}, QString ip = {}) {
        if (value && !std::isfinite(*value))
            throw std::runtime_error("非有限场量");
        QStringList line{q.source,
                         QString::fromStdString(q.step.name),
                         QString::number(q.frame + 1),
                         title,
                         var,
                         component,
                         native ? unit : QString("模型单位"),
                         value ? QString::number(*value, 'g', 17) : QString{},
                         position,
                         node,
                         element,
                         ip,
                         "全局 XYZ"};
        if (out.count++ < 500)
            out.rows << line;
        if (!csv.isEmpty())
            write(line);
    };
    auto want = [&](QString v) { return q.variable.isEmpty() || q.variable == v; };
    auto unavailable = [&](QString v) { row(v, "", "", {}, "不可用 / 未输出"); };
    bool u = fields.displacement && frame.nodal.displacements.size() == 3 * mesh.nodes.size();
    bool rf = native && fields.reaction && frame.nodal.reactions.size() == 3 * mesh.nodes.size();
    Constraints prescribed;
    if (native)
        prescribed = constraints(*q.study, q.grid);
    std::map<MeshId, Force> force;
    if (native && (all || !surface.empty())) {
        if (all)
            force = pressureForces(m, m.steps.front());
        else {

            for (auto &load : m.steps.front().pressures) {
                FEModel local;
                local.mesh = mesh;
                local.steps.emplace_back();
                auto &faces = local.surfaces[load.surface];
                for (auto face : m.surfaces.at(load.surface))
                    if (selected.count({face.elementId, face.number}))
                        faces.push_back(face);
                if (faces.empty())
                    continue;
                local.steps.front().pressures.push_back(load);
                for (auto &[id, f] : pressureForces(local, local.steps.front()))
                    for (int d = 0; d < 3; ++d)
                        force[id][d] += f[d];
            }
        }
    }
    Force lo{}, hi{}, mean{}, F{}, M{}, R{}, T{};
    std::array<MeshId, 3> minId{}, maxId{};
    double area = 0;
    bool first = true;
    for (size_t i = 0; i < mesh.nodes.size(); ++i) {
        auto &node = mesh.nodes[i];
        auto id = node.id;
        if (!all && !nodes.count(id))
            continue;
        double w = weights.count(id) ? weights.at(id) : 0.;
        area += w;
        Force v = force.count(id) ? force.at(id) : Force{}, r{};
        for (int d = 0; d < 3; ++d) {
            if (u) {
                auto x = frame.nodal.displacements.at(3 * i + d);
                if (!std::isfinite(x))
                    throw std::runtime_error("非有限位移");
                if (first || x < lo[d]) {
                    lo[d] = x;
                    minId[d] = id;
                }
                if (first || x > hi[d]) {
                    hi[d] = x;
                    maxId[d] = id;
                }
                mean[d] += w * x;
            }
            if (rf && prescribed.count({id, d + 1}))
                r[d] = frame.nodal.reactions.at(3 * i + d);
        }
        // The cross product depends on the other two components at the same node.
        auto externalMoment = moment(node.coordinates, v);
        auto reactionMoment = moment(node.coordinates, r);
        for (int d = 0; d < 3; ++d) {
            F[d] += v[d];
            R[d] += r[d];
            M[d] += externalMoment[d];
            T[d] += reactionMoment[d];
        }
        first = false;
    }
    if (want("U") && !u)
        unavailable("U");
    if (want("RF") && !rf)
        unavailable("RF");
    if (want("F") && (!native || (!all && surface.empty())))
        unavailable("F");
    if (want("F") && area > 0)
        row("AREA", "", "mm²", area, "离散面");
    for (int d = 0; d < 3; ++d) {
        auto key = QString::number(d + 1);
        if (want("U") && u) {
            row("Umin", key, "mm", lo[d], "节点最小值", QString::number(minId[d]));
            row("Umax", key, "mm", hi[d], "节点最大值", QString::number(maxId[d]));
            if (area > 0)
                row("Umean", key, "mm", mean[d] / area, "面积加权");
        }
        if (want("RF") && rf) {
            row("RF", key, "N", R[d], "约束自由度合计");
            row("RM", key, "N·mm", T[d], "反力矩 / 原点");
        }
        if (want("F") && native && (all || area > 0)) {
            row("F", key, "N", F[d], "压力合力");
            row("M", key, "N·mm", M[d], "压力矩 / 原点");
            if (all && rf) {
                row("F+RF", key, "N", F[d] + R[d], "全模型平衡");
                row("M+RM", key, "N·mm", M[d] + T[d], "全模型平衡");
            }
        }
    }
    for (size_t i = 0; i < mesh.nodes.size(); ++i) {
        auto id = mesh.nodes[i].id;
        if (!all && !nodes.count(id))
            continue;
        auto node = QString::number(id);
        if (want("F") && weights.count(id))
            row("dA", "", "mm²", weights.at(id), "节点面积权重", node);
        for (int d = 0; d < 3; ++d) {
            auto key = QString::number(d + 1);
            if (native && ((want("F") && (all || area > 0)) || (want("RF") && rf)))
                row("X", key, "mm", mesh.nodes[i].coordinates[d], "未变形坐标", node);
            if (want("U") && u)
                row("U", key, "mm", frame.nodal.displacements[3 * i + d], "节点", node);
            if (want("RF") && rf && prescribed.count({id, d + 1}))
                row("RF", key, "N", frame.nodal.reactions[3 * i + d], "约束节点", node);
            if (want("F") && force.count(id))
                row("F", key, "N", force.at(id)[d], "一致节点力", node);
        }
    }
    const QStringList labels = {"11", "22", "33", "12", "13", "23"};
    for (QString variable : {"S", "E"})
        if (want(variable)) {
            bool stress = variable == "S";
            QString unit = stress ? "MPa" : "1";
            if (!(stress ? fields.stress : fields.strain) || frame.material.integrationPoints.size() != mesh.elements.size()) {
                unavailable(variable);
                continue;
            }
            for (size_t i = 0; i < mesh.elements.size(); ++i) {
                auto id = mesh.elements[i].id;
                if (!all && !elements.count(id))
                    continue;
                int j = 0;
                for (auto &ip : frame.material.integrationPoints[i]) {
                    ++j;
                    for (int d = 0; d < 6; ++d)
                        row(variable, labels[d], unit, stress ? ip.stress[d] : ip.strain[d], "关联单元积分点", {}, QString::number(id),
                            QString::number(j));
                }
            }
            for (size_t i = 0; i < frame.material.nodes.size(); ++i) {
                auto id = mesh.nodes.at(i).id;
                if (!all && !nodes.count(id))
                    continue;
                for (int d = 0; d < 6; ++d) {
                    double x = frame.material.nodes[i][d + (stress ? 6 : 0)];
                    row(variable, labels[d], unit, std::isfinite(x) ? std::optional<double>(x) : std::nullopt,
                        std::isfinite(x) ? "节点外推平均" : "不可用", QString::number(id));
                }
            }
        }
    if (!csv.isEmpty()) {
        if (!file.flush() || !file.rename(csv))
            throw std::runtime_error(file.errorString().toStdString());
        file.setAutoRemove(false);
    }
    return out;
}
}  // namespace cae