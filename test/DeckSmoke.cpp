#include "AbaqusInpReader.h"
#include "DisplacementResultIO.h"
#include "MultiChecks.h"
#include "MultiFixture.h"
#include "NativeDeck.h"
#include "NativeInput.h"
#include "StepResultIO.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
int main(int argc, char **argv) try {
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    ensure(dir.isValid(), "tmp");
    auto args = app.arguments();
    for (QString name : {"A", "B", "C", "D"}) {
        auto p = name == "A" || name == "B" ? NativeProject::load(args[2] + "/" + name + ".caeproj") : compression();
        if (name == "D")
            driveEnd(p);
        p.materialName = QString(62, QChar(0x6750)) + " a";
        p.stepName = "步 1";
        p.study.regions[0].name = "AbC";
        p.study.regions[1].name = "abc";
        auto grid = p.part.holes.empty() ? cae::blockMesh(p.part, p.study.seed)
                                         : cae::plateMesh(cad::build(p.part), p.study.seed, p.study.chord);
        auto native = cae::prepareInput(p, &p.part, &grid).model.value();
        auto path = dir.filePath(name + ".inp"), result = dir.filePath(name + ".results");
        cae::writeInput(path, p, grid);
        QString error;
        auto hash = DisplacementResultIO::fingerprint(path, error);
        for (auto bad : {path, dir.filePath("x.caeproj"), dir.filePath("missing/sub.inp")}) {
            bool failed = false;
            try {
                cae::writeInput(bad, p, grid);
            } catch (const std::exception &e) {
                std::cout << e.what() << std::endl;
                failed = true;
            }
            ensure(failed && hash == DisplacementResultIO::fingerprint(path, error), "overwrite");
        }
        auto in = AbaqusInpReader{}.read(QFileInfo(path).filesystemAbsoluteFilePath());
        ensure(in.success(), in.error);
        auto &m = in.model;
        ensure(m.mesh.nodes.size() == grid.mesh.nodes.size() && m.mesh.elements.size() == grid.mesh.elements.size() &&
                   m.steps.size() == 1,
               "counts");
        for (size_t i = 0; i < m.mesh.nodes.size(); ++i)
            ensure(m.mesh.nodes[i].id == grid.mesh.nodes[i].id && m.mesh.nodes[i].coordinates == grid.mesh.nodes[i].coordinates,
                   "node");
        for (size_t i = 0; i < m.mesh.elements.size(); ++i)
            ensure(m.mesh.elements[i].id == grid.mesh.elements[i].id && m.mesh.elements[i].nodeIds == grid.mesh.elements[i].nodeIds &&
                       m.mesh.elements[i].formulation == grid.mesh.elements[i].formulation,
                   "element");
        auto prescribed = [](const FEModel &v) {
            std::map<std::pair<MeshId, int>, double> bc;
            for (auto &c : v.steps.front().boundaries)
                forEachTargetNode(v.mesh.nodeSets, c.target, [&](MeshId id) { bc[{id, c.degreeOfFreedom}] = c.displacement; });
            return bc;
        };
        ensure(prescribed(native) == prescribed(m) &&
                   pressureForces(m, m.steps.front()) == pressureForces(native, native.steps.front()),
               "physics mismatch");
        QProcess proc;
        proc.start(args.at(1), {path, result, "native", "reduction"});
        ensure(proc.waitForFinished(60000) && proc.exitCode() == 0, "CLI");
        std::cout << name.toStdString() << " " << proc.readAllStandardOutput().toStdString();
        auto restored = StepResultIO::load(result, m.mesh, hash, error);
        ensure(restored.size() == 1, error.toStdString());
        auto original = solveSteps(native, LinearStaticConstraintMethod::Reduction, linalg::MatrixStorage::Sparse,
                                   linalg::SparseSolverMethod::NativePcg);
        auto &a = original.at(0).frames.at(0);
        auto &b = restored.front().frames.at(0);
        compareFrames(m, a, b);
    }
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
