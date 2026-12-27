#pragma once

#include "Matrix.h"
#include "SolidElement3D.h"

#include <array>

/**
 * @brief C3D8 和 C3D8R 八节点线性六面体
 */
class C3D8Element : public SolidElement3D {
public:
    enum class Integration { Full, Reduced };

    /**
     * @brief 构造函数
     * @param nodes 节点拓扑列表
     * @param material 材料指针
     */
    C3D8Element(std::vector<MeshNode> nodes, std::shared_ptr<const Material3D> material);
    C3D8Element(std::vector<MeshNode> nodes, std::shared_ptr<const Material3D> material, Integration integration);

    /**
     * @brief 获取单元体积
     * @return 单元体积
     */
    double volume() const { return volume_; }

    /**
     * @brief 计算单元的弹性刚度矩阵
     * @return 单元的弹性刚度矩阵, 维度为24x24
     */
    linalg::MatrixX computeElasticStiffness() const override;  // NOTE: 后续扩展成弹塑性统一接口

    /**
     * @brief 计算单元集中质量矩阵的对角项
     * @return 单元的集中质量矩阵的对角项, 维度为24
     */
    linalg::VectorX computeLumpedMass() const override;
    linalg::MatrixX computeConsistentMass() const override;

    /// @brief 更新单元的试算状态
    /// @param elementDisplacements 单元节点位移(全量), 维度为24x1
    /// @param timeIncrement 时间增量
    /// @param state 当前单元状态
    void updateTrialState(const linalg::VectorX &elementDisplacements, double timeIncrement, ElementState &state,
                          bool strainOnly = false) const override;

    void computeTrialResponse(const ElementState &state, linalg::VectorX &internalForces, linalg::MatrixX &tangent) const override;

    /**
     * @brief 用 C3D8 的三线性形函数将 2×2×2 高斯点状态外推到 8 个节点
     * @details 输入采用相同角点符号顺序的高斯点编号，输出采用单元连接顺序。
     */
    static std::array<StressStrainState, 8> extrapolateToNodes(const std::array<IntegrationPointState, 8> &states,
                                                             bool strain = true, bool stress = true);
    std::vector<StressStrainState> extrapolateNodalStates(const std::vector<IntegrationPointState> &points,
                                                        bool strain = true, bool stress = true) const override;

private:
    /**
     * @brief 积分点几何信息缓存
     * @details 包含B矩阵(Bbar)和积分体积因子(detJ x 积分权重)
     */
    struct IntegrationPointGeometryCache {
        linalg::Matrix<6, 24> Bbar{};
        double integrationFactor = 0.0;
    };

    /**
     * @brief 获取节点坐标矩阵
     * @details 返回单元的节点坐标矩阵
     */
    linalg::Matrix<8, 3> nodeCoordinates() const;

    /**
     * @brief 在自然坐标系下计算某点的形函数值
     * @param naturalCoordinates 自然坐标
     * @return 当前点处各形函数值构成的向量
     */
    static linalg::Vector<8> computeShapeFunctions(const linalg::Vector<3> &naturalCoordinates);

    /**
     * @brief 形函数对自然坐标的偏导数
     * @param naturalCoordinates 自然坐标
     * @return 当前点处形函数对自然坐标的偏导数矩阵
     * @details 静态方法, 可不实例化调用
     */
    static linalg::Matrix<3, 8> computeShapeGradientsReference(const linalg::Vector<3> &naturalCoordinates);

    /**
     * @brief 雅可比矩阵,
     * @param referenceGradients 形函数对自然坐标的导数矩阵
     * @param coordinates 节点坐标矩阵
     * @return 当前积分点处的雅可比矩阵, 第i行是三个物理坐标依次对第i个自然坐标的偏导
     * @details 静态方法, 可不实例化调用
     */
    static linalg::Matrix<3, 3> computeJacobian(const linalg::Matrix<3, 8> &referenceGradients,
                                                const linalg::Matrix<8, 3> &coordinates);

    /**
     * @brief 形函数对物理坐标的导数
     * @param referenceGradients 形函数对自然坐标的导数矩阵
     * @param jacobian 雅可比矩阵
     * @return 当前积分点处形函数对物理坐标的导数矩阵
     * @details 静态方法, 可不实例化调用
     */
    static linalg::Matrix<3, 8> computeShapeGradientsGlobal(const linalg::Matrix<3, 8> &referenceGradients,
                                                            const linalg::Matrix<3, 3> &jacobian);

    /**
     * @brief 计算应变矩阵B的体积部分
     */
    static linalg::Matrix<6, 24> computeVolumetricB(const linalg::Matrix<6, 24> &B);

    /**
     * @brief 初始化各积分点的Bbar, 积分因子和单元体积
     */
    void initializeGeometry();
    void initializeReducedGeometry(linalg::Matrix<3, 8> gradients, const linalg::Matrix<8, 3> &coordinates);
    void addHourglassStiffness(linalg::MatrixX &stiffness) const;
    bool reducedIntegration() const { return integrationPointCount() == 1; }
    const char *elementName() const { return reducedIntegration() ? "C3D8R" : "C3D8"; }

    std::vector<IntegrationPointGeometryCache> geometryCache_;
    std::array<double, 8> nodalVolumes_{};  // 用于计算对各节点集中质量的贡献
    linalg::Matrix<4, 8> hourglassShapes_{};
    double hourglassStiffness_ = 0.0;
    double volume_ = 0.0;
};
