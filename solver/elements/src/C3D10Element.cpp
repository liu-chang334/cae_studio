#include "C3D10Element.h"
#include "Material3D.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <string>

namespace {
// 角点 1–4 后依次为边 1–2、2–3、3–1、1–4、2–4、3–4 的中点。
constexpr std::array<std::array<std::size_t, 2>, 6> edgeNodes{{{0, 1}, {1, 2}, {2, 0}, {0, 3}, {1, 3}, {2, 3}}};
constexpr linalg::Matrix<3, 4> barycentricGradients{{{-1, 1, 0, 0}, {-1, 0, 1, 0}, {-1, 0, 0, 1}}};
constexpr double gaussNear = 0.5854101966249685;
constexpr double gaussFar = (1.0 - gaussNear) / 3.0;
constexpr double gaussWeight = 1.0 / 24.0;

double checkedDeterminant(const linalg::Matrix<3, 3> &jacobian, const char *rule, std::size_t point) {
    const double detJ = linalg::determinant_3x3(jacobian);
    if (!std::isfinite(detJ) || detJ <= 0.0)
        throw std::domain_error(std::string("C3D10 ") + rule + " point " + std::to_string(point) +
                                ": detJ must be finite and positive");
    return detJ;
}
}  // namespace

C3D10Element::C3D10Element(std::vector<MeshNode> nodes, std::shared_ptr<const Material3D> material)
    : SolidElement3D(std::move(nodes), std::move(material), 4) {
    if (nodeCount() != 10)
        throw std::invalid_argument("C3D10 requires exactly 10 nodes");
    initializeGeometry();
}

linalg::Matrix<10, 3> C3D10Element::nodeCoordinates() const {
    linalg::Matrix<10, 3> coordinates{};
    for (std::size_t node = 0; node < coordinates.size(); ++node)
        for (std::size_t axis = 0; axis < coordinates[node].size(); ++axis)
            coordinates[node][axis] = nodes_[node].coordinates[axis] - nodes_.front().coordinates[axis];
    return coordinates;
}

linalg::Vector<10> C3D10Element::computeShapeFunctions(const linalg::Vector<4> &barycentric) {
    linalg::Vector<10> values{};
    for (std::size_t corner = 0; corner < barycentric.size(); ++corner)
        values[corner] = barycentric[corner] * (2.0 * barycentric[corner] - 1.0);
    for (std::size_t edge = 0; edge < edgeNodes.size(); ++edge) {
        const auto [a, b] = edgeNodes[edge];
        values[barycentric.size() + edge] = 4.0 * barycentric[a] * barycentric[b];
    }
    return values;
}

linalg::Matrix<3, 10> C3D10Element::computeShapeGradientsReference(const linalg::Vector<4> &barycentric) {
    linalg::Matrix<3, 10> gradients{};
    for (std::size_t axis = 0; axis < gradients.size(); ++axis) {
        const auto &dL = barycentricGradients[axis];
        for (std::size_t corner = 0; corner < barycentric.size(); ++corner)
            gradients[axis][corner] = (4.0 * barycentric[corner] - 1.0) * dL[corner];
        for (std::size_t edge = 0; edge < edgeNodes.size(); ++edge) {
            const auto [a, b] = edgeNodes[edge];
            gradients[axis][barycentric.size() + edge] = 4.0 * (dL[a] * barycentric[b] + barycentric[a] * dL[b]);
        }
    }
    return gradients;
}

void C3D10Element::initializeGeometry() {
    const auto coordinates = nodeCoordinates();
    for (std::size_t gp = 0; gp < geometryCache_.size(); ++gp) {
        linalg::Vector<4> barycentric{gaussFar, gaussFar, gaussFar, gaussFar};
        barycentric[gp] = gaussNear;
        const auto referenceGradients = computeShapeGradientsReference(barycentric);
        const auto jacobian = linalg::multiply(referenceGradients, coordinates);
        const double detJ = checkedDeterminant(jacobian, "Gauss", gp + 1);
        const auto globalGradients = linalg::multiply(linalg::inverse_3x3(jacobian), referenceGradients);
        geometryCache_[gp] = {computeB(globalGradients), detJ * gaussWeight};
    }
    initializeNodalVolumes(coordinates);
}

