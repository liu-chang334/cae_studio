#include "C3D8Element.h"
#include "Material3D.h"
#include "Matrix.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {
// 对应 C3D8 单元连接顺序的自然坐标。
constexpr int nodeSigns[8][3] = {{-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1}, {-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}};
const double gaussCoordinate = 1.0 / std::sqrt(3.0);
}  // namespace

C3D8Element::C3D8Element(std::vector<MeshNode> nodes, std::shared_ptr<const Material3D> material)
    : C3D8Element(std::move(nodes), std::move(material), Integration::Full) {}

C3D8Element::C3D8Element(std::vector<MeshNode> nodes, std::shared_ptr<const Material3D> material, Integration integration)
    : SolidElement3D(std::move(nodes), std::move(material), integration == Integration::Reduced ? 1 : 8),
      geometryCache_(integrationPointCount()) {
    if (nodeCount() != 8)
        throw std::invalid_argument(std::string(elementName()) + " requires exactly 8 nodes");
    initializeGeometry();
}

linalg::Matrix<8, 3> C3D8Element::nodeCoordinates() const {
    linalg::Matrix<8, 3> coordinates;
    for (int i = 0; i < 8; ++i) {
        for (int j = 0; j < 3; ++j)
            coordinates[i][j] = nodes_[i].coordinates[j];
    }
    return coordinates;
}

linalg::Vector<8> C3D8Element::computeShapeFunctions(const linalg::Vector<3> &naturalCoordinates) {
    const auto &[r, s, t] = naturalCoordinates;
    linalg::Vector<8> values{};
    for (std::size_t node = 0; node < values.size(); ++node) {
        const auto &[ri, si, ti] = nodeSigns[node];
        values[node] = 0.125 * (1.0 + ri * r) * (1.0 + si * s) * (1.0 + ti * t);
    }
    return values;
}

linalg::Matrix<3, 8> C3D8Element::computeShapeGradientsReference(const linalg::Vector<3> &naturalCoordinates) {
    const double r = naturalCoordinates[0];
    const double s = naturalCoordinates[1];
    const double t = naturalCoordinates[2];
    linalg::Matrix<3, 8> gradients{};
    for (int i = 0; i < 8; ++i) {
        const double ri = nodeSigns[i][0];
        const double si = nodeSigns[i][1];
        const double ti = nodeSigns[i][2];
        gradients[0][i] = 0.125 * ri * (1.0 + si * s) * (1.0 + ti * t);  // 对r偏导
        gradients[1][i] = 0.125 * si * (1.0 + ti * t) * (1.0 + ri * r);  // 对s偏导
        gradients[2][i] = 0.125 * ti * (1.0 + ri * r) * (1.0 + si * s);  // 对t偏导
    }
    return gradients;
}

linalg::Matrix<3, 3> C3D8Element::computeJacobian(const linalg::Matrix<3, 8> &referenceGradients,
                                                  const linalg::Matrix<8, 3> &coordinates) {
    linalg::Matrix<3, 3> jacobian = linalg::multiply(referenceGradients, coordinates);
    // [ dx/dr  dy/dr  dz/dr ]
    // [ dx/ds  dy/ds  dz/ds ]
    // [ dx/dt  dy/dt  dz/dt ]
    return jacobian;
}

linalg::Matrix<3, 8> C3D8Element::computeShapeGradientsGlobal(const linalg::Matrix<3, 8> &referenceGradients,
                                                              const linalg::Matrix<3, 3> &jacobian) {
    const auto inverseJacobian = linalg::inverse_3x3(jacobian);
    linalg::Matrix<3, 8> globalGradients = linalg::multiply(inverseJacobian, referenceGradients);
    return globalGradients;
}

linalg::Matrix<6, 24> C3D8Element::computeVolumetricB(const linalg::Matrix<6, 24> &B) {
    linalg::Matrix<6, 24> Bvol{};
    for (int col = 0; col < 24; ++col) {
        const double mean = (B[0][col] + B[1][col] + B[2][col]) / 3.0;
        Bvol[0][col] = mean;
        Bvol[1][col] = mean;
        Bvol[2][col] = mean;
    }
    return Bvol;
}

