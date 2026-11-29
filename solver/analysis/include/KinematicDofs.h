#pragma once

#include "MeshData.h"
#include "SparseMatrix.h"

#include <array>
#include <optional>
#include <unordered_map>

struct KinematicCoupling;

// 小变形关系 u = T q。q 包含独立平动和每个参考点的三个转动。
class KinematicDofs {
public:
    KinematicDofs(const MeshData &mesh, const std::vector<KinematicCoupling> &couplings,
                  const std::unordered_map<MeshId, std::size_t> &nodeIndices);

    std::size_t physicalSize() const { return rows_.size(); }
    std::size_t independentSize() const { return independentSize_; }
    bool isReference(std::size_t node) const { return references_.count(node) != 0; }

    void addLoad(linalg::VectorX &loads, std::size_t node, int direction, double value) const;
    void prescribe(std::vector<std::optional<double>> &values, std::size_t node, int direction, double value) const;
    linalg::VectorX expandDisplacements(const linalg::VectorX &values) const;
    linalg::VectorX expandReactions(const linalg::VectorX &values) const;
    linalg::VectorX referenceRotations(const linalg::VectorX &values, bool moments) const;

    linalg::VectorX projectForces(const linalg::VectorX &physical) const;
    linalg::MatrixX projectStiffness(const linalg::MatrixX &physical) const;
    linalg::SparseMatrixX projectStiffness(const linalg::SparseMatrixX &physical) const;

private:
    struct Term {
        std::size_t dof = 0;
        double coefficient = 0.0;
    };
    struct Reference {
        std::size_t rotationStart;
        double length;
    };

    std::vector<std::array<Term, 3>> rows_;
    std::vector<bool> dependent_;
    std::unordered_map<std::size_t, Reference> references_;
    std::size_t independentSize_ = 0;
    linalg::SparseMatrixX transform_;
};