template <typename Accumulate>
void C3D10Element::integrateMass(const linalg::Matrix<10, 3> &coordinates, Accumulate accumulate) {
    std::size_t point = 0;
    const auto integrate = [&](const linalg::Vector<4> &barycentric, double weight) {
        const auto jacobian = linalg::multiply(computeShapeGradientsReference(barycentric), coordinates);
        const double factor = checkedDeterminant(jacobian, "mass integration", ++point) * weight;
        accumulate(computeShapeFunctions(barycentric), factor);
    };

    // Keast 四面体 15 点积分，一致质量和集中质量共用积分规则。
    integrate({0.25, 0.25, 0.25, 0.25}, 0.030283678097089182);
    constexpr double third = 1.0 / 3.0;
    constexpr double eleventh = 1.0 / 11.0;
    for (std::size_t i = 0; i < 4; ++i) {
        linalg::Vector<4> face{third, third, third, third};
        face[i] = 0.0;
        integrate(face, 0.006026785714285717);
        linalg::Vector<4> inner{eleventh, eleventh, eleventh, eleventh};
        inner[i] = 8.0 / 11.0;
        integrate(inner, 0.011645249086028967);
    }
    constexpr double low = 0.0665501535736643;
    constexpr double high = 0.5 - low;
    for (std::size_t i = 0; i < 4; ++i) {
        for (std::size_t j = i + 1; j < 4; ++j) {
            linalg::Vector<4> barycentric{low, low, low, low};
            barycentric[i] = barycentric[j] = high;
            integrate(barycentric, 0.010949141561386449);
        }
    }
}

linalg::MatrixX C3D10Element::computeConsistentMass() const {
    linalg::Matrix<10, 10> integrals{};
    integrateMass(nodeCoordinates(), [&](const auto &shape, double factor) {
        for (std::size_t i = 0; i < shape.size(); ++i)
            for (std::size_t j = 0; j < shape.size(); ++j)
                integrals[i][j] += shape[i] * shape[j] * factor;
    });
    return consistentMass(integrals, material_->density());
}

void C3D10Element::initializeNodalVolumes(const linalg::Matrix<10, 3> &coordinates) {
    integrateMass(coordinates, [&](const auto &shape, double factor) {
        volume_ += factor;
        for (std::size_t node = 0; node < shape.size(); ++node)
            nodalVolumes_[node] += shape[node] * shape[node] * factor;
    });
    // 按总质量缩放对角项，避免二次形函数按行求和产生负角点质量。
    const double diagonalSum = std::accumulate(nodalVolumes_.begin(), nodalVolumes_.end(), 0.0);
    if (!std::isfinite(volume_) || volume_ <= 0.0 || !std::isfinite(diagonalSum) || diagonalSum <= 0.0)
        throw std::domain_error("C3D10 requires finite positive volume and mass integral");
    for (double &nodalVolume : nodalVolumes_)
        nodalVolume *= volume_ / diagonalSum;
}

linalg::MatrixX C3D10Element::computeElasticStiffness() const {
    const auto n = dofCount();
    linalg::MatrixX ke(n, n);
    const auto &D = material_->initialElasticMatrix();
    for (const auto &point : geometryCache_) {
        const auto stiffness = linalg::multiply(linalg::transpose(point.B), linalg::multiply(D, point.B));
        for (std::size_t row = 0; row < n; ++row)
            for (std::size_t col = 0; col < n; ++col)
                ke(row, col) += stiffness[row][col] * point.integrationFactor;
    }
    return ke;
}

linalg::VectorX C3D10Element::computeLumpedMass() const {
    const auto density = material_->density();
    if (!density || !std::isfinite(*density) || *density <= 0.0)
        throw std::invalid_argument("C3D10 requires finite positive density for explicit dynamics");

    linalg::VectorX mass(dofCount());
    for (std::size_t node = 0; node < nodalVolumes_.size(); ++node) {
        const double nodalMass = *density * nodalVolumes_[node];
        for (std::size_t direction = 0; direction < 3; ++direction)
            mass[3 * node + direction] = nodalMass;
    }
    return mass;
}

