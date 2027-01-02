#include "MultiChecks.h"
#include "MultiFixture.h"
#include "RegionReport.h"
#include <QCoreApplication>
#include <QProcess>
#include <QTemporaryDir>
int main(int argc, char **argv) try {
    QCoreApplication app(argc, argv);
    auto args = app.arguments();
    QTemporaryDir dir;
    ensure(dir.isValid(), "tmp");
    for (QString name : {"B", "C", "D"}) {
        auto p = name == "B" ? NativeProject::load(args.at(1)) : compression();
        if (name == "D")
            driveEnd(p);
        auto grid =
            name == "B" ? cae::plateMesh(cad::build(p.part), p.study.seed, p.study.chord) : cae::blockMesh(p.part, p.study.seed);
        auto m = cae::staticModel(grid, p.study);
        auto r = solveSteps(m, LinearStaticConstraintMethod::Reduction, linalg::MatrixStorage::Sparse,
                            linalg::SparseSolverMethod::NativePcg)
                     .at(0);
        auto report = [&](QString label, QString id) {
            auto summary = cae::regionReport({m, r, 0, "计算, \"一\"", id, {}, &p.study, &grid}, dir.filePath(name + label + ".csv"));
            std::cout << name.toStdString() << " " << label.toStdString() << " rows=" << summary.count << std::endl;
        };
        report("all", {});
        report("side", p.study.regions[name == "B" ? 1 : 4].id);
        if (name == "D") {
            report("left", p.study.regions[0].id);
            report("right", p.study.regions.last().id);
        }
        r.fields.reaction = false;
        r.frames[0].nodal.reactions.clear();
        auto missing = cae::regionReport({m, r, 0, name, {}, "RF", &p.study, &grid});
        ensure(missing.rows.size() == 1 && missing.rows[0][7].isEmpty(), "missing RF");
    }
    QProcess python;
    python.setProcessChannelMode(QProcess::MergedChannels);
    python.start(args[2], {"-X", "utf8", args[3], dir.path()});
    bool ok = python.waitForFinished(60000);
    std::cout << python.readAll().toStdString() << std::endl;
    ensure(ok && python.exitCode() == 0, "independent CSV verification");
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
