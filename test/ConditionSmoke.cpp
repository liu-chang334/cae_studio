#include "MultiChecks.h"
#include "Study.h"
int main() try {
    cae::Study s;
    for (int d = 0; d < 3; ++d) {
        auto role = QString(cae::sides[2 * d]);
        auto r = s.makeRegion("Set-" + role, false, {role});
        s.regions << r;
        cae::Condition c{cae::newId(), "BC-" + role, r.id, "displacement", true};
        c.u[d] = 0.;
        s.conditions << c;
    }
    auto grid = cae::blockMesh({}, 20);
    auto a = cae::constraints(s, &grid);
    ensure(a.size() == 12 + 18 + 24, "support dofs");
    for (auto &n : grid.mesh.nodes)
        for (int d = 0; d < 3; ++d)
            ensure(a.count({n.id, d + 1}) == (n.coordinates[d] == 0), "plane/edge/corner");
    auto reject = [&](cae::Study bad, std::string msg) {
        try {
            cae::staticModel(grid, bad);
        } catch (const std::exception &e) {
            std::cout << e.what() << std::endl;
            ensure(std::string(e.what()).find(msg) != std::string::npos, "diagnostic");
            return;
        }
        throw std::runtime_error("invalid constraint accepted");
    };
    auto bad = s;
    bad.conditions.removeLast();
    reject(bad, "/6");
    bad = s;
    bad.conditions[1].u[1] = .1;
    reject(bad, "Initial");
    bad = s;
    bad.conditions[1].u[0] = 0.;
    auto b = cae::constraints(bad, &grid);
    for (auto &n : grid.mesh.nodes)
        if (n.coordinates[0] == 0 && n.coordinates[1] == 0)
            ensure(b.at({n.id, 1}).sources.size() == 2, "equal provenance");
    bad.conditions[1].initial = false;
    bad.conditions[1].u[0] = .01;
    reject(bad, "U1");
    auto r = s.makeRegion("End", false, {"XMax"});
    s.regions << r;
    cae::Condition c{cae::newId(), "Drive", r.id, "displacement"};
    c.u[0] = .1;
    s.conditions << c;
    auto m = cae::staticModel(grid, s);
    auto step =
        solveSteps(m, LinearStaticConstraintMethod::Reduction, linalg::MatrixStorage::Sparse, linalg::SparseSolverMethod::NativePcg)
            .at(0);
    ensure(step.report.relative < 1e-9, "residual");
    MaxError S, E, U;
    auto &f = step.frames.at(0);
    for (auto &ips : f.material.integrationPoints)
        for (auto &p : ips)
            for (int i = 0; i < 6; ++i) {
                S.add(p.stress[i], i ? 0 : 210);
                E.add(p.strain[i], i ? 0 : .001);
            }
    for (size_t i = 0; i < m.mesh.nodes.size(); ++i)
        for (int d = 0; d < 3; ++d)
            U.add(f.nodal.displacements[3 * i + d], d ? 0 : .001 * m.mesh.nodes[i].coordinates[0]);
    U.check("U", 1e-10);
    S.check("S", 1e-6);
    E.check("E", 1e-12);
    std::cout << step.report.summary() << std::endl;
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
