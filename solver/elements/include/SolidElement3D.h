#pragma once

#include "ElementState.h"
#include "Matrix.h"
#include "MeshData.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

class Material3D;

/**
 * @brief 实体单元基类
 */
class SolidElement3D {
public:
    virtual ~SolidElement3D() = default;

    /**
     * @brief 获取单元拓扑节点
     * @return 单元拓扑节点
     */
    const std::vector<MeshNode> &nodes() const { return nodes_; }

    /**
     * @brief 获取单元拓扑节点数量
     * @return 单元拓扑节点数量
     */
    std::size_t nodeCount() const { return nodes_.size(); }

    /**
     * @brief 获取单元自由度数量
     * @return 单元自由度数量
     */
    std::size_t dofCount() const { return 3 * nodes_.size(); }

    /**
     * @brief 获取积分点数量
     * @return 积分点数量
     */
    std::size_t integrationPointCount() const { return integrationPointCount_; }

    /**
     * @brief 创建单元状态
     * @return 单元状态
     */
    ElementState createState() const { return ElementState(integrationPointCount_); }

    virtual linalg::MatrixX computeElasticStiffness() const = 0;
    virtual linalg::MatrixX computeConsistentMass() const { throw std::invalid_argument("Element does not support consistent mass"); }
    virtual void computeTrialResponse(const ElementState &, linalg::VectorX &, linalg::MatrixX &) const {
        throw std::invalid_argument("Element does not support nonlinear response");
    }
    virtual void updateTrialState(const linalg::VectorX &elementDisplacements, double timeIncrement, ElementState &state,
                                  bool strainOnly = false) const = 0;
    virtual std::vector<StressStrainState> extrapolateNodalStates(const std::vector<IntegrationPointState> &points,
                                                                bool strain, bool stress) const = 0;
    virtual linalg::VectorX computeLumpedMass() const { throw std::invalid_argument("Element does not support lumped mass"); }

protected:
    // 三个平动方向具有相同的标量质量矩阵，方向之间无交叉项。
    template <std::size_t N>
    static linalg::MatrixX consistentMass(const linalg::Matrix<N, N> &integrals, std::optional<double> density) {
        if (!density || !std::isfinite(*density) || *density <= 0.0)
            throw std::invalid_argument("模态分析需要有限正密度 *DENSITY");
        linalg::MatrixX mass(3 * N, 3 * N);
        for (std::size_t i = 0; i < N; ++i)
            for (std::size_t j = 0; j < N; ++j)
                for (std::size_t axis = 0; axis < 3; ++axis)
                    mass(3 * i + axis, 3 * j + axis) = *density * integrals[i][j];
        return mass;
    }

    /**
     * @brief 由派生类调用, 初始化公共数据
     * @param nodes 按单元连接顺序排列的节点
     * @param material 单元材料
     * @param integrationPointCount 积分点数量
     */
    SolidElement3D(std::vector<MeshNode> nodes, std::shared_ptr<const Material3D> material, std::size_t integrationPointCount)
        : nodes_(std::move(nodes)), material_(std::move(material)), integrationPointCount_(integrationPointCount) {
        if (!material_)
            throw std::invalid_argument("Solid element requires a material");
    }

    /// @brief 按 11、22、33、12、13、23 顺序组装应变矩阵，剪切分量使用工程剪应变
    template <std::size_t NodeCount>
    static linalg::Matrix<6, 3 * NodeCount> computeB(const linalg::Matrix<3, NodeCount> &globalGradients) {
        linalg::Matrix<6, 3 * NodeCount> B{};
        for (std::size_t node = 0; node < NodeCount; ++node) {
            const auto col = 3 * node;
            const double dNdx = globalGradients[0][node];
            const double dNdy = globalGradients[1][node];
            const double dNdz = globalGradients[2][node];
            B[0][col] = dNdx;
            B[1][col + 1] = dNdy;
            B[2][col + 2] = dNdz;
            B[3][col] = dNdy;
            B[3][col + 1] = dNdx;
            B[4][col] = dNdz;
            B[4][col + 2] = dNdx;
            B[5][col + 1] = dNdz;
            B[5][col + 2] = dNdy;
        }
        return B;
    }

    std::vector<StressStrainState> singlePointNodalStates(const std::vector<IntegrationPointState> &points,
                                                       bool strain, bool stress) const {
        if (points.size() != 1)
            throw std::invalid_argument("Constant-strain extrapolation requires one integration point");
        StressStrainState value;
        if (strain)
            value.strain = points.front().strain;
        if (stress)
            value.stress = points.front().stress;
        const auto finite = [](double component) { return std::isfinite(component); };
        if (!std::all_of(value.strain.begin(), value.strain.end(), finite) ||
            !std::all_of(value.stress.begin(), value.stress.end(), finite))
            throw std::domain_error("Extrapolated result contains a non-finite component");
        return std::vector<StressStrainState>(nodeCount(), value);
    }

    std::vector<MeshNode> nodes_;
    std::shared_ptr<const Material3D> material_;
    std::size_t integrationPointCount_;
};
