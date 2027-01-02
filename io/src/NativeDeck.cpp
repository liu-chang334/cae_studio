#include "NativeDeck.h"
#include "NativeInput.h"
#include <QFileInfo>
#include <QJsonDocument>
#include <QTemporaryFile>
#include <QTextStream>

namespace cae {
void writeInput(const QString &path, const NativeProject &p, const PartMesh &grid) {
    if (!path.endsWith(".inp", Qt::CaseInsensitive) || QFileInfo::exists(path))
        throw std::invalid_argument("请指定尚不存在的 .inp 文件");
    auto input = prepareInput(p, &p.part, &grid);
    if (!input.model)
        throw std::invalid_argument(input.issues.front().second.toStdString());
    const auto &m = *input.model;
    const auto &step = m.steps.front();
    QTemporaryFile file(path + ".XXXXXX");
    if (!file.open())
        throw std::runtime_error(file.errorString().toStdString());
    QTextStream out(&file);
    out.setLocale(QLocale::c());
    out.setRealNumberPrecision(17);
    auto map = [&](QString code, QString id, QString name, QString region = {}) {
        QJsonObject record{{"key", code}, {"id", id}, {"name", name}};
        if (!region.isEmpty())
            record["region"] = region;
        out << "** " << QString::fromUtf8(QJsonDocument(record).toJson(QJsonDocument::Compact)) << "\n";
    };
    out << "*Heading\nCAEStudio / mm N MPa\n";
    map("BODY", p.study.owner, p.name);
    map("MAT1", "material", p.materialName);
    map("STATIC1", "step", p.stepName);
    map("SECTION1", "section", p.sectionName);
    map("INSTANCE1", "instance", p.instanceName);
    map("JOB1", "job", p.jobName);
    int n = 0;
    QMap<QString, QString> names;
    for (auto &r : p.study.regions) {
        auto k = (r.surface ? "SURF" : "SET") + QString::number(++n);
        names.insert(r.id, k);
        map(k, r.id, r.name);
    }
    for (auto &c : p.study.conditions)
        map((c.load() ? "P" : "BC") + QString::number(++n), c.id, c.name, names[c.region]);
    out << "*Node\n";
    for (auto &node : m.mesh.nodes) {
        out << node.id;
        for (double x : node.coordinates)
            out << ", " << x;
        out << "\n";
    }
    out << "*Element, type=" << (m.mesh.elements.front().formulation == ElementFormulation::C3D4 ? "C3D4" : "C3D8")
        << ", elset=BODY\n";
    for (auto &e : m.mesh.elements) {
        out << e.id;
        for (auto id : e.nodeIds)
            out << ", " << id;
        out << "\n";
    }
    for (auto &r : p.study.regions) {
        auto a = resolveRegion(grid, p.study, r);
        if (r.surface) {
            out << "*Surface, type=ELEMENT, name=" << names[r.id] << "\n";
            for (auto f : a.faces)
                out << f.elementId << ", S" << f.number << "\n";
        } else {
            out << "*Nset, nset=" << names[r.id] << "\n";
            for (auto id : a.nodes)
                out << id << "\n";
        }
    }
    auto el = m.matDatabase.materials.at(0).elastic.value();
    out << "*Solid Section, elset=BODY, material=MAT1\n,\n*Material, name=MAT1\n*Elastic\n"
        << el.youngModulus << ", " << el.poissonRatio << "\n*Step, name=STATIC1, nlgeom=NO\n*Static\n1., 1.\n*Boundary\n";
    size_t bc = 0, load = 0;
    for (auto &c : p.study.conditions)
        if (!c.load())
            for (auto v : c.u)
                if (v) {
                    auto &b = step.boundaries.at(bc++);
                    out << names[c.region] << ", " << b.degreeOfFreedom << ", " << b.degreeOfFreedom << ", " << b.displacement << "\n";
                }
    if (!step.pressures.empty())
        out << "*Dsload\n";
    for (auto &c : p.study.conditions)
        if (c.load())
            out << names[c.region] << ", P, " << step.pressures.at(load++).value << "\n";
    out << "*Output, field\n*Node Output\nU, RF\n*Element Output, position=INTEGRATION POINTS\nS, E\n*End Step\n";
    out.flush();
    if (out.status() != QTextStream::Ok || !file.flush() || !file.rename(path))
        throw std::runtime_error((path + " · " + file.errorString()).toStdString());
    file.setAutoRemove(false);
}
}  // namespace cae
