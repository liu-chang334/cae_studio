#include "NativeResults.h"
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <cmath>
namespace cae {
namespace {
using Hash = QCryptographicHash;
void require(bool ok, QString message) {
    if (!ok)
        throw std::runtime_error(message.toStdString());
}
QString digest(const QString &path, const QJsonObject &metadata) {
    QFile f(path);
    Hash h(Hash::Sha256);
    h.addData(QJsonDocument(metadata).toJson(QJsonDocument::Compact));
    require(f.open(QIODevice::ReadOnly) && h.addData(&f), "结果文件无法读取");
    return QString::fromLatin1(h.result().toHex());
}
}  // namespace
void validateNativeFields(const std::vector<StepResult> &v, const FEModel &m) {
    require(v.size() == 1 && v[0].frames.size() == 1, "结果步帧不完整");
    auto &t = v.front();
    auto &f = t.frames.front();
    require(t.fields.displacement && t.fields.reaction && t.fields.stress && t.fields.strain && !t.fields.rotation &&
                !t.fields.reactionMoment && !f.frequency && f.nodal.time == m.steps.front().duration,
            "静力结果字段不完整");
    auto n = m.mesh.nodes.size();
    require(f.nodal.displacements.size() == 3 * n && f.nodal.reactions.size() == 3 * n && f.material.nodes.size() == n &&
                f.material.integrationPoints.size() == m.mesh.elements.size(),
            "结果网格不符");
    for (auto &values : {&f.nodal.displacements, &f.nodal.reactions})
        for (double v : *values)
            require(std::isfinite(v), "非有限位移或反力");
    for (auto &node : f.material.nodes)
        for (double v : node)
            require(std::isfinite(v), "非有限节点场");
    for (size_t i = 0; i < m.mesh.elements.size(); ++i) {
        for (const auto &ip : f.material.integrationPoints[i])
            for (int d = 0; d < 6; ++d)
                require(std::isfinite(ip.strain[d]) && std::isfinite(ip.stress[d]), "非有限积分点场");
        require(f.material.integrationPoints[i].size() == (m.mesh.elements[i].formulation == ElementFormulation::C3D4 ? 1 : 8),
                "积分点数不符");
    }
}
QByteArray inputIdentity(const FEModel &m, const QString &backend) {
    // Fixed stream schema. Preserve mesh order (field storage), canonicalize unordered loads/constraints.
    QByteArray buffer;
    QDataStream data(&buffer, QIODevice::WriteOnly);
    data.setVersion(QDataStream::Qt_6_0);
    Hash hash(Hash::Sha256);
    auto flush = [&] {
        hash.addData(buffer);
        data.device()->seek(0);
        buffer.clear();
    };
    const auto &step = m.steps.at(0);
    auto &o = step.output;
    auto &f = o.fields;
    data << QByteArray("CAEStudio/static-v1/small-strain/sparse/reduction") << backend << qint32(step.type()) << step.duration
         << step.isPerturbation() << f.displacement << f.reaction << f.strain << f.stress << f.rotation << f.reactionMoment
         << quint64(o.frequency.value_or(0)) << quint64(o.intervals.value_or(0));
    auto mat = m.matDatabase.materials.at(0).elastic.value();
    data << mat.youngModulus << mat.poissonRatio << quint64(m.mesh.nodes.size());
    for (auto &n : m.mesh.nodes) {
        data << qint64(n.id);
        for (auto x : n.coordinates)
            data << x;
        if (buffer.size() > 65536)
            flush();
    }
    data << quint64(m.mesh.elements.size());
    for (auto &e : m.mesh.elements) {
        data << qint64(e.id) << qint32(e.formulation) << qint32(e.topology) << quint32(e.nodeIds.size());
        for (auto id : e.nodeIds)
            data << qint64(id);
        if (buffer.size() > 65536)
            flush();
    }
    std::map<std::pair<MeshId, int>, double> bc, pressures;
    for (auto &b : step.boundaries)
        forEachTargetNode(m.mesh.nodeSets, b.target, [&](MeshId id) { bc[{id, b.degreeOfFreedom}] = b.displacement; });
    for (auto &load : step.pressures)
        for (auto face : m.surfaces.at(load.surface))
            pressures[{face.elementId, face.number}] = load.value;
    for (auto *items : {&bc, &pressures}) {
        data << quint64(items->size());
        for (auto &[key, v] : *items)
            data << qint64(key.first) << qint32(key.second) << (v == 0. ? 0. : v);
    }
    require(data.status() == QDataStream::Ok, "无法计算输入标识");
    flush();
    return hash.result().toHex();
}
void saveResults(const QString &path, const NativeProject &p, const PartMesh &grid, const NativeRun &run,
                 const std::vector<StepResult> &steps) {
    auto input = prepareInput(p, &p.part, &grid, false);
    require(input.model && p.meshed && !run.id.isEmpty() && run.input == inputIdentity(*input.model, p.backend),
            "输入已改变，不能保存为当前结果");
    validateNativeFields(steps, *input.model);
    auto &r = steps.front().report;
    require(r.backend == p.backend && r.relative >= 0 && r.relative < 1e-9 && std::isfinite(r.freeNorm), "未通过残差或后端检查");
    auto file = "caestudio-" + newId() + ".results";
    auto target = QFileInfo(path).absoluteDir().filePath(file);
    require(!QFileInfo::exists(target), "结果文件名冲突");
    QJsonObject ref{{"version", 1},
                    {"file", file},
                    {"input", QString::fromLatin1(run.input)},
                    {"run", run.id},
                    {"revision", QString::number(run.revision)},
                    {"backend", p.backend},
                    {"reason", QString::fromStdString(r.reason)},
                    {"iterations", qint64(r.iterations)},
                    {"residual", r.freeNorm},
                    {"relative", r.relative}};
    QString error;
    if (!StepResultIO::save(target, grid.mesh, steps, run.input, error))
        throw std::runtime_error(error.toStdString());
    ref["sha256"] = digest(target, ref);
    p.save(path, ref);
}
Recovery recoverResults(const QString &path, const NativeProject &p, const PartMesh &grid) {
    Recovery v;
    try {
        auto meta = p.result;
        require(meta.value("version").toInt() == 1, "不支持的结果版本");
        auto leaf = meta["file"].toString();
        require(QRegularExpression(R"(\Acaestudio-[0-9a-f]{32}\.results\z)").match(leaf).hasMatch(), "结果路径无效");
        auto dir = QFileInfo(path).absoluteDir();
        QFileInfo file(dir.filePath(leaf));
        require(file.isFile(), "结果文件缺失");
        require(!file.isSymLink() && file.canonicalPath() == dir.canonicalPath(), "结果路径无效");
        auto input = prepareInput(p, &p.part, &grid, false);
        require(input.model.has_value(), "模型条件已更改");
        auto id = inputIdentity(*input.model, p.backend);
        require(id == meta["input"].toString().toLatin1() && p.backend == meta["backend"].toString(), "结果已过期 · 输入或网格不符");
        auto checksum = meta.take("sha256").toString();
        require(checksum == digest(file.absoluteFilePath(), meta), "结果损坏 · 校验失败");
        QString error;
        auto steps = StepResultIO::load(file.absoluteFilePath(), grid.mesh, id, error);
        require(!steps.empty(), error);
        validateNativeFields(steps, *input.model);
        auto &step = steps.front();
        step.name = p.stepName.toStdString();
        auto &r = step.report;
        r.backend = p.backend.toStdString();
        r.reason = meta["reason"].toString().toStdString();
        r.iterations = meta["iterations"].toInteger();
        r.relative = meta["relative"].toDouble(-1);
        r.freeNorm = meta["residual"].toDouble(-1);
        require(!r.reason.empty() && r.relative >= 0 && r.relative < 1e-9 && r.freeNorm >= 0 && std::isfinite(r.freeNorm) &&
                    meta["iterations"].toInteger(-1) >= 0 && !meta["run"].toString().isEmpty(),
                "作业摘要无效");
        v.run = {meta["run"].toString(), id, meta["revision"].toString().toULongLong()};
        v.status = "已验证 · 已恢复";
        v.model = std::move(input.model);
        v.steps = std::move(steps);
    } catch (const std::exception &e) {
        v.status = QString::fromUtf8(e.what()) + " · 请重新提交";
    }
    return v;
}
}  // namespace cae