#include "AbaqusInpReader.h"
#include "PressureChecks.h"
#include <algorithm>
int main(int argc, char **argv) {
    try {
        cad::Parameters cube;
        cube.length = cube.width = cube.height = 1;
        auto grid = cae::blockMesh(cube, 1);
        cae::Study s;
        s.pressure = true;
        s.fixed = "XMin";
        s.driven = "YMax";
        s.magnitude = 100;
        auto m = cae::staticModel(grid, s);
        auto f = checkForces(m, {0, -100, 0}, {50, 0, -50});
        near(f.size(), 4);
        for (auto id : m.mesh.nodeSets.at("YMax"))
            near(f.at(id)[1], -25);
        for (int i = 0; i < 6; ++i)
            for (double p : {100., -100.}) {
                auto test = m;
                test.surfaces["YMax"] = grid.surfaces.at(cae::sides[i]);
                test.steps[0].pressures.front().value = p;
                auto v = pressureForces(test, test.steps.front());
                for (auto id : m.mesh.nodeSets.at(cae::sides[i]))
                    for (int d = 0; d < 3; ++d)
                        near(v.at(id)[d], d == i / 2 ? (i % 2 ? -p : p) / 4 : 0);
            }
        auto renumbered = m;
        auto &element = renumbered.mesh.elements.front();
        element.id = 733;
        renumbered.surfaces["YMax"].front().elementId = element.id;
        for (auto &node : renumbered.mesh.nodes)
            node.id = node.id * 5 + 71;
        for (auto &id : element.nodeIds)
            id = id * 5 + 71;
        std::reverse(renumbered.mesh.nodes.begin(), renumbered.mesh.nodes.end());
        auto mapped = checkForces(renumbered, {0, -100, 0}, {50, 0, -50});
        for (auto &[id, force] : f)
            near(mapped.at(id * 5 + 71)[1], force[1]);
        auto skew = m;
        for (auto &n : skew.mesh.nodes)
            n.coordinates[1] += n.coordinates[0];
        checkForces(skew, {100, -100, 0}, {50, 50, -200});
        auto trap = m;
        for (auto &n : trap.mesh.nodes)
            n.coordinates[0] *= 1 + n.coordinates[2];
        checkForces(trap, {0, -150, 0}, {250. / 3, 0, -350. / 3});
        auto fail = [&](FEModel bad) {
            try {
                pressureForces(bad, bad.steps.at(0));
            } catch (const std::exception &e) {
                std::cout << e.what() << std::endl;
                return;
            }
            throw std::runtime_error("invalid pressure accepted");
        };
        auto bad = m;
        bad.surfaces["YMax"].clear();
        fail(bad);
        bad = m;
        bad.surfaces["YMax"][0].number = 7;
        fail(bad);
        bad = m;
        bad.steps.push_back(m.steps.front());
        fail(bad);
        bad = m;
        for (auto &n : bad.mesh.nodes)
            n.coordinates[2] = 0;
        fail(bad);
        s.driven = "XMax";
        s.magnitude = 1;
        for (double h : {20., 10.}) {
            auto a = cae::staticModel(cae::blockMesh({}, h), s);
            checkForces(a, {-1500, 0, 0}, {0, -22500, 37500});
            solvePressure(a, 0, 1500);
        }
        auto job = AbaqusInpReader{}.read(argv[1]).model;
        auto &step = job.steps.at(0);
        step.loads.clear();
        step.pressures.push_back({"Top", 15600});
        std::map<MeshId, cad::Point> xyz;
        for (auto &n : job.mesh.nodes)
            xyz[n.id] = n.coordinates;
        for (auto &e : job.mesh.elements)
            for (int i = 1; i <= 6; ++i) {
                bool on = true;
                for (int j : hexFace(i))
                    if (xyz.at(e.nodeIds.at(j))[1] != .5)
                        on = false;
                if (on)
                    job.surfaces["Top"].push_back({e.id, i});
            }
        near(job.surfaces.at("Top").size(), 125);
        auto loads = checkForces(job, {0, -78000, 0}, {39000, 0, -195000});
        double fixed = 0;
        int counts[3] = {};
        for (auto &[id, v] : loads) {
            auto x = xyz.at(id);
            int b = (x[0] == 0 || x[0] == 5) + (x[2] == 0 || x[2] == 1);
            ++counts[b];
            near(v[1], -624. / (1 << b), .002);
            if (x[0] == 0)
                fixed += v[1];
        }
        near(counts[2], 4);
        near(counts[1], 56);
        near(counts[0], 96);
        near(fixed, -1560, .002);
        std::cout << "fixed load=" << fixed << " nodes=" << counts[2] << "," << counts[1] << "," << counts[0] << std::endl;
        auto ref = solvePressure(job, 1, 78000, linalg::SparseSolverMethod::EigenCholesky);
        auto actual = solvePressure(job, 1, 78000);
        near(actual.frames[0].nodal.displacements[2806], ref.frames[0].nodal.displacements[2806], 1e-10);
    } catch (const std::exception &e) {
        std::cerr << e.what() << std::endl;
        return 1;
    }
}
