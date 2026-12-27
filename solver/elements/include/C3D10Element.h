#pragma once

#include "SolidElement3D.h"

#include <array>

/**
 * @brief C3D10 十节点二次四面体等参单元
 */
class C3D10Element : public SolidElement3D {
public:
    /// @brief 节点按 Abaqus C3D10 的连接顺序排列
    C3D10Element(std::vector<MeshNode> nodes, std::shared_ptr<const Material3D> material);

    double volume() const { return volume_; }

    /// @brief 计算 30×30 的单元弹性刚度矩阵
    linalg::MatrixX computeElasticStiffness() const override;
    linalg::VectorX computeLumpedMass() const override;
    linalg::MatrixX computeConsistentMass() const override;
    void updateTrialState(const linalg::VectorX &elementDisplacements, double timeIncrement, ElementState &state,
                          bool strainOnly = false) const override;
    void computeTrialResponse(const ElementState &state, linalg::VectorX &internalForces, linalg::MatrixX &tangent) const override;

    /// @brief 将四个积分点的状态按重心坐标线性外推到十个节点
    static std::array<StressStrainState, 10> extrapolateToNodes(const std::array<IntegrationPointState, 4> &states,
                                                              bool strain = true, bool stress = true);
    std::vector<StressStrainState> extrapolateNodalStates(const std::vector<IntegrationPointState> &points,
                                                        bool strain = true, bool stress = true) const override;

private:
    struct IntegrationPointGeometryCache {
        linalg::Matrix<6, 30> B{};
        double integrationFactor = 0.0;
    };

    linalg::Matrix<10, 3> nodeCoordinates() const;
    static linalg::Vector<10> computeShapeFunctions(const linalg::Vector<4> &barycentric);
    static linalg::Matrix<3, 10> computeShapeGradientsReference(const linalg::Vector<4> &barycentric);
    void initializeGeometry();
    template <typename Accumulate>
    static void integrateMass(const linalg::Matrix<10, 3> &coordinates, Accumulate accumulate);
    void initializeNodalVolumes(const linalg::Matrix<10, 3> &coordinates);

    std::array<IntegrationPointGeometryCache, 4> geometryCache_{};
    std::array<double, 10> nodalVolumes_{};
    double volume_ = 0.0;
};
