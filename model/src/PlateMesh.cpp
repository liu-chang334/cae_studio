#include "PartMesh.h"
#include <algorithm>
#include <cmath>
#include <limits>
namespace cae {
namespace {
using Triangle = std::array<int, 3>;
struct Vertex {
    double x, y;
    int mask;
};
struct Plane {
    std::vector<Vertex> vertices;
    std::vector<Triangle> triangles;
    int add(double x, double y, int mask = 0) {
        vertices.push_back({x, y, mask});
        return int(vertices.size() - 1);
    }
    void triangle(int i, int j, int k) {
        auto &a = vertices[i];
        auto &b = vertices[j];
        auto &c = vertices[k];
        if (!((b.x - a.x) * (c.y - a.y) > (b.y - a.y) * (c.x - a.x)))
            throw std::domain_error("Degenerate or inverted constrained triangle");
        triangles.push_back({i, j, k});
    }
    void quad(int i, int j, int k, int l) {
        auto distance = [&](int a, int b) { return std::hypot(vertices[a].x - vertices[b].x, vertices[a].y - vertices[b].y); };
        if (distance(i, k) <= distance(j, l)) {
            triangle(i, j, k);
            triangle(i, k, l);
        } else {
            triangle(i, j, l);
            triangle(j, k, l);
        }
    }
};
int divisions(double length, double h) {
    double n = std::ceil(length / h);
    if (!(n >= 1 && n <= 20000))
        throw std::length_error("Invalid plate subdivisions, increase seed or chord tolerance");
    return int(n);
}
// Split the plane at a square around the hole. Each boundary segment belongs
// to one strip or rectangle and cannot be crossed by a triangle diagonal.
struct Plan {
    int nx0, nx1, ny0, ny1, nx, ny, n, radial;
    double half, radius;
    std::size_t elements;
};
Plan plan(const cad::Parameters &p, double seed, double chord, int nz) {
    if (p.base != cad::Base::Block || p.holes.size() != 1 || !(seed > 0 && chord > 0))
        throw std::invalid_argument("Expected a single through hole and positive seeds");
    const auto [x, y, r] = p.holes.front();
    const double gap = std::min({x, y, p.length - x, p.width - y}) - r;
    if (!(gap > 1e-6 && r > 0))
        throw std::domain_error("Invalid hole clearance");
    const double half = r + std::min(.6 * r, .6 * gap);
    const double pi = std::acos(-1.);
    // The polygon is tangent to the exact circle. Bound the radial excess at vertices.
    const double angle = std::min(std::atan(.5 * seed / r), std::acos(r / (r + std::min(chord, .25 * gap))));
    const int n = std::max({2, divisions(2 * half, seed), divisions(pi / 4, angle)});
    const double radius = r / std::cos(pi / (4 * n));
    int nx0 = divisions(x - half, seed), nx1 = divisions(p.length - x - half, seed);
    int ny0 = divisions(y - half, seed), ny1 = divisions(p.width - y - half, seed);
    int nx = nx0 + n + nx1, ny = ny0 + n + ny1, radial = divisions(half * std::sqrt(2.) - radius, seed);
    const auto quads = std::int64_t(nx) * ny - std::int64_t(n) * n + 4LL * n * radial;
    if (quads * 6 * nz > 500000 || std::int64_t(nx + 1) * (ny + 1) > 1000000)
        throw std::length_error("Plate mesh too large (limit 500000 tetrahedra)");
    return {nx0, nx1, ny0, ny1, nx, ny, n, radial, half, radius, std::size_t(quads * 6 * nz)};
}
Plane triangulate(const cad::Parameters &p, double seed, double chord, int nz) {
    const auto [x, y, r] = p.holes.front();
    const double pi = std::acos(-1.);
    const auto [nx0, nx1, ny0, ny1, nx, ny, n, radial, half, radius, elements] = plan(p, seed, chord, nz);
    auto coord = [&](int i, int a, int b, double center, double length) {
        if (i <= a)
            return (center - half) * (double(i) / a);
        if (i <= a + n)
            return center - half + 2 * half * (double(i - a) / n);
        if (i == a + n + b)
            return length;
        return center + half + (length - center - half) * (double(i - a - n) / b);
    };
    Plane plane;
    std::vector<int> index((nx + 1) * (ny + 1), -1);
    auto at = [&](int i, int j) -> int & { return index[i + (nx + 1) * j]; };
    for (int j = 0; j <= ny; ++j)
        for (int i = 0; i <= nx; ++i) {
            if (i > nx0 && i < nx0 + n && j > ny0 && j < ny0 + n)
                continue;
            at(i, j) = plane.add(coord(i, nx0, nx1, x, p.length), coord(j, ny0, ny1, y, p.width),
                                 (i == 0) + 2 * (i == nx) + 4 * (j == 0) + 8 * (j == ny));
        }
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            if (i >= nx0 && i < nx0 + n && j >= ny0 && j < ny0 + n)
                continue;
            plane.quad(at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1));
        }
    std::vector<int> outer;
    for (int i = 0; i < n; ++i)
        outer.push_back(at(nx0 + i, ny0));
    for (int i = 0; i < n; ++i)
        outer.push_back(at(nx0 + n, ny0 + i));
    for (int i = 0; i < n; ++i)
        outer.push_back(at(nx0 + n - i, ny0 + n));
    for (int i = 0; i < n; ++i)
        outer.push_back(at(nx0, ny0 + n - i));
    auto previous = outer;
    for (int layer = 1; layer <= radial; ++layer) {
        double t = double(layer) / radial;
        std::vector<int> ring;
        for (int i = 0; i < 4 * n; ++i) {
            auto v = plane.vertices[outer[i]];
            double a = pi * (-.75 + i / (2. * n));
            ring.push_back(plane.add(v.x * (1 - t) + (x + radius * std::cos(a)) * t, v.y * (1 - t) + (y + radius * std::sin(a)) * t,
                                     layer == radial ? 64 : 0));
        }
        for (int i = 0; i < 4 * n; ++i) {
            int j = (i + 1) % (4 * n);
            plane.quad(previous[i], previous[j], ring[j], ring[i]);
        }
        previous = std::move(ring);
    }
    return plane;
}

