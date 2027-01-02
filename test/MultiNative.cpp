#include "MultiChecks.h"
#include "MultiFixture.h"
#include "NativeInput.h"
int main() try {
    using Method = linalg::SparseSolverMethod;
    for (double seed : {20., 10.}) {
        auto p = compression(seed);
        auto &s = p.study;
        auto grid = cae::blockMesh(p.part, seed);
        auto bad = s;
        auto x = bad.makeRegion("Same", true, {"ZMax"});
        bad.regions << x;
        bad.conditions << cae::Condition{cae::newId(), "Other", x.id, "pressure", false, {}, 0.};
        auto reject = [&](QString match) {
            try {
                cae::staticModel(grid, bad);
            } catch (const std::exception &e) {
                auto msg = QString::fromUtf8(e.what());
                std::cout << e.what() << std::endl;
                ensure(msg.contains(match), "wrong pressure diagnostic");
                return;
            }
            throw std::runtime_error("invalid pressure accepted");
        };
        reject("Other (Same)");
        bad.regions.last().roles.clear();
        reject("Other");
        bad = s;
        bad.conditions.last().pressure = 0;
        auto m = cae::staticModel(grid, bad);
        auto f = pressureForces(m, m.steps.front());
        auto onlyEnd = m.steps.front();
        onlyEnd.pressures.pop_back();
        auto ref = pressureForces(m, onlyEnd);
        for (auto &item : f)
            ensure(ref[item.first] == item.second, "zero side pressure changed end loading");
        auto onlyZero = m.steps.front();
        onlyZero.pressures.erase(onlyZero.pressures.begin());
        for (auto &item : pressureForces(m, onlyZero))
            ensure(item.second == Force{}, "nonzero load from zero pressure");
        auto id = s.conditions.last().id;
        for (bool drive : {false, true}) {
            if (drive)
                driveEnd(p);
            ensure(s.byId(id) && s.byId(id)->pressure == 2, "lost side");
            auto ready = cae::prepareInput(p, &p.part, &grid);
            ensure(ready.model.has_value() && ready.issues.empty() &&
                       ready.faces == (seed == 20 ? 25 : 80) + (drive ? 0 : (seed == 20 ? 6 : 15)),
                   "input check");
            m = *ready.model;
            ensure(m.steps.size() == 1 && m.steps.front().pressures.size() == (drive ? 1 : 2), "pressure count");
            for (auto method : {Method::NativePcg, Method::EigenCholesky}) {
                auto r = solveSteps(m, LinearStaticConstraintMethod::Reduction, linalg::MatrixStorage::Sparse, method).at(0);
                std::cout << (drive ? "D" : "C") << int(seed) << " " << r.report.summary() << std::endl;
                ensure(r.report.backend == (method == Method::NativePcg ? "Native CSR PCG" : "Eigen Cholesky") &&
                           r.report.relative < 1e-9,
                       "backend / residual");
                verifyCD(m, r, drive, seed == 10);
            }
        }
        bad = s;
        bad.conditions << cae::Condition{cae::newId(), "Conflict", bad.regions[3].id, "pressure", false, {}, 1};
        reject("BC-Drive");
    }
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
