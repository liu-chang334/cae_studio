#include "C3D4Element.h"
#include "Material3D.h"

C3D4Element::C3D4Element(std::vector<MeshNode> nodes, std::shared_ptr<const Material3D> material)
    : SolidElement3D(std::move(nodes), std::move(material), 1) {
    if (nodeCount() != 4)
        throw std::invalid_argument("C3D4 requires exactly 4 nodes");

    // N = (1-r-s-t, r, s, t)，雅可比的各行是从第一节点出发的三条边。
    constexpr linalg::Matrix<3, 4> referenceGradients{{{-1, 1, 0, 0}, {-1, 0, 1, 0}, {-1, 0, 0, 1}}};
    linalg::Matrix<3, 3> jacobian{};
    for (std::size_t edge = 0; edge < jacobian.size(); ++edge)
        for (std::size_t axis = 0; axis < jacobian[edge].size(); ++axis)
            jacobian[edge][axis] = nodes_[edge + 1].coordinates[axis] - nodes_.front().coordinates[axis];
    volume_ = linalg::determinant_3x3(jacobian) / 6.0;
    if (!std::isfinite(volume_) || volume_ <= 0.0)
        throw std::domain_error("C3D4 requires a finite positive volume");
    strainMatrix_ = computeB(linalg::multiply(linalg::inverse_3x3(jacobian), referenceGradients));
}

linalg::MatrixX C3D4Element::computeStiffness(const linalg::Matrix<6, 6> &materialTangent) const {
    const auto stiffness = linalg::multiply(linalg::transpose(strainMatrix_), linalg::multiply(materialTangent, strainMatrix_));
    linalg::MatrixX result(dofCount(), dofCount());
    for (std::size_t row = 0; row < result.rows(); ++row)
        for (std::size_t col = 0; col < result.cols(); ++col)
            result(row, col) = volume_ * stiffness[row][col];
    return result;
}

linalg::MatrixX C3D4Element::computeElasticStiffness() const {
    return computeStiffness(material_->initialElasticMatrix());
}

linalg::MatrixX C3D4Element::computeConsistentMass() const {
    linalg::Matrix<4, 4> integrals{};
    for (std::size_t i = 0; i < 4; ++i)
        for (std::size_t j = 0; j < 4; ++j)
            integrals[i][j] = volume_ * (i == j ? 2.0 : 1.0) / 20.0;
    return consistentMass(integrals, material_->density());
}

linalg::VectorX C3D4Element::computeLumpedMass() const {
    const auto density = material_->density();
    if (!density || !std::isfinite(*density) || *density <= 0.0)
        throw std::invalid_argument("C3D4 requires finite positive density for explicit dynamics");
    return linalg::VectorX(dofCount(), *density * (volume_ / 4.0));
}

void C3D4Element::updateTrialState(const linalg::VectorX &elementDisplacements, double timeIncrement, ElementState &state,
                                  bool strainOnly) const {
    if (elementDisplacements.size() != dofCount() || state.committed.size() != 1 || state.trial.size() != 1)
        throw std::invalid_argument("C3D4 requires 12 displacement components and one material point");

    linalg::Vector<6> strain{};
    for (std::size_t row = 0; row < strain.size(); ++row)
        for (std::size_t col = 0; col < elementDisplacements.size(); ++col)
            strain[row] += strainMatrix_[row][col] * elementDisplacements[col];
    auto &trial = state.trial.front();
    if (strainOnly)
        trial.fields.strain = strain;
    else
        material_->integrate(state.committed.front(), strain, timeIncrement, trial);
}

void C3D4Element::computeTrialResponse(const ElementState &state, linalg::VectorX &force, linalg::MatrixX &tangent) const {
    if (state.trial.size() != 1)
        throw std::invalid_argument("C3D4 nonlinear response requires one material point");
    const auto &trial = state.trial.front();
    tangent = computeStiffness(trial.tangent);
    force.assign(dofCount(), 0.0);
    for (std::size_t dof = 0; dof < force.size(); ++dof) {
        for (std::size_t component = 0; component < trial.fields.stress.size(); ++component)
            force[dof] += strainMatrix_[component][dof] * trial.fields.stress[component];
        force[dof] *= volume_;
    }
}

std::vector<StressStrainState> C3D4Element::extrapolateNodalStates(const std::vector<IntegrationPointState> &points,
                                                                bool strain, bool stress) const {
    return singlePointNodalStates(points, strain, stress);
}