void C3D8Element::initializeGeometry() {
    auto coordinates = nodeCoordinates();
    const bool reduced = reducedIntegration();
    if (reduced) {
        const auto origin = coordinates.front();
        for (auto &node : coordinates)
            for (std::size_t axis = 0; axis < origin.size(); ++axis)
                node[axis] -= origin[axis];
    }
    linalg::Matrix<6, 24> averageBvol{};
    linalg::Matrix<3, 8> integratedGradients{};
    // 两种单元都用 2×2×2 几何积分计算体积和集中质量；C3D8R 只在一个材料点更新本构。
    for (std::size_t gp = 0; gp < std::size(nodeSigns); ++gp) {
        const auto &[r, s, t] = nodeSigns[gp];
        const linalg::Vector<3> natural{r * gaussCoordinate, s * gaussCoordinate, t * gaussCoordinate};
        const auto referenceGradients = computeShapeGradientsReference(natural);  // 对自然坐标偏导
        const auto jacobian = computeJacobian(referenceGradients, coordinates);  // 雅可比矩阵
        const double detJ = linalg::determinant_3x3(jacobian);
        if (!std::isfinite(detJ) || detJ <= 0.0)
            throw std::domain_error(std::string(elementName()) + " Gauss point " + std::to_string(gp + 1) +
                                    ": detJ must be finite and positive");
        const auto globalGradients = computeShapeGradientsGlobal(referenceGradients, jacobian);  // 对物理坐标偏导
        volume_ += detJ;
        const auto shape = computeShapeFunctions(natural);
        for (std::size_t node = 0; node < nodalVolumes_.size(); ++node)
            nodalVolumes_[node] += shape[node] * detJ;
        if (reduced) {
            for (std::size_t axis = 0; axis < integratedGradients.size(); ++axis)
                for (std::size_t node = 0; node < shape.size(); ++node)
                    integratedGradients[axis][node] += globalGradients[axis][node] * detJ;
            continue;
        }
        const auto B = computeB(globalGradients);  // 组装应变矩阵B
        const auto Bvol = computeVolumetricB(B);  // 组装体积应变矩阵
        auto &point = geometryCache_[gp];
        point.integrationFactor = detJ;
        for (int row = 0; row < 6; ++row) {
            for (int col = 0; col < 24; ++col) {
                point.Bbar[row][col] = B[row][col] - Bvol[row][col];
                averageBvol[row][col] += Bvol[row][col] * point.integrationFactor;
            }
        }
    }
    if (reduced) {
        initializeReducedGeometry(integratedGradients, coordinates);
        return;
    }
    // 03. 体积积分除以单元体积, 得到单元平均体积项
    for (auto &row : averageBvol) {
        for (double &value : row)
            value /= volume_;
    }
    // 04. 每个积分点加上单元平均体积项
    for (auto &point : geometryCache_) {
        for (int row = 0; row < 6; ++row) {
            for (int col = 0; col < 24; ++col)
                point.Bbar[row][col] += averageBvol[row][col];
        }
    }
}

void C3D8Element::initializeReducedGeometry(linalg::Matrix<3, 8> gradients, const linalg::Matrix<8, 3> &coordinates) {
    if (!std::isfinite(volume_) || volume_ <= 0.0)
        throw std::domain_error("C3D8R requires a finite positive volume");
    double gradientNormSquared = 0.0;
    for (auto &axis : gradients) {
        for (auto &value : axis) {
            value /= volume_;
            gradientNormSquared += value * value;
        }
    }
    geometryCache_.front() = {computeB(gradients), volume_};

    const auto &elastic = material_->initialElasticMatrix();
    const double shearModulus = (elastic[3][3] + elastic[4][4] + elastic[5][5]) / 3.0;
    // Abaqus/Standard 的总刚度法，默认沙漏刚度因子为 0.005G。
    hourglassStiffness_ = 0.005 * shearModulus * volume_ * gradientNormSquared;
    if (!std::isfinite(hourglassStiffness_) || hourglassStiffness_ <= 0.0)
        throw std::domain_error("C3D8R requires a finite positive hourglass stiffness");

    for (std::size_t node = 0; node < nodeCount(); ++node) {
        const auto &[r, s, t] = nodeSigns[node];
        hourglassShapes_[0][node] = s * t;
        hourglassShapes_[1][node] = r * t;
        hourglassShapes_[2][node] = r * s;
        hourglassShapes_[3][node] = r * s * t;
    }
    // Flanagan–Belytschko 修正使沙漏模态与常量和线性位移场正交。
    for (auto &shape : hourglassShapes_) {
        linalg::Vector<3> projection{};
        for (std::size_t node = 0; node < shape.size(); ++node)
            for (std::size_t axis = 0; axis < projection.size(); ++axis)
                projection[axis] += shape[node] * coordinates[node][axis];
        for (std::size_t node = 0; node < shape.size(); ++node)
            for (std::size_t axis = 0; axis < projection.size(); ++axis)
                shape[node] -= gradients[axis][node] * projection[axis];
    }
}

