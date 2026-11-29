#include "KinematicDofs.h"
#include "FEModel.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

KinematicDofs::KinematicDofs(const MeshData &mesh, const std::vector<KinematicCoupling> &couplings,
                             const std::unordered_map<MeshId, std::size_t> &nodeIndices)
    : rows_(3 * mesh.nodes.size()), dependent_(mesh.nodes.size(), false) {
    if (physicalSize() > static_cast<std::size_t>(std::numeric_limits<linalg::SparseMatrixX::StorageIndex>::max()) / 3)
        throw std::length_error("Too many DOFs for kinematic coupling");
    for (const auto &coupling : couplings) {
        const auto reference = nodeIndices.at(coupling.referenceNode);
        if (!references_.emplace(reference, Reference{0, 0.0}).second)
            throw std::invalid_argument("Duplicate kinematic coupling reference: " + coupling.name);
        for (const auto id : coupling.surfaceNodes) {
            const auto node = nodeIndices.at(id);
            if (dependent_[node])
                throw std::invalid_argument("Overlapping kinematic coupling surfaces: " + coupling.name);
            dependent_[node] = true;
        }
    }
    for (const auto &entry : references_)
        if (dependent_[entry.first])
            throw std::invalid_argument("A kinematic reference node cannot also belong to a coupled surface");
    for (std::size_t node = 0; node < dependent_.size(); ++node)
        if (!dependent_[node])
            for (std::size_t axis = 0; axis < 3; ++axis)
                rows_[3 * node + axis][0] = {independentSize_++, 1.0};

    for (const auto &coupling : couplings) {
        const auto node = nodeIndices.at(coupling.referenceNode);
        auto &reference = references_.at(node);
        reference.rotationStart = independentSize_;
        independentSize_ += 3;
        const auto &origin = mesh.nodes[node].coordinates;
        const auto offset = [&](MeshId id) {
            const auto &point = mesh.nodes[nodeIndices.at(id)].coordinates;
            return std::array{point[0] - origin[0], point[1] - origin[1], point[2] - origin[2]};
        };
        for (const auto id : coupling.surfaceNodes) {
            const auto [x, y, z] = offset(id);
            reference.length = std::max(reference.length, std::hypot(x, y, z));
        }
        if (!std::isfinite(reference.length) || reference.length <= 0.0)
            throw std::invalid_argument("Kinematic coupling requires a nonzero finite lever arm: " + coupling.name);
        // 用 L * theta 作为求解变量，避免长度单位导致平动和转动刚度量级差异过大。
        for (const auto id : coupling.surfaceNodes) {
            const auto slave = nodeIndices.at(id);
            const auto [x, y, z] = offset(id);
            const auto rx = reference.rotationStart;
            const double scale = 1.0 / reference.length;
            rows_[3 * slave] = {rows_[3 * node][0], Term{rx + 1, z * scale}, Term{rx + 2, -y * scale}};
            rows_[3 * slave + 1] = {rows_[3 * node + 1][0], Term{rx, -z * scale}, Term{rx + 2, x * scale}};
            rows_[3 * slave + 2] = {rows_[3 * node + 2][0], Term{rx, y * scale}, Term{rx + 1, -x * scale}};
        }
    }

    std::vector<Eigen::Triplet<double>> entries;
    entries.reserve(physicalSize());
    for (std::size_t row = 0; row < physicalSize(); ++row)
        for (const auto &term : rows_[row])
            if (term.coefficient != 0.0)
                entries.emplace_back(static_cast<int>(row), static_cast<int>(term.dof), term.coefficient);
    transform_.resize(physicalSize(), independentSize_);
    transform_.setFromTriplets(entries.begin(), entries.end());
}

void KinematicDofs::addLoad(linalg::VectorX &loads, std::size_t node, int direction, double value) const {
    if (direction <= 3) {
        for (const auto &term : rows_[3 * node + direction - 1])
            loads[term.dof] += term.coefficient * value;
        return;
    }
    const auto &reference = references_.at(node);
    loads[reference.rotationStart + direction - 4] += value / reference.length;
}

void KinematicDofs::prescribe(std::vector<std::optional<double>> &values, std::size_t node, int direction, double value) const {
    std::size_t dof;
    if (direction <= 3) {
        if (dependent_[node])
            throw std::invalid_argument("Cannot prescribe displacement on a kinematically coupled surface node");
        dof = rows_[3 * node + direction - 1][0].dof;
    } else {
        const auto &reference = references_.at(node);
        dof = reference.rotationStart + direction - 4;
        value *= reference.length;
    }
    if (!std::isfinite(value) || (values[dof] && *values[dof] != value))
        throw std::invalid_argument("Conflicting or non-finite prescribed value on a coupled model");
    values[dof] = value;
}

linalg::VectorX KinematicDofs::expandDisplacements(const linalg::VectorX &values) const {
    return linalg::multiply(transform_, values);
}

linalg::VectorX KinematicDofs::expandReactions(const linalg::VectorX &values) const {
    linalg::VectorX result(physicalSize(), 0.0);
    for (std::size_t node = 0; node < dependent_.size(); ++node)
        if (!dependent_[node])
            for (std::size_t axis = 0; axis < 3; ++axis)
                result[3 * node + axis] = values[rows_[3 * node + axis][0].dof];
    return result;
}

linalg::VectorX KinematicDofs::referenceRotations(const linalg::VectorX &values, bool moments) const {
    linalg::VectorX result(physicalSize(), 0.0);
    for (const auto &[node, reference] : references_) {
        const double scale = moments ? reference.length : 1.0 / reference.length;
        for (std::size_t axis = 0; axis < 3; ++axis)
            result[3 * node + axis] = values[reference.rotationStart + axis] * scale;
    }
    return result;
}

linalg::VectorX KinematicDofs::projectForces(const linalg::VectorX &physical) const {
    linalg::VectorX forces(independentSize_, 0.0);
    for (std::size_t row = 0; row < rows_.size(); ++row)
        for (const auto &term : rows_[row])
            forces[term.dof] += term.coefficient * physical[row];
    return forces;
}

linalg::MatrixX KinematicDofs::projectStiffness(const linalg::MatrixX &physical) const {
    linalg::MatrixX reduced(independentSize_, independentSize_);
    for (std::size_t i = 0; i < rows_.size(); ++i)
        for (std::size_t j = 0; j < rows_.size(); ++j) {
            const double stiffness = physical(i, j);
            if (stiffness == 0.0)
                continue;
            for (const auto &row : rows_[i])
                for (const auto &col : rows_[j])
                    if (row.coefficient != 0.0 && col.coefficient != 0.0)
                        reduced(row.dof, col.dof) += row.coefficient * stiffness * col.coefficient;
        }
    return reduced;
}

linalg::SparseMatrixX KinematicDofs::projectStiffness(const linalg::SparseMatrixX &physical) const {
    const linalg::SparseMatrixX transformed = physical * transform_;
    linalg::SparseMatrixX reduced = transform_.transpose() * transformed;
    reduced.makeCompressed();
    return reduced;
}
