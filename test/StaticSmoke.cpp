#include "MultiChecks.h"
#include "ReferenceDeck.h"
#include "StepAnalysis.h"
#include "Study.h"
#include "StudyFixture.h"
#include <cmath>
#include <iomanip>
#include <iostream>
void near(double a, double b, double tol) {
    if (!(std::abs(a - b) <= tol))
        throw std::runtime_error("Static mismatch " + std::to_string(a));
}
int main() {
    auto s = fixtureStudy();
    for (double h : {20., 10.}) {
        auto grid = cae::blockMesh({}, h);
        auto m = cae::staticModel(grid, s);
        for (auto method : {linalg::SparseSolverMethod::EigenCholesky, linalg::SparseSolverMethod::NativePcg}) {
            auto results = solveSteps(m, LinearStaticConstraintMethod::Reduction, linalg::MatrixStorage::Sparse, method);
            auto &report = results.at(0).report;
            ensure(report.relative >= 0 && report.relative < 1e-9 && std::isfinite(report.freeNorm), "A original residual");
            MaxError u, e, sigma;
            auto &frame = results.at(0).frames.at(0);
            double left = 0, right = 0, maxE = 0, maxS = 0;
            for (std::size_t i = 0; i < m.mesh.nodes.size(); ++i) {
                auto x = m.mesh.nodes[i].coordinates[0];
                u.add(frame.nodal.displacements[3 * i], .001 * x);
                near(frame.nodal.displacements[3 * i], .001 * x, 1e-10);
                if (x == 0)
                    left += frame.nodal.reactions[3 * i];
                if (x == 100)
                    right += frame.nodal.reactions[3 * i];
            }
            for (auto &points : frame.material.integrationPoints)
                for (auto &pt : points) {
                    e.add(pt.strain[0], .001);
                    sigma.add(pt.stress[0], 210);
                    near(pt.strain[0], .001, 1e-12);
                    near(pt.stress[0], 210, 1e-6);
                    maxE = std::max(maxE, std::abs(pt.strain[0] - .001));
                    maxS = std::max(maxS, std::abs(pt.stress[0] - 210));
                }
            std::cout << results.front().report.summary() << " " << std::setprecision(14) << "h=" << h
                      << " nodes=" << m.mesh.nodes.size() << " hex=" << m.mesh.elements.size() << " maxEerr=" << maxE
                      << " maxSerr=" << maxS << " RF=" << left << "," << right << std::endl;
            u.check("A U", 1e-10);
            e.check("A E", 1e-12);
            sigma.check("A S", 1e-6);
            compare("A left", left, -315000, 1e-5);
            compare("A right", right, 315000, 1e-5);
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