void C3D8Element::addHourglassStiffness(linalg::MatrixX &stiffness) const {
    for (std::size_t row = 0; row < nodeCount(); ++row) {
        for (std::size_t col = 0; col < nodeCount(); ++col) {
            double value = 0.0;
            for (const auto &shape : hourglassShapes_)
                value += shape[row] * shape[col];
            for (std::size_t axis = 0; axis < 3; ++axis)
                stiffness(3 * row + axis, 3 * col + axis) += hourglassStiffness_ * value;
        }
    }
}

linalg::MatrixX C3D8Element::computeElasticStiffness() const {
    const auto n = dofCount();  // 获取自由度数量
    linalg::MatrixX ke(n, n);  // 初始化单刚容器
    const auto D = material_->initialElasticMatrix();  // TODO: 固定获取初始弹性刚度矩阵, 未来可以扩展到弹塑性
    for (const auto &point : geometryCache_) {
        const auto &Bbar = point.Bbar;
        // (6×6) × (6×24) → 6×24
        const auto DB = linalg::multiply(D, Bbar);  // 6×24
        const auto pointStiffness = linalg::multiply(linalg::transpose(Bbar), DB);  // 24×24
        for (std::size_t row = 0; row < ke.rows(); ++row) {
            for (std::size_t col = 0; col < ke.cols(); ++col) {
                ke(row, col) += pointStiffness[row][col] * point.integrationFactor;  // 高斯积分ke
            }
        }
    }
    if (reducedIntegration())
        addHourglassStiffness(ke);
    return ke;
}

void C3D8Element::computeTrialResponse(const ElementState &state, linalg::VectorX &force, linalg::MatrixX &tangent) const {
    if (state.trial.size() != geometryCache_.size())
        throw std::invalid_argument(std::string(elementName()) + " has an incorrect material point count");
    force.assign(dofCount(), 0.0);
    tangent = linalg::MatrixX(dofCount(), dofCount());
    for (std::size_t gp = 0; gp < geometryCache_.size(); ++gp) {
        const auto &geometry = geometryCache_[gp];
        const auto &point = state.trial[gp];
        const auto Bt = linalg::transpose(geometry.Bbar);
        const auto stiffness = linalg::multiply(Bt, linalg::multiply(point.tangent, geometry.Bbar));
        for (std::size_t i = 0; i < dofCount(); ++i) {
            for (std::size_t c = 0; c < 6; ++c)
                force[i] += Bt[i][c] * point.fields.stress[c] * geometry.integrationFactor;
            for (std::size_t j = 0; j < dofCount(); ++j)
                tangent(i, j) += stiffness[i][j] * geometry.integrationFactor;
        }
    }
    if (reducedIntegration()) {
        addHourglassStiffness(tangent);
        const auto &amplitudes = state.trialHourglassAmplitudes;
        if (!amplitudes.empty() && amplitudes.size() != hourglassShapes_.size())
            throw std::invalid_argument("C3D8R has an incorrect hourglass mode count");
        for (std::size_t mode = 0; mode < amplitudes.size(); ++mode)
            for (std::size_t node = 0; node < nodeCount(); ++node)
                for (std::size_t axis = 0; axis < 3; ++axis)
                    force[3 * node + axis] += hourglassStiffness_ * hourglassShapes_[mode][node] * amplitudes[mode][axis];
    }
}

