#include "AbaqusInpReader.h"
#include "PlateFixture.h"
#include "PressureChecks.h"
#include "ReferenceDeck.h"
#include "StudyFixture.h"
#include <algorithm>
int main(int argc, char **argv) {
    try {
        auto solid = plate(argv[1]);
        int index = 0;
        for (auto [seed, chord] : sizes) {
            auto s = fixtureStudy(true);
            s.elastic.poissonRatio = .3;
            auto m = cae::staticModel(cae::plateMesh(solid, seed, chord), s);
            auto single = m;
            single.surfaces.at("XMax").resize(1);
            auto nodal = pressureForces(single, single.steps[0]);
            near(nodal.size(), 3);
            const auto &tri = single.surfaces.at("XMax").front();
            std::vector<cad::Point> corners;
            for (auto i : tetFace(tri.number))
                corners.push_back(m.mesh.nodes.at(m.mesh.elements.at(tri.elementId - 1).nodeIds.at(i) - 1).coordinates);
            const auto &a = corners[0], &bNode = corners[1], &c = corners[2];
            const double area = .5 * std::abs((bNode[1] - a[1]) * (c[2] - a[2]) - (bNode[2] - a[2]) * (c[1] - a[1]));
            near(nodal.begin()->second[0], -area / 3);
            for (auto &[id, v] : nodal) {
                near(v[0], nodal.begin()->second[0]);
                near(v[1], 0);
                near(v[2], 0);
            }
            auto f = checkForces(m, {-1500, 0, 0}, {0, -22500, 37500});
            auto step = solvePressure(m, 0, 1500);
            auto &frame = step.frames.at(0);
            double mean = 0;
            // At unit pressure on the flat end -Fx is the consistent nodal area.
            for (std::size_t i = 0; i < m.mesh.nodes.size(); ++i)
                mean -= frame.nodal.displacements.at(3 * i) * f[m.mesh.nodes[i].id][0] / 1500;
            std::cout << std::setprecision(17) << "h=" << seed << " mean U1=" << mean << " mm" << std::endl;
            if (seed == 8 && chord == .2)
                near(mean, -0.000561245355, 1e-12);
            if (seed == 8 && chord == .2)
                near(mean, -0.00056124535544223, 1e-12);
            if (!std::isfinite(mean) || !(mean < 0))
                throw std::runtime_error("U1 sign");
            std::string name = "plateB" + std::to_string(++index);
            fs::path dir = name;
            fs::create_directories(dir);
            writeDeck(dir / (name + ".inp"), m);
            exportFields(dir / "native.csv", m, frame);
            auto input = AbaqusInpReader{}.read(dir / (name + ".inp"));
            if (!input.success())
                throw std::runtime_error(input.error);
            if (pressureForces(input.model, input.model.steps[0]) != pressureForces(m, m.steps[0]))
                throw std::runtime_error("pressure input mismatch");
            if (index == 1) {
                std::ifstream src(dir / (name + ".inp"));
                std::string deck((std::istreambuf_iterator<char>(src)), {});
                auto reject = [&](std::string from, std::string to) {
                    auto copy = deck;
                    copy.replace(copy.find(from), from.size(), to);
                    auto path = fs::path("invalid-pressure.inp");
                    std::ofstream(path) << copy;
                    auto bad = AbaqusInpReader{}.read(path);
                    if (bad.success() || bad.error.empty())
                        throw std::runtime_error("bad DSLOAD accepted");
                    std::cout << bad.error << std::endl;
                };
                reject("ENDLOAD, P, 1.", "MISSING, P, 1.");
                reject("ENDLOAD, P, 1.", "ENDLOAD, P, 1.\nENDLOAD, P, 1.");
                reject(", S3", ", S5");
                reject("ENDLOAD, P, 1.", "");
                reject("ENDLOAD, P, 1.", "ENDLOAD, TRVEC, 1.");
            }
            auto direct = solvePressure(input.model, 0, 1500, linalg::SparseSolverMethod::EigenCholesky);
            auto &b = direct.frames[0];
            for (std::size_t i = 0; i < frame.nodal.displacements.size(); ++i) {
                near(frame.nodal.displacements[i], b.nodal.displacements.at(i), 1e-10);
                near(frame.nodal.reactions[i], b.nodal.reactions.at(i), 1e-6);
            }
            for (std::size_t i = 0; i < m.mesh.elements.size(); ++i)
                for (int d = 0; d < 6; ++d)
                    near(frame.material.integrationPoints[i][0].stress[d], b.material.integrationPoints.at(i).at(0).stress[d], 1e-7);
        }
    } catch (const std::exception &e) {
        std::cerr << e.what() << std::endl;
        return 1;
    }
}
