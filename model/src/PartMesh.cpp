#include "PartMesh.h"
#include <algorithm>
#include <cmath>
namespace cae {
SeedPreview previewBlock(const cad::Parameters &p, double seed) {
    if (p.base != cad::Base::Block || !p.holes.empty())
        throw std::invalid_argument("C3D8 requires a block without holes");
    if (!(seed > 0 && std::isfinite(seed)))
        throw std::invalid_argument("Seed size must be finite and positive");
    auto count = [seed](double length) {
        if (!(length > 0 && std::isfinite(length)))
            throw std::invalid_argument("Invalid block dimension");
        double n = std::ceil(length / seed);
        if (n > 1000000)
            throw std::length_error("Too many divisions, increase seed size");
        return std::max(1, int(n));
    };
    const int nx = count(p.length), ny = count(p.width), nz = count(p.height);
    const auto cells = std::size_t(nx) * ny * nz, nodes = std::size_t(nx + 1) * (ny + 1) * (nz + 1);
    if (cells > 500000 || nodes > 1000000)
        throw std::length_error("Block mesh exceeds 500000 elements or 1000000 nodes");
    return {nx, ny, nz, 0, cells};
}
PartMesh blockMesh(const cad::Parameters &p, double seed) {
    const auto [nx, ny, nz, holeEdges, cells] = previewBlock(p, seed);
    const auto nodes = std::size_t(nx + 1) * (ny + 1) * (nz + 1);
    PartMesh out;
    out.volume = p.length * p.width * p.height;
    out.minVolume = out.volume / cells;
    const auto edges = {p.length / nx, p.width / ny, p.height / nz};
    out.maxAspect = std::max(edges) / std::min(edges);
    if (!std::isfinite(out.volume) || out.minVolume / 8 <= 0 || !std::isfinite(out.maxAspect))
        throw std::invalid_argument("Invalid cell dimensions");
    auto &m = out.mesh;
    m.nodes.reserve(nodes);
    m.elements.reserve(cells);
    for (int k = 0; k <= nz; ++k)
        for (int j = 0; j <= ny; ++j)
            for (int i = 0; i <= nx; ++i) {
                const MeshId id = MeshId(m.nodes.size()) + 1;
                m.nodes.push_back({id, {p.length * (double(i) / nx), p.width * (double(j) / ny), p.height * (double(k) / nz)}});
                const bool on[] = {i == 0, i == nx, j == 0, j == ny, k == 0, k == nz};
                for (int s = 0; s < 6; ++s)
                    if (on[s])
                        m.nodeSets[sides[s]].push_back(id);
            }
    const MeshId row = nx + 1, layer = row * (ny + 1);
    for (int k = 0; k < nz; ++k)
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                const auto a = 1 + i + row * j + layer * k, b = a + layer;
                const MeshId id = MeshId(m.elements.size()) + 1;
                m.elements.push_back({id,
                                      {a, a + 1, a + row + 1, a + row, b, b + 1, b + row + 1, b + row},
                                      CellTopology::HEXAHEDRON,
                                      ElementFormulation::C3D8});
                const bool on[] = {i == 0, i + 1 == nx, j == 0, j + 1 == ny, k == 0, k + 1 == nz};
                constexpr int local[] = {6, 4, 3, 5, 1, 2};
                for (int s = 0; s < 6; ++s)
                    if (on[s])
                        out.surfaces[sides[s]].push_back({id, local[s]});
            }
    return out;
}
}  // namespace cae
