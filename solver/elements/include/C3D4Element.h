#pragma once

#include "SolidElement3D.h"

/// @brief Abaqus 节点顺序的四节点线性常应变四面体。
class C3D4Element : public SolidElement3D {
public:
    C3D4Element(std::vector<MeshNode> nodes, std::shared_ptr<const Material3D> material);

    double volume() const { return volume_; }
    linalg::MatrixX computeElasticStiffness() const override;
    linalg::VectorX computeLumpedMass() const override;
    linalg::MatrixX computeConsistentMass() const override;
    void updateTrialState(const linalg::VectorX &elementDisplacements, double timeIncrement, ElementState &state,
                          bool strainOnly = false) const override;
    void computeTrialResponse(const ElementState &state, linalg::VectorX &force, linalg::MatrixX &tangent) const override;
    std::vector<StressStrainState> extrapolateNodalStates(const std::vector<IntegrationPointState> &points,
                                                        bool strain, bool stress) const override;

private:
    linalg::MatrixX computeStiffness(const linalg::Matrix<6, 6> &materialTangent) const;

    linalg::Matrix<6, 12> strainMatrix_{};
    double volume_ = 0.0;
};