double signedVolume(const cad::Point &a, cad::Point b, cad::Point c, cad::Point d) {
    for (int i = 0; i < 3; ++i) {
        b[i] -= a[i];
        c[i] -= a[i];
        d[i] -= a[i];
    }
    return (b[0] * (c[1] * d[2] - c[2] * d[1]) + b[1] * (c[2] * d[0] - c[0] * d[2]) + b[2] * (c[0] * d[1] - c[1] * d[0])) / 6.;
}
}  // namespace
SeedPreview previewPlate(const cad::Parameters &p, double seed, double chord) {
    auto nz = divisions(p.height, seed);
    auto layout = plan(p, seed, chord, nz);
    return {layout.nx, layout.ny, nz, layout.n * 4, layout.elements};
}
PartMesh plateMesh(const cad::Solid &solid, double seed, double chord) {
    if (!(seed > 0 && chord > 0 && std::isfinite(seed) && std::isfinite(chord)))
        throw std::invalid_argument("Invalid plate seed or chord tolerance");
    const auto p = cad::plateProfile(solid);
    const int nz = divisions(p.height, seed);
    auto plane = triangulate(p, seed, chord, nz);
    const auto stride = MeshId(plane.vertices.size());
    PartMesh out;
    auto &mesh = out.mesh;
    mesh.nodes.reserve(stride * (nz + 1));
    mesh.elements.reserve(plane.triangles.size() * 3 * nz);
    std::vector<int> masks;
    auto region = [](int i) { return i == 6 ? "Hole" : sides[i]; };
    for (int layer = 0; layer <= nz; ++layer)
        for (auto &v : plane.vertices) {
            MeshId id = 1 + MeshId(mesh.nodes.size());
            mesh.nodes.push_back({id, {v.x, v.y, p.height * (double(layer) / nz)}});
            int mask = v.mask + 16 * (layer == 0) + 32 * (layer == nz);
            masks.push_back(mask);
            for (int i = 0; i < 7; ++i)
                if (mask & (1 << i))
                    mesh.nodeSets[region(i)].push_back(id);
        }
    out.minVolume = std::numeric_limits<double>::infinity();
    auto tetra = [&](MeshId a, MeshId b, MeshId c, MeshId d) {
        auto point = [&](MeshId id) -> const auto & { return mesh.nodes.at(id - 1).coordinates; };
        double volume = signedVolume(point(a), point(b), point(c), point(d));
        if (volume < 0) {
            std::swap(b, c);
            volume = -volume;
        }
        const auto id = MeshId(mesh.elements.size() + 1);
        auto &e = mesh.elements.emplace_back(MeshElement{id, {a, b, c, d}, CellTopology::TETRAHEDRON, ElementFormulation::C3D4});
        double longest = 0, shortest = std::numeric_limits<double>::infinity();
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < i; ++j) {
                auto &u = point(e.nodeIds[i]);
                auto &v = point(e.nodeIds[j]);
                double length = std::hypot(u[0] - v[0], u[1] - v[1], u[2] - v[2]);
                longest = std::max(longest, length);
                shortest = std::min(shortest, length);
            }
        if (!(std::isfinite(volume) && volume > 1e-10 * longest * longest * longest && longest < 100 * shortest))
            throw std::domain_error("Poor tetrahedron " + std::to_string(id) + ", adjust seed or chord");
        out.volume += volume;
        out.minVolume = std::min(out.minVolume, volume);
        out.maxAspect = std::max(out.maxAspect, longest / shortest);
        for (int face = 1; face <= 4; ++face) {
            int mask = 127;
            for (int local : tetFace(face))
                mask &= masks[e.nodeIds[local] - 1];
            for (int i = 0; i < 7; ++i)
                if (mask & (1 << i))
                    out.surfaces[region(i)].push_back({id, face});
        }
    };
    // Each vertical quadrilateral uses the diagonal from the smaller bottom
    // index to the larger top index, independent of the adjacent triangle.
    for (int k = 0; k < nz; ++k)
        for (auto tri : plane.triangles) {
            std::sort(tri.begin(), tri.end());
            MeshId a = 1 + k * stride + tri[0], b = 1 + k * stride + tri[1], c = 1 + k * stride + tri[2];
            tetra(a, b, c, c + stride);
            tetra(a, b, b + stride, c + stride);
            tetra(a, a + stride, b + stride, c + stride);
        }
    return out;
}
}  // namespace cae
