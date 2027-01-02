#include "C3D8Element.h"
#include "LinearElastic.h"
#include "PartMesh.h"
#include <cmath>
#include <iostream>
#include <set>
void check(bool ok) {
    if (!ok)
        throw std::runtime_error("invalid block mesh");
}
void verify(cad::Parameters p, double seed, int nodes, int cells, int faces) {
    auto grid = cae::blockMesh(p, seed);
    auto &m = grid.mesh;
    check(m.nodes.size() == nodes && m.elements.size() == cells && m.nodeSets.size() == 6 && grid.surfaces.size() == 6);
    std::map<MeshId, MeshNode> points;
    std::map<MeshId, MeshElement> elements;
    for (auto &n : m.nodes)
        check(points.emplace(n.id, n).second);
    double volume = 0;
    auto mat = std::make_shared<const LinearElasticMaterial>(IsotropicElasticData{1000, .25});
    for (auto &e : m.elements) {
        check(elements.emplace(e.id, e).second && e.nodeIds.size() == 8);
        std::vector<MeshNode> local;
        for (auto id : e.nodeIds)
            local.push_back(points.at(id));
        volume += C3D8Element(local, mat).volume();  // constructor checks each detJ
    }
    const double lengths[] = {p.length, p.width, p.height};
    std::set<std::pair<MeshId, int>> seen;
    for (int i = 0; i < 6; ++i) {
        int a = i / 2, b = (a + 1) % 3, c = (a + 2) % 3;
        const auto &ids = m.nodeSets.at(cae::sides[i]);
        std::set<MeshId> found;
        for (auto f : grid.surfaces.at(cae::sides[i])) {
            check(seen.emplace(f.elementId, f.number).second);
            std::vector<cad::Point> x;
            for (auto l : hexFace(f.number)) {
                auto id = elements.at(f.elementId).nodeIds.at(l);
                found.insert(id);
                x.push_back(points.at(id).coordinates);
                check(x.back()[a] == lengths[a] * (i % 2));
            }
            check(((x[1][b] - x[0][b]) * (x[3][c] - x[0][c]) - (x[1][c] - x[0][c]) * (x[3][b] - x[0][b])) * (i % 2 ? 1 : -1) > 0);
        }
        check(found.size() == ids.size() && found == std::set<MeshId>(ids.begin(), ids.end()));
    }
    check(seen.size() == faces && std::abs(volume - p.length * p.width * p.height) < 1e-10);
    std::cout << nodes << " nodes " << cells << " cells " << faces << " faces volume=" << volume << "\n";
}
int main() {
    cad::Parameters p;
    p.length = p.width = p.height = 1;
    verify(p, .5, 27, 8, 24);
    p.length = 2.5;
    p.width = 1.5;
    verify(p, 1, 24, 6, 22);
    auto reject = [&](double h) {
        try {
            cae::blockMesh(p, h);
        } catch (const std::exception &) {
            return;
        }
        check(false);
    };
    for (double h : {0., -1., double(NAN), double(INFINITY), 1e-30, .001})
        reject(h);
    p.holes.push_back({1, .5, .1});
    reject(1);
    p.holes.clear();
    p.height = 0;
    reject(1);
    p.height = 1;
    p.base = cad::Base::Cylinder;
    reject(1);
}
