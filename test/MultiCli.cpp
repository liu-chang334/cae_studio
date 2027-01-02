#include "AbaqusInpReader.h"
#include "DisplacementResultIO.h"
#include "MultiChecks.h"
#include "StepResultIO.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>

int main(int argc, char **argv) try {
    QCoreApplication app(argc, argv);
    auto args = app.arguments();
    QTemporaryDir dir;
    ensure(dir.isValid(), "temporary directory");
    for (QString name : {"C20", "C10", "D20", "D10", "modal"}) {
        bool modal = name == "modal";
        QString input = modal ? args.at(3) : args.at(2) + "/" + name + ".inp", error;
        auto in = AbaqusInpReader{}.read(QFileInfo(input).filesystemAbsoluteFilePath());
        ensure(in.success(), in.error);
        auto &m = in.model;
        if (!modal) {
            auto bad = m.steps.front();
            bad.pressures.push_back(bad.pressures.back());
            try {
                pressureForces(m, bad);
                throw std::runtime_error("duplicate accepted");
            } catch (const std::invalid_argument &e) {
                ensure(std::string(e.what()).find("Duplicate pressure face") != std::string::npos, e.what());
            }
        }
        for (QString method : {"eigen", "native"}) {
            if (modal && method == "native")
                continue;
            QString output = dir.filePath(name + method + ".results");
            QProcess p;
            p.start(args.at(1), {input, output, method, "reduction"});
            ensure(p.waitForFinished(60000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0,
                   p.readAllStandardError().toStdString() + " CLI failed");
            auto log = p.readAllStandardOutput();
            std::cout << name.toStdString() << " " << log.toStdString() << std::flush;
            auto results = StepResultIO::load(output, m.mesh, DisplacementResultIO::fingerprint(input, error), error);
            ensure(results.size() == 1, error.toStdString());
            auto &r = results.front();
            if (modal) {
                ensure(r.fields.displacement && !r.fields.reaction && !r.fields.material() && r.frames.size() == 5 &&
                           r.frames[0].nodal.reactions.empty(),
                       "modal field presence");
                continue;
            }
            ensure(log.contains(method == "eigen" ? "Eigen Cholesky" : "Native CSR PCG") && log.contains("relative="),
                   "backend or report");
            bool ok;
            double rho = log.mid(log.indexOf("relative=") + 9).trimmed().toDouble(&ok);
            ensure(ok && rho >= 0 && rho < 1e-9, "residual");
            verifyCD(m, r, name.startsWith('D'), name.endsWith("10"));
        }
    }
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