void C3D10Element::updateTrialState(const linalg::VectorX &elementDisplacements, double timeIncrement, ElementState &state,
                                   bool strainOnly) const {
    if (elementDisplacements.size() != dofCount() || state.committed.size() != geometryCache_.size() ||
        state.trial.size() != geometryCache_.size())
        throw std::invalid_argument("C3D10 requires 30 displacement components and 4 material points");

    for (std::size_t gp = 0; gp < geometryCache_.size(); ++gp) {
        const auto &B = geometryCache_[gp].B;
        linalg::Vector<6> strain{};
        for (std::size_t row = 0; row < strain.size(); ++row)
            for (std::size_t col = 0; col < elementDisplacements.size(); ++col)
                strain[row] += B[row][col] * elementDisplacements[col];
        if (strainOnly)
            state.trial[gp].fields.strain = strain;
        else
            material_->integrate(state.committed[gp], strain, timeIncrement, state.trial[gp]);
    }
}

void C3D10Element::computeTrialResponse(const ElementState &state, linalg::VectorX &force, linalg::MatrixX &tangent) const {
    if (state.trial.size() != geometryCache_.size())
        throw std::invalid_argument("C3D10 nonlinear response requires 4 material points");
    const auto n = dofCount();
    force.assign(n, 0.0);
    tangent = linalg::MatrixX(n, n);
    for (std::size_t gp = 0; gp < geometryCache_.size(); ++gp) {
        const auto &geometry = geometryCache_[gp];
        const auto &point = state.trial[gp];
        const auto Bt = linalg::transpose(geometry.B);
        const auto stiffness = linalg::multiply(Bt, linalg::multiply(point.tangent, geometry.B));
        for (std::size_t row = 0; row < n; ++row) {
            for (std::size_t component = 0; component < point.fields.stress.size(); ++component)
                force[row] += Bt[row][component] * point.fields.stress[component] * geometry.integrationFactor;
            for (std::size_t col = 0; col < n; ++col)
                tangent(row, col) += stiffness[row][col] * geometry.integrationFactor;
        }
    }
}

std::array<StressStrainState, 10> C3D10Element::extrapolateToNodes(const std::array<IntegrationPointState, 4> &states,
                                                                bool strain, bool stress) {
    static const auto weights = [] {
        linalg::Matrix<10, 4> result{};
        for (std::size_t corner = 0; corner < 4; ++corner)
            result[corner][corner] = 1.0;
        for (std::size_t edge = 0; edge < edgeNodes.size(); ++edge) {
            const auto [a, b] = edgeNodes[edge];
            result[4 + edge][a] = result[4 + edge][b] = 0.5;
        }
        // 将节点的重心坐标换算为以四个积分点为顶点的四面体坐标。
        for (auto &node : result)
            for (double &coordinate : node)
                coordinate = (coordinate - gaussFar) / (gaussNear - gaussFar);
        return result;
    }();

    std::array<StressStrainState, 10> nodalStates{};
    const auto finite = [](double value) { return std::isfinite(value); };
    for (std::size_t node = 0; node < nodalStates.size(); ++node) {
        auto &state = nodalStates[node];
        for (std::size_t gp = 0; gp < states.size(); ++gp) {
            const double weight = weights[node][gp];
            for (std::size_t component = 0; component < state.strain.size(); ++component) {
                if (strain)
                    state.strain[component] += weight * states[gp].strain[component];
                if (stress)
                    state.stress[component] += weight * states[gp].stress[component];
            }
        }
        if (!std::all_of(state.strain.begin(), state.strain.end(), finite) ||
            !std::all_of(state.stress.begin(), state.stress.end(), finite))
            throw std::domain_error("C3D10 extrapolated result contains a non-finite component");
    }
    return nodalStates;
}

std::vector<StressStrainState> C3D10Element::extrapolateNodalStates(const std::vector<IntegrationPointState> &points,
                                                                 bool strain, bool stress) const {
    std::array<IntegrationPointState, 4> states{};
    if (points.size() != states.size())
        throw std::invalid_argument("C3D10 extrapolation requires 4 integration points");
    std::copy(points.begin(), points.end(), states.begin());
    const auto nodalStates = extrapolateToNodes(states, strain, stress);
    return {nodalStates.begin(), nodalStates.end()};
}
