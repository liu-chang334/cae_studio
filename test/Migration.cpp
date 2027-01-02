#include "MultiChecks.h"
#include "NativeProject.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
int main(int argc, char **argv) try {
    QTemporaryDir tmp;
    auto path = tmp.filePath("saved.caeproj");
    ensure(tmp.isValid(), "temp");
    for (int i = 1; i < argc; i++) {
        auto p = NativeProject::load(argv[i]);
        auto &s = p.study;
        bool plate = !p.part.holes.empty();
        ensure(s.regions.size() == 2 && s.conditions.size() == 2 && s.conditions[0].initial && s.conditions[1].load() == plate &&
                   s.regions[0].roles == QStringList{"XMin"} && s.regions[1].roles == QStringList{"XMax"},
               "legacy conditions");
        ensure(p.material && p.section && p.assigned && p.instance && p.step && p.meshed && !p.jobName.isEmpty(), "legacy flags");
        p.save(path);
        auto q = NativeProject::load(path);
        ensure(p.json() == q.json() && !q.json().contains("fixed"), "round trip");
        auto solve = [&](const NativeProject &v) {
            auto &a = v.study;
            auto grid = plate ? cae::plateMesh(cad::build(v.part), a.seed, a.chord) : cae::blockMesh(v.part, a.seed);
            auto m = cae::staticModel(grid, a, v.materialName.toStdString(), v.stepName.toStdString());
            ensure(m.steps.size() == 1 && m.steps.front().boundaries.size() == (plate ? 3 : 4) &&
                       m.steps.front().pressures.size() == int(plate),
                   "legacy step");
            auto r = solveSteps(m, LinearStaticConstraintMethod::Reduction, linalg::MatrixStorage::Sparse,
                                linalg::SparseSolverMethod::NativePcg)
                         .at(0);
            ensure(r.report.relative < 1e-9, "rho");
            auto &f = r.frames.at(0);
            double rf = 0;
            for (size_t j = 0; j < m.mesh.nodes.size(); ++j)
                if (m.mesh.nodes[j].coordinates[0] == 0)
                    rf += f.nodal.reactions[3 * j];
            std::cout << argv[i] << " " << m.mesh.nodes.size() << "/" << m.mesh.elements.size() << " " << r.report.summary()
                      << std::endl;
            compare("RF", rf, plate ? 1500 : -315000, 1e-5);
            return f;
        };
        auto x = solve(p), y = solve(q);
        ensure(x.nodal.displacements == y.nodal.displacements && x.nodal.reactions == y.nodal.reactions &&
                   x.material.nodes == y.material.nodes,
               "field mismatch");
        q.jobName.clear();
        q.save(path);
        ensure(NativeProject::load(path).jobName.isEmpty(), "empty job");
        for (int k = 0; k < 5; k++) {
            auto o = p.json();
            auto a = o["conditions"].toArray();
            auto c = a[1].toObject();
            if (k == 0)
                o["version"] = 4;
            if (k == 1)
                c["region"] = "missing";
            if (k == 2)
                c["id"] = a[0].toObject()["id"].toString();
            if (k == 3)
                c["region"] = plate ? s.regions[0].id : "";
            a[1] = c;
            o["conditions"] = a;
            QFile out(path);
            ensure(out.open(QIODevice::WriteOnly), "fixture");
            out.write(k == 4 ? QByteArray("{") : QJsonDocument(o).toJson());
            out.close();
            try {
                NativeProject::load(path);
            } catch (const std::exception &e) {
                std::cout << e.what() << std::endl;
                continue;
            }
            throw std::runtime_error("invalid document accepted");
        }
    }
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
