#include "C3D4Element.h"
#include "LinearElastic.h"
#include "PlateFixture.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <set>
void check(bool ok, const char *msg) {
    if (!ok)
        throw std::runtime_error(msg);
}
int main(int argc, char **argv) {
    try {
        auto solid = plate(argv[1]);
        std::cout << std::setprecision(12) << "OCCT=" << solid.volume << std::endl;
        check(std::abs(solid.volume - 140575.222) < .001, "OCCT volume");
        for (auto [h, chord] : sizes) {
            auto grid = cae::plateMesh(solid, h, chord);
            auto &m = grid.mesh;
            using Face = std::array<MeshId, 3>;
            std::map<Face, int> counts;
            std::set<Face> boundary;
            auto material = std::make_shared<const LinearElasticMaterial>(IsotropicElasticData{210000, .3});
            double volume = 0;
            auto node = [&](MeshId id) { return m.nodes.at(id - 1); };
            for (auto &e : m.elements) {
                std::vector<MeshNode> local;
                for (auto i : e.nodeIds)
                    local.push_back(node(i));
                volume += C3D4Element(local, material).volume();
                for (int skip = 0; skip < 4; ++skip) {
                    Face f{};
                    int k = 0;
                    for (int i = 0; i < 4; ++i)
                        if (i != skip)
                            f[k++] = e.nodeIds[i];
                    std::sort(f.begin(), f.end());
                    ++counts[f];
                }
                // Distance to every projected edge, plus a projected point-in-triangle test.
                for (auto i : e.nodeIds)
                    for (auto j : e.nodeIds)
                        if (i < j) {
                            auto [x, y, z] = node(i).coordinates;
                            auto [u, v, w] = node(j).coordinates;
                            u -= x;
                            v -= y;
                            x -= 50;
                            y -= 25;
                            double l = u * u + v * v;
                            double t = l > 0 ? std::clamp(-(x * u + y * v) / l, 0., 1.) : 0;
                            check(std::hypot(x + t * u, y + t * v) >= 10 - 1e-9, "hole intrusion");
                        }
                for (int skip = 0; skip < 4; ++skip) {
                    int sign = 0;
                    for (int j = 1; j <= 3; ++j) {
                        auto a = local[(skip + j) % 4].coordinates, b = local[(skip + j % 3 + 1) % 4].coordinates;
                        double det = (a[0] - 50) * (b[1] - 25) - (a[1] - 25) * (b[0] - 50);
                        sign += (det > 1e-9) - (det < -1e-9);
                    }
                    check(std::abs(sign) != 3, "hole center covered");
                }
            }
            std::map<MeshId, int> ring;
            check(grid.surfaces.size() == 7, "regions");
            for (auto &[name, faces] : grid.surfaces) {
                auto &ids = m.nodeSets.at(name);
                std::set<MeshId> marked(ids.begin(), ids.end()), found;
                for (auto ref : faces) {
                    auto &e = m.elements.at(ref.elementId - 1);
                    Face f;
                    int k = 0;
                    for (auto i : tetFace(ref.number)) {
                        auto id = e.nodeIds[i];
                        found.insert(id);
                        f[k++] = id;
                    }
                    std::sort(f.begin(), f.end());
                    check(boundary.insert(f).second && counts.at(f) == 1, "boundary mismatch");
                    if (name == "Hole") {
                        std::vector<MeshId> bottom;
                        for (auto id : f) {
                            auto [x, y, z] = node(id).coordinates;
                            check(std::hypot(x - 50, y - 25) <= 10 + chord + 1e-9, "chord");
                            if (z == 0)
                                bottom.push_back(id);
                        }
                        if (bottom.size() == 2)
                            for (auto id : bottom)
                                ++ring[id];
                    }
                }
                check(found == marked, "region nodes");
            }
            int inner = 0;
            for (auto &[f, n] : counts)
                if (!boundary.count(f)) {
                    check(n == 2, "nonconforming face");
                    ++inner;
                }
            for (auto [id, n] : ring)
                check(n == 2, "hole edge missing");
            check(ring.size() * 2 * int(std::ceil(30 / h)) == grid.surfaces.at("Hole").size(), "incomplete ring");
            double error = std::abs(volume / solid.volume - 1);
            check(std::abs(grid.volume - volume) < 1e-5 && grid.minVolume > 0 && error < .01, "volume check");
            std::cout << "h=" << h << " chord=" << chord << " nodes=" << m.nodes.size() << " tet=" << m.elements.size()
                      << " ring=" << ring.size() << " external=" << boundary.size() << " internal=" << inner << " V=" << volume
                      << " rel=" << error << " min=" << grid.minVolume << " edgeRatio=" << grid.maxAspect << std::endl;
        }
        for (int i = 0; i < 4; ++i) {
            try {
                cae::plateMesh(i == 0 ? cad::build({}) : solid, i == 1 ? 1e-8 : 5, i == 2 ? 0 : i == 3 ? 1e-15 : .1);
            } catch (const std::exception &e) {
                std::cout << e.what() << std::endl;
                continue;
            }
            return 1;
        }
    } catch (const std::exception &e) {
        std::cerr << e.what() << std::endl;
        return 1;
    }
}
