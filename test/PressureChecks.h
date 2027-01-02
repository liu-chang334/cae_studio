#pragma once
#include "Pressure.h"
#include "StepAnalysis.h"
#include "Study.h"
#include <cmath>
#include <iomanip>
#include <iostream>
inline void near(double x, double y, double tol = 1e-7) {
    if (!(std::abs(x - y) < tol))
        throw std::runtime_error("expected " + std::to_string(y) + " got " + std::to_string(x));
}
inline auto checkForces(const FEModel &m, Force expected, Force moment) {
    auto f = pressureForces(m, m.steps.front());
    Force total{}, torque{};
    for (auto &n : m.mesh.nodes) {
        if (!f.count(n.id))
            continue;
        auto &v = f.at(n.id);
        auto &x = n.coordinates;
        for (int i = 0; i < 3; ++i) {
            int j = (i + 1) % 3, k = (i + 2) % 3;
            total[i] += v[i];
            torque[i] += x[j] * v[k] - x[k] * v[j];
        }
    }
    for (int i = 0; i < 3; ++i) {
        near(total[i], expected[i]);
        near(torque[i], moment[i]);
    }
    std::cout << std::setprecision(14) << "F " << total[0] << " " << total[1] << " " << total[2] << " M " << torque[0] << " "
              << torque[1] << " " << torque[2] << std::endl;
    return f;
}
inline StepResult solvePressure(const FEModel &m, int d, double reaction,
                                linalg::SparseSolverMethod method = linalg::SparseSolverMethod::NativePcg) {
    auto step = solveSteps(m, LinearStaticConstraintMethod::Reduction, linalg::MatrixStorage::Sparse, method).at(0);
    auto &frame = step.frames.at(0).nodal;
    double rf = 0;
    for (std::size_t i = d; i < frame.reactions.size(); i += 3)
        rf += frame.reactions[i];
    std::cout << m.mesh.elements.size() << " cells " << step.report.summary() << " RF=" << rf
              << " lastU2=" << frame.displacements.at(frame.displacements.size() - 2) << std::endl;
    near(rf, reaction, 1e-4);
    near(step.report.relative, 0, 1e-9);
    return step;
}
