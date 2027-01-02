#include "AbaqusInpReader.h"
#include "DisplacementResultIO.h"
#include "StepResultIO.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <iostream>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    const char *stage = "arguments";
    try {
        using Method = linalg::SparseSolverMethod;
        if (args.size() < 3 || args.size() > 5)
            throw std::invalid_argument("usage: cae-solve input.inp output.results [eigen|native|pardiso] [reduction|penalty]");
        const auto solver = args.value(3, "eigen");
        const auto constraint = args.value(4, "reduction");
        if (QFileInfo(args[1]) == QFileInfo(args[2]))
            throw std::invalid_argument("output would overwrite input");
        const auto method = solver == "eigen"     ? Method::EigenCholesky
                            : solver == "native"  ? Method::NativePcg
                            : solver == "pardiso" ? Method::Pardiso
                                                  : throw std::invalid_argument("unknown solver");
        const auto bc = constraint == "reduction" ? LinearStaticConstraintMethod::Reduction
                        : constraint == "penalty" ? LinearStaticConstraintMethod::Penalty
                                                  : throw std::invalid_argument("unknown constraint method");
        stage = "read";
        QString error;
        const auto hash = DisplacementResultIO::fingerprint(args[1], error);
        if (hash.isEmpty())
            throw std::runtime_error(error.toStdString());
        const auto input = AbaqusInpReader().read(QFileInfo(args[1]).filesystemAbsoluteFilePath());
        if (!input.success())
            throw std::runtime_error(input.error);
        for (const auto &warning : input.warnings)
            std::cerr << warning << '\n';
        if (DisplacementResultIO::fingerprint(args[1], error) != hash)
            throw std::runtime_error("input changed while reading");
        stage = "solve";
        const auto results = solveSteps(input.model, bc, linalg::MatrixStorage::Sparse, method);
        stage = "write";
        if (!StepResultIO::save(args[2], input.model.mesh, results, hash, error))
            throw std::runtime_error(error.toStdString());
        for (const auto &step : results)
            std::cout << step.name << " frames=" << step.frames.size() << " " << step.report.summary() << '\n';
        return 0;
    } catch (const std::exception &e) {
        std::cerr << stage << ": " << e.what() << '\n';
        return 1;
    }
}