linalg::MatrixX C3D8Element::computeConsistentMass() const {
    const auto coordinates = nodeCoordinates();
    linalg::Matrix<8, 8> integrals{};
    // C3D8R 的质量也采用完整的 2×2×2 积分，避免单点积分导致秩亏。
    for (const auto &[r, s, t] : nodeSigns) {
        const linalg::Vector<3> natural{r * gaussCoordinate, s * gaussCoordinate, t * gaussCoordinate};
        const auto shape = computeShapeFunctions(natural);
        const double detJ = linalg::determinant_3x3(computeJacobian(computeShapeGradientsReference(natural), coordinates));
        for (std::size_t i = 0; i < shape.size(); ++i)
            for (std::size_t j = 0; j < shape.size(); ++j)
                integrals[i][j] += shape[i] * shape[j] * detJ;
    }
    return consistentMass(integrals, material_->density());
}

linalg::VectorX C3D8Element::computeLumpedMass() const {
    const auto density = material_->density();
    if (!density || !std::isfinite(*density) || *density <= 0.0)
        throw std::invalid_argument(std::string(elementName()) + " requires finite positive density for explicit dynamics");

    linalg::VectorX mass(dofCount());
    for (std::size_t node = 0; node < nodalVolumes_.size(); ++node) {
        const double nodalMass = *density * nodalVolumes_[node];
        for (std::size_t direction = 0; direction < 3; ++direction)
            mass[3 * node + direction] = nodalMass;
    }
    return mass;
}

void C3D8Element::updateTrialState(const linalg::VectorX &elementDisplacements, double timeIncrement, ElementState &state,
                                  bool strainOnly) const {
    if (elementDisplacements.size() != dofCount() || state.committed.size() != geometryCache_.size() ||
        state.trial.size() != geometryCache_.size())
        throw std::invalid_argument(std::string(elementName()) + " has an incorrect displacement or material point count");

    for (std::size_t gp = 0; gp < geometryCache_.size(); ++gp) {
        const auto &Bbar = geometryCache_[gp].Bbar;
        linalg::Vector<6> strain{};  // 单积分点应变状态容器
        for (std::size_t row = 0; row < strain.size(); ++row) {
            for (std::size_t col = 0; col < elementDisplacements.size(); ++col)
                strain[row] += Bbar[row][col] * elementDisplacements[col];  // strain=B*displacement(全量)
        }
        if (strainOnly)
            state.trial[gp].fields.strain = strain;
        else
            material_->integrate(state.committed[gp], strain, timeIncrement, state.trial[gp]);
    }
    if (reducedIntegration()) {
        auto &amplitudes = state.trialHourglassAmplitudes;
        amplitudes.assign(hourglassShapes_.size(), linalg::Vector<3>{});
        for (std::size_t mode = 0; mode < amplitudes.size(); ++mode)
            for (std::size_t node = 0; node < nodeCount(); ++node)
                for (std::size_t axis = 0; axis < 3; ++axis)
                    amplitudes[mode][axis] += hourglassShapes_[mode][node] * elementDisplacements[3 * node + axis];
    }
}

std::array<StressStrainState, 8> C3D8Element::extrapolateToNodes(const std::array<IntegrationPointState, 8> &states,
                                                              bool strain, bool stress) {
    // 在高斯点构成的参考立方体内，各高斯点坐标缩放为 ±1，原单元节点坐标缩放为 ±sqrt(3)。
    static const auto weights = [] {
        linalg::Matrix<8, 8> result{};
        for (std::size_t node = 0; node < result.size(); ++node) {
            const auto &[r, s, t] = nodeSigns[node];
            result[node] = computeShapeFunctions({r / gaussCoordinate, s / gaussCoordinate, t / gaussCoordinate});
        }
        return result;
    }();

    std::array<StressStrainState, 8> nodalStates{};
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
        const auto finite = [](double value) { return std::isfinite(value); };
        if (!std::all_of(state.strain.begin(), state.strain.end(), finite) ||
            !std::all_of(state.stress.begin(), state.stress.end(), finite))
            throw std::domain_error("C3D8 extrapolated result contains a non-finite component");
    }
    return nodalStates;
}

std::vector<StressStrainState> C3D8Element::extrapolateNodalStates(const std::vector<IntegrationPointState> &points,
                                                                bool strain, bool stress) const {
    if (reducedIntegration())
        return singlePointNodalStates(points, strain, stress);
    std::array<IntegrationPointState, 8> states{};
    if (points.size() != states.size())
        throw std::invalid_argument("C3D8 extrapolation requires 8 integration points");
    std::copy(points.begin(), points.end(), states.begin());
    const auto nodalStates = extrapolateToNodes(states, strain, stress);
    return {nodalStates.begin(), nodalStates.end()};
}
