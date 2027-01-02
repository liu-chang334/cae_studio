#include "MultiChecks.h"
#include "MultiFixture.h"
#include "NativeResults.h"
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <limits>
QByteArray read(const QString &path) {
    QFile f(path);
    ensure(f.open(QIODevice::ReadOnly), "read");
    return f.readAll();
}
void write(const QString &path, QByteArray bytes) {
    QFile f(path);
    ensure(f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size(), "write");
}
int main() try {
    QTemporaryDir dir;
    ensure(dir.isValid(), "temp");
    auto p = compression();
    auto grid = cae::blockMesh(p.part, 20);
    auto cp = dir.filePath("C.caeproj"), dp = dir.filePath("D.caeproj");
    auto solve = [&](const QString &path) {
        auto m = cae::prepareInput(p, &p.part, &grid).model.value();
        auto key = cae::inputIdentity(m, p.backend);
        auto result = solveSteps(m, LinearStaticConstraintMethod::Reduction, linalg::MatrixStorage::Sparse,
                                 linalg::SparseSolverMethod::NativePcg);
        cae::NativeRun run{cae::newId(), key, 1};
        cae::saveResults(path, p, grid, run, result);
        auto copy = NativeProject::load(path);
        auto recovered = cae::recoverResults(path, copy, grid);
        ensure(recovered.model.has_value(), recovered.status.toStdString());
        verifyCD(*recovered.model, recovered.steps.at(0), path == dp, false);
        ensure(recovered.steps[0].report.summary() == result[0].report.summary(), "summary");
        auto before = read(path);
        for (int kind = 0; kind < 3; ++kind) {
            auto bad = result;
            auto &frame = bad.front().frames.front();
            auto nan = std::numeric_limits<double>::quiet_NaN();
            if (!kind)
                frame.nodal.reactions.front() = nan;
            if (kind == 1)
                frame.material.integrationPoints.front().front().strain[0] = nan;
            if (kind == 2)
                frame.nodal.displacements.front() = nan;
            bool rejected = false;
            try {
                cae::validateNativeFields(bad, m);
            } catch (const std::exception &e) {
                rejected = true;
                std::cout << e.what() << std::endl;
            }
            ensure(rejected, "non-finite native output accepted");
        }
        auto invalid = p;
        invalid.lastReport = QString(1100000, 'x');
        bool failed = false;
        try {
            cae::saveResults(path, invalid, grid, run, result);
        } catch (const std::exception &) {
            failed = true;
        }
        ensure(failed && read(path) == before && cae::recoverResults(path, copy, grid).model.has_value(),
               "pair lost after late failure");
        auto m2 = m;
        m2.mesh.nodes[0].coordinates[1] += .0001;
        ensure(cae::inputIdentity(m2, p.backend) != key, "coordinate identity");
        m2 = m;
        std::swap(m2.mesh.elements[0].nodeIds[0], m2.mesh.elements[0].nodeIds[1]);
        ensure(cae::inputIdentity(m2, p.backend) != key, "connectivity identity");
        return dir.filePath(copy.result["file"].toString());
    };
    auto c = solve(cp);
    driveEnd(p);
    auto d = solve(dp);
    auto verify = [&](QString path, bool expected) {
        auto project = NativeProject::load(path);
        auto r = cae::recoverResults(path, project, grid);
        std::cout << r.status.toStdString() << std::endl;
        ensure(r.model.has_value() == expected && r.steps.empty() != expected, "recovery state");
    };
    auto cb = read(c), db = read(d);
    write(c, db);
    write(d, cb);
    verify(cp, false);
    verify(dp, false);
    write(c, cb.left(128));
    verify(cp, false);
    auto changed = cb;
    changed[changed.size() - 3] ^= 1;
    write(c, changed);
    verify(cp, false);
    ensure(QFile::rename(c, c + ".tmp"), "move");
    verify(cp, false);
    write(c, cb);
    auto original = NativeProject::load(cp);
    auto renamed = original;
    renamed.stepName = "重命名";
    renamed.materialName = "材料";
    renamed.study.regions[0].name = "Set C";
    std::reverse(renamed.study.conditions.begin(), renamed.study.conditions.end());
    renamed.save(cp, original.result);
    verify(cp, true);
    for (int i = 0; i < 5; ++i) {
        auto bad = original;
        if (i == 0)
            bad.result["version"] = 7;
        if (i == 1)
            bad.result["file"] = "../outside.results";
        if (i == 2)
            bad.study.conditions.last().pressure = 3;
        if (i == 3)
            bad.backend = "Eigen Cholesky";
        if (i == 4)
            bad.result["relative"] = 0;
        bad.save(cp, bad.result);
        verify(cp, false);
    }
    original.save(cp, original.result);
    QDir root(dir.path());
    ensure(root.mkdir("moved"), "mkdir");
    auto moved = dir.filePath("moved/C.caeproj");
    ensure(QFile::copy(cp, moved) && QFile::copy(c, dir.filePath("moved/" + original.result["file"].toString())), "portable");
    verify(moved, true);
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
