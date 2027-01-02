#include "ReferenceDeck.h"
#include "StepAnalysis.h"
#include "Study.h"
#include <cmath>
#include <iomanip>
#include <iostream>
void near(double a, double b, double tol) {
    if (!(std::abs(a - b) <= tol))
        throw std::runtime_error("Static mismatch " + std::to_string(a));
}
int main() {
    cae::Study s;
    s.fixed = "XMin";
    s.driven = "XMax";
    for (double h : {20., 10.}) {
        auto grid = cae::blockMesh({}, h);
        auto m = cae::staticModel(grid, s);
        for (auto method : {linalg::SparseSolverMethod::EigenCholesky, linalg::SparseSolverMethod::NativePcg}) {
            auto results = solveSteps(m, LinearStaticConstraintMethod::Reduction, linalg::MatrixStorage::Sparse, method);
            auto &frame = results.at(0).frames.at(0);
            double left = 0, right = 0, maxE = 0, maxS = 0;
            for (std::size_t i = 0; i < m.mesh.nodes.size(); ++i) {
                auto x = m.mesh.nodes[i].coordinates[0];
                near(frame.nodal.displacements[3 * i], .001 * x, 1e-10);
                if (x == 0)
                    left += frame.nodal.reactions[3 * i];
                if (x == 100)
                    right += frame.nodal.reactions[3 * i];
            }
            for (auto &points : frame.material.integrationPoints)
                for (auto &pt : points) {
                    near(pt.strain[0], .001, 1e-12);
                    near(pt.stress[0], 210, 1e-6);
                    maxE = std::max(maxE, std::abs(pt.strain[0] - .001));
                    maxS = std::max(maxS, std::abs(pt.stress[0] - 210));
                }
            std::cout << results.front().report.summary() << " " << std::setprecision(14) << "h=" << h
                      << " nodes=" << m.mesh.nodes.size() << " hex=" << m.mesh.elements.size() << " maxEerr=" << maxE
                      << " maxSerr=" << maxS << " RF=" << left << "," << right << std::endl;
            near(left, -315000, 1e-5);
            near(right, 315000, 1e-5);
            if (method == linalg::SparseSolverMethod::NativePcg) {
                const std::string name = h == 20 ? "blockA1" : "blockA2";
                fs::create_directories(name);
                writeDeck(fs::path(name) / (name + ".inp"), m);
                exportFields(fs::path(name) / "native.csv", m, frame);
            }
        }
    }
}
