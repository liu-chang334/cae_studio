#include "AbaqusInpReader.h"
#include "PardisoSolver.h"
#include "StepAnalysis.h"
#include "Study.h"
#include <cmath>
#include <iomanip>
#include <iostream>
using Method = linalg::SparseSolverMethod;
StepResult run(const FEModel &m, Method method) {
    auto result = solveSteps(m, LinearStaticConstraintMethod::Reduction, linalg::MatrixStorage::Sparse, method).at(0);
    std::cout << result.report.summary() << std::endl;
    if (!(result.report.relative < 1e-9) || (method == Method::NativePcg && result.report.backend != "Native CSR PCG"))
        throw std::runtime_error("residual or backend");
    return result;
}
void compare(const FEModel &m, bool job) {
    auto baseline = run(m, Method::EigenCholesky);
    const auto &a = baseline.frames.at(0).nodal;
    for (auto method : {Method::NativePcg, Method::Pardiso}) {
        if (method == Method::Pardiso && !linalg::PardisoSolver::available()) {
            std::cout << "PARDISO unavailable\n";
            continue;
        }
        auto r = run(m, method);
        auto &b = r.frames.at(0).nodal;
        double maxU = 0, maxRF = 0, left = 0, right = 0;
        for (std::size_t i = 0; i < a.displacements.size(); ++i) {
            maxU = std::max(maxU, std::abs(a.displacements[i] - b.displacements.at(i)));
            maxRF = std::max(maxRF, std::abs(a.reactions[i] - b.reactions.at(i)));
            if (job && i % 3 == 1)
                left += b.reactions[i];
            if (!job && i % 3 == 0)
                (m.mesh.nodes[i / 3].coordinates[0] == 0 ? left : right) += b.reactions[i];
        }
        std::cout << std::setprecision(14) << "maxDU=" << maxU << " maxDRF=" << maxRF << " left=" << left << " right=" << right
                  << " lastU2=" << b.displacements[b.displacements.size() - 2] << std::endl;
        if (!(maxU < 1e-9 && maxRF < 1e-4 && std::abs(left - (job ? 78000 : -315000)) < 1e-4 &&
              std::abs(right - (job ? 0 : 315000)) < 1e-4))
            throw std::runtime_error("comparison failed");
    }
}
int main(int argc, char **argv) {
    cae::Study s;
    s.fixed = "XMin";
    s.driven = "XMax";
    for (double h : {20., 10.})
        compare(cae::staticModel(cae::blockMesh({}, h), s), false);
    compare(AbaqusInpReader{}.read(argv[1]).model, true);
    auto free = cae::staticModel(cae::blockMesh({}, 20), s);
    free.steps[0].boundaries.resize(1);
    try {
        run(free, Method::NativePcg);
    } catch (const std::exception &e) {
        std::cout << e.what() << std::endl;
        return std::string(e.what()).find("rigid body") == std::string::npos;
    }
    return 1;
}
