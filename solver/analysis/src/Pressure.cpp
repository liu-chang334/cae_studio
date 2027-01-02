#include "Pressure.h"
#include <cmath>
#include <set>
#include <unordered_map>
namespace {
Force cross(const Force &a, const Force &b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
using Nodes = std::unordered_map<MeshId, Force>;
using Forces = std::map<MeshId, Force>;
void triangle(const MeshElement &e, int face, const Nodes &nodes, double p, Forces &f, std::map<MeshId, double> *weights = nullptr) {
    if (e.nodeIds.size() != 4)
        throw std::invalid_argument("Bad tetrahedron");
    const auto local = tetFace(face);
    auto a = nodes.at(e.nodeIds[local[0]]), b = nodes.at(e.nodeIds[local[1]]), c = nodes.at(e.nodeIds[local[2]]);
    for (int d = 0; d < 3; ++d) {
        b[d] -= a[d];
        c[d] -= a[d];
    }
    auto n = cross(b, c);
    if (!(std::hypot(n[0], n[1], n[2]) > 0))
        throw std::domain_error("Degenerate pressure triangle");
    if (weights)
        for (auto i : local)
            (*weights)[e.nodeIds[i]] += std::hypot(n[0], n[1], n[2]) / 6;
    for (auto i : local)
        for (int d = 0; d < 3; ++d)
            f[e.nodeIds[i]][d] -= p * n[d] / 6;
}
void quad(const MeshElement &e, int face, const Nodes &nodes, double p, Forces &f, std::map<MeshId, double> *weights = nullptr) {
    if (e.formulation != ElementFormulation::C3D8 || e.nodeIds.size() != 8)
        throw std::invalid_argument("Pressure requires C3D4 or C3D8");
    const auto local = hexFace(face);
    const double g = 1 / std::sqrt(3.);
    constexpr int r[] = {-1, 1, 1, -1}, s[] = {-1, -1, 1, 1};
    Force reference{};
    auto area = [&](double u, double v) {
        Force du{}, dv{};
        for (int i = 0; i < 4; ++i) {
            auto &x = nodes.at(e.nodeIds[local[i]]);
            for (int d = 0; d < 3; ++d) {
                du[d] += x[d] * r[i] * (1 + s[i] * v) / 4;
                dv[d] += x[d] * s[i] * (1 + r[i] * u) / 4;
            }
        }
        return cross(du, dv);
    };
    reference = area(0, 0);
    for (int i = 0; i < 4; ++i) {
        const auto a = area(r[i], s[i]);
        double dot = 0;
        for (int d = 0; d < 3; ++d)
            dot += a[d] * reference[d];
        if (!(dot > 0 && std::isfinite(dot)))
            throw std::domain_error("Degenerate or inverted pressure face");
    }
    for (double u : {-g, g})
        for (double v : {-g, g}) {
            const auto normal = area(u, v);
            for (int i = 0; i < 4; ++i) {
                const double shape = (1 + r[i] * u) * (1 + s[i] * v) / 4;
                if (weights)
                    (*weights)[e.nodeIds[local[i]]] += shape * std::hypot(normal[0], normal[1], normal[2]);
                auto &force = f[e.nodeIds[local[i]]];
                for (int d = 0; d < 3; ++d)
                    force[d] -= p * shape * normal[d];
            }
        }
}
}  // namespace
std::map<MeshId, Force> pressureForces(const FEModel &model, const AnalysisStep &step) {
    if (step.pressures.empty())
        return {};
    if (model.steps.size() != 1 || step.type() != AnalysisType::Static || step.isPerturbation() || model.matDatabase.hasPlasticity() ||
        !model.kinematicCouplings.empty())
        throw std::invalid_argument("Pressure requires one uncoupled linear static step");
    std::unordered_map<MeshId, const MeshElement *> elements;
    Nodes nodes;
    for (auto &e : model.mesh.elements)
        if (!elements.emplace(e.id, &e).second)
            throw std::invalid_argument("Duplicate pressure element ID");
    for (auto &n : model.mesh.nodes)
        if (!nodes.emplace(n.id, n.coordinates).second)
            throw std::invalid_argument("Duplicate node ID");
    Forces result;
    std::set<std::pair<MeshId, int>> seen;
    for (auto &load : step.pressures) {
        auto it = model.surfaces.find(load.surface);
        if (it == model.surfaces.end() || it->second.empty() || !std::isfinite(load.value))
            throw std::invalid_argument("Missing/empty pressure surface or invalid value: " + load.surface);
        for (auto [id, face] : it->second) {
            try {
                if (!seen.emplace(id, face).second)
                    throw std::invalid_argument("Duplicate pressure face");
                if (!elements.count(id))
                    throw std::invalid_argument("Unknown element");
                const auto &e = *elements.at(id);
                if (e.formulation == ElementFormulation::C3D4)
                    triangle(e, face, nodes, load.value, result);
                else
                    quad(e, face, nodes, load.value, result);
            } catch (const std::exception &ex) {
                throw std::invalid_argument(load.surface + " element " + std::to_string(id) + " S" + std::to_string(face) + ": " +
                                            ex.what());
            }
        }
    }
    for (auto &[id, force] : result)
        for (double v : force)
            if (!std::isfinite(v))
                throw std::domain_error("Nonfinite pressure force");
    return result;
}

std::map<MeshId, double> surfaceWeights(const MeshData &mesh, const Surface &faces) {
    Nodes nodes;
    for (auto &n : mesh.nodes)
        nodes.emplace(n.id, n.coordinates);
    std::unordered_map<MeshId, const MeshElement *> elements;
    for (auto &e : mesh.elements)
        elements.emplace(e.id, &e);
    std::set<std::pair<MeshId, int>> seen;
    Forces scratch;
    std::map<MeshId, double> weights;
    for (auto [id, number] : faces)
        if (seen.emplace(id, number).second) {
            auto &e = *elements.at(id);
            if (e.formulation == ElementFormulation::C3D4)
                triangle(e, number, nodes, 0, scratch, &weights);
            else
                quad(e, number, nodes, 0, scratch, &weights);
        }
    return weights;
}
