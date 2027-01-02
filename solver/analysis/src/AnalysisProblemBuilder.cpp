#include "AnalysisProblemBuilder.h"
#include "C3D10Element.h"
#include "C3D4Element.h"
#include "C3D8Element.h"
#include "FEModel.h"
#include "KinematicDofs.h"
#include "LinearElastic.h"
#include "MisesPlasticity.h"
#include "StiffnessAssembly.h"
#include "Pressure.h"

#include <cmath>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

std::size_t AnalysisProblemBuilder::addElement(std::unique_ptr<SolidElement3D> element, std::optional<MeshId> sourceId) {
    if (!element)
        throw std::invalid_argument("Cannot add a null element");
    elements_.push_back({std::move(element), sourceId});
    problem_.reset();
    sparseStiffness_.reset();
    return elements_.size();
}

void AnalysisProblemBuilder::removeElement(std::size_t number) {
    const auto index = static_cast<std::ptrdiff_t>(indexOf(number));
    elements_.erase(elements_.begin() + index);
    problem_.reset();
    sparseStiffness_.reset();
}

std::size_t AnalysisProblemBuilder::globalDofIndex(MeshId nodeId, int direction) const {
    if (direction < 1 || direction > 3)
        throw std::out_of_range("Direction must be in [1,3]");
    const auto node = nodeIndexById_.find(nodeId);
    if (node == nodeIndexById_.end())
        throw std::out_of_range("Unknown node ID: " + std::to_string(nodeId));
    return 3 * (node->second) + static_cast<std::size_t>(direction - 1);
}

std::size_t AnalysisProblemBuilder::indexOf(std::size_t number) const {
    if (number == 0 || number > elements_.size())
        throw std::out_of_range("Invalid element number");
    return number - 1;
}

std::shared_ptr<const Material3D> resolveMaterial(MeshId elementId, const MaterialDatabase &database,
                                                  const std::unordered_map<std::string, const MaterialData *> &materialsByName,
                                                  std::unordered_map<std::string, std::shared_ptr<const Material3D>> &materialCache) {
    const std::string label = "Element" + std::to_string(elementId);
    const std::string &name = database.materialNameFor(elementId);
    const auto cached = materialCache.find(name);  // 材料名->已缓存材料
    if (cached != materialCache.end())
        return cached->second;  // 已有缓存
    const auto definition = materialsByName.find(name);  // 没有缓存, 材料名->材料数据
    if (definition == materialsByName.end())  // 找不到指定的材料名
        throw std::invalid_argument(label + " references unknown material " + name);
    const MaterialData &data = *definition->second;
    if (!data.elastic)  // 如果数据中没有弹性参数
        throw std::invalid_argument(label + " requires a linear elastic material: " + name);
    // 创建新材料实例
    std::shared_ptr<const Material3D> material;
    if (data.plasticity)
        material = std::make_shared<const MisesPlasticityMaterial>(*data.elastic, *data.plasticity, data.density);
    else
        material = std::make_shared<const LinearElasticMaterial>(*data.elastic, data.density);
    materialCache.emplace(name, material);
    return material;
}

AnalysisProblemBuilder::AnalysisProblemBuilder(const FEModel &model, linalg::MatrixStorage storage, bool native)
    : model_(model), storage_(storage), native_(native), hasPlasticity_(model.matDatabase.hasPlasticity()) {
    // 01. 构建节点源id->连续0-based节点索引映射表
    nodeIndexById_.reserve(model.mesh.nodes.size());
    for (std::size_t i = 0; i < model.mesh.nodes.size(); ++i) {
        const MeshId sourceId = model.mesh.nodes[i].id;
        if (!nodeIndexById_.emplace(sourceId, i).second)  // 检查节点id是否重复
            throw std::invalid_argument("Duplicate node ID: " + std::to_string(sourceId));
    }
    // 02. 构建材料名->材料地址映射表
    std::unordered_map<std::string, const MaterialData *> materialsByName;
    const auto &database = model.matDatabase;
    for (const auto &data : database.materials) {
        if (!materialsByName.emplace(data.name, &data).second)  // 检查材料名是否重复
            throw std::invalid_argument("Duplicate material name: " + data.name);
    }
    // 03. 构建材料缓存表(首次使用才创建)
    std::unordered_map<std::string, std::shared_ptr<const Material3D>> materialCache;
    std::unordered_set<MeshId> elementIds;
    elementIds.reserve(model.mesh.elements.size());
    // 04. 根据网格记录创建计算单元, 保留原始单元id
    for (const MeshElement &record : model.mesh.elements) {
        const std::string label = "Element" + std::to_string(record.id);
        if (!elementIds.insert(record.id).second)  // 检查单元id是否重复
            throw std::invalid_argument("Duplicate element ID: " + std::to_string(record.id));
        switch (record.formulation) {
        case ElementFormulation::C3D8:
        case ElementFormulation::C3D8R:
        case ElementFormulation::C3D4:
        case ElementFormulation::C3D10: {
            std::vector<MeshNode> nodes;
            nodes.reserve(record.nodeIds.size());
            for (MeshId nodeId : record.nodeIds) {
                const auto iter = nodeIndexById_.find(nodeId);
                if (iter == nodeIndexById_.end())
                    throw std::invalid_argument(label + " references unknown node " + std::to_string(nodeId));
                nodes.push_back(model.mesh.nodes[iter->second]);
            }
            // 05. 查找材料
            auto material = resolveMaterial(record.id, database, materialsByName, materialCache);
            // 06. 创建计算单元
            try {
                if (record.formulation == ElementFormulation::C3D8)
                    addElement(std::make_unique<C3D8Element>(std::move(nodes), std::move(material)), record.id);
                else if (record.formulation == ElementFormulation::C3D8R)
                    addElement(std::make_unique<C3D8Element>(std::move(nodes), std::move(material), C3D8Element::Integration::Reduced),
                               record.id);
                else if (record.formulation == ElementFormulation::C3D4)
                    addElement(std::make_unique<C3D4Element>(std::move(nodes), std::move(material)), record.id);
                else
                    addElement(std::make_unique<C3D10Element>(std::move(nodes), std::move(material)), record.id);
            } catch (const std::domain_error &error) {
                throw std::domain_error(label + ": " + error.what());
            }
            break;
        }
        case ElementFormulation::Unspecified:
            throw std::invalid_argument(label + " has no element formulation");
        default:
            throw std::invalid_argument(label + " has an unsupported formulation");
        }
    }
    if (!model.kinematicCouplings.empty())
        kinematicDofs_ = std::make_shared<const KinematicDofs>(model.mesh, model.kinematicCouplings, nodeIndexById_);
}

const AnalysisProblem &AnalysisProblemBuilder::build(const AnalysisStep &step) & {
    return std::visit([&](const auto &parameters) -> const AnalysisProblem & { return buildProblem(parameters, step); },
                      step.parameters);
}

const AnalysisProblem &AnalysisProblemBuilder::buildProblem(const StaticStep &parameters, const AnalysisStep &step) {
    auto conditions = nodalConditions(step);
    if (hasPlasticity_) {
        if (parameters.perturbation)
            throw std::invalid_argument("暂不支持含塑性材料的静力扰动步");
        if (elements_.empty())
            throw std::invalid_argument("Nonlinear static analysis requires elements");
        if (!problem_ || !std::holds_alternative<NonlinearStaticProblem>(*problem_))
            problem_ = NonlinearStaticProblem{analysisElements(), {}, {}, kinematicDofs_};
        auto &problem = std::get<NonlinearStaticProblem>(*problem_);
        problem.loads = std::move(conditions.forces);
        problem.prescribedDisplacements = std::move(conditions.prescribed);
        return *problem_;
    }
    if (!problem_ || !std::holds_alternative<RawLinearSystem>(*problem_))
        problem_ = buildElasticSystem(storage_);
    auto &system = std::get<RawLinearSystem>(*problem_);
    system.originalRhs = std::move(conditions.forces);
    system.prescribedValues = std::move(conditions.prescribed);
    return *problem_;
}

const AnalysisProblem &AnalysisProblemBuilder::buildProblem(const ExplicitDynamicsStep &, const AnalysisStep &step) {
    return problem_.emplace(buildExplicitDynamicsProblem(nodalConditions(step)));
}

const AnalysisProblem &AnalysisProblemBuilder::buildProblem(const FrequencyStep &parameters, const AnalysisStep &step) {
    if (hasPlasticity_ || elements_.empty())
        throw std::invalid_argument("模态分析需要线弹性实体单元");
    if (!parameters.modeCount || *parameters.modeCount == 0)
        throw std::invalid_argument("模态阶数必须为正整数");
    if (!step.loads.empty())
        throw std::invalid_argument("自由振动模态步不支持外载荷");
    auto conditions = nodalConditions(step);
    std::vector<std::size_t> freeDofs;
    for (std::size_t i = 0; i < conditions.prescribed.size(); ++i) {
        if (!conditions.prescribed[i])
            freeDofs.push_back(i);
        else if (*conditions.prescribed[i] != 0.0)
            throw std::invalid_argument("模态分析仅支持齐次位移约束");
    }
    if (*parameters.modeCount > freeDofs.size())
        throw std::invalid_argument("请求的模态阶数超过可用自由度数 " + std::to_string(freeDofs.size()));
    auto system = buildElasticSystem(linalg::MatrixStorage::Sparse);
    system.originalRhs = std::move(conditions.forces);
    system.prescribedValues = std::move(conditions.prescribed);
    return problem_.emplace(ModalProblem{globalDofCount(), std::move(system), std::move(freeDofs), *parameters.modeCount});
}

AnalysisProblemBuilder::NodalConditions AnalysisProblemBuilder::nodalConditions(const AnalysisStep &step) const {
    const bool dynamic = step.type() == AnalysisType::ExplicitDynamics;
    if (kinematicDofs_ && dynamic)
        throw std::invalid_argument("Explicit dynamics does not support kinematic coupling");
    const auto size = kinematicDofs_ ? kinematicDofs_->independentSize() : globalDofCount();
    NodalConditions conditions;
    conditions.forces.assign(size, 0.0);
    for (const auto &[id, force] : pressureForces(model_, step))
        for (int d = 0; d < 3; ++d)
            conditions.forces[globalDofIndex(id, d + 1)] += force[d];
    conditions.prescribed.resize(size);
    std::unordered_map<std::string, std::size_t> amplitudeLoadIndices;
    for (const auto &load : step.loads) {
        if (!std::isfinite(load.magnitude))
            throw std::invalid_argument("Nodal load must be finite");
        auto *forces = &conditions.forces;
        if (!load.amplitudeName.empty()) {
            if (!dynamic)
                throw std::invalid_argument("Nodal load amplitudes require an explicit dynamics step");
            const auto amplitude = model_.amplitudes.find(load.amplitudeName);
            if (amplitude == model_.amplitudes.end())
                throw std::invalid_argument("Unknown smooth step amplitude: " + load.amplitudeName);
            auto &loads = conditions.timeDependentLoads;
            const auto [index, inserted] = amplitudeLoadIndices.try_emplace(load.amplitudeName, loads.size());
            if (inserted)
                loads.push_back({amplitude->second, linalg::VectorX(globalDofCount(), 0.0)});
            forces = &loads[index->second].magnitudes;
        }
        std::unordered_set<MeshId> loadedNodes;
        forEachTargetNode(model_.mesh.nodeSets, load.target, [&](MeshId nodeId) {
            if (!loadedNodes.insert(nodeId).second)
                return;
            if (kinematicDofs_) {
                const auto node = globalDofIndex(nodeId, 1) / 3;
                if (load.degreeOfFreedom < 1 || load.degreeOfFreedom > NodalBoundary::dofCount ||
                    (load.degreeOfFreedom > 3 && !kinematicDofs_->isReference(node)))
                    throw std::invalid_argument("A rotational load requires a kinematic reference node");
                kinematicDofs_->addLoad(*forces, node, load.degreeOfFreedom, load.magnitude);
            } else {
                (*forces)[globalDofIndex(nodeId, load.degreeOfFreedom)] += load.magnitude;
            }
        });
    }
    for (const auto &boundary : step.boundaries) {
        if (!kinematicDofs_ && boundary.degreeOfFreedom > 3 && boundary.degreeOfFreedom <= NodalBoundary::dofCount)
            continue;
        if (!std::isfinite(boundary.displacement))
            throw std::invalid_argument("Prescribed displacement must be finite");
        forEachTargetNode(model_.mesh.nodeSets, boundary.target, [&](MeshId nodeId) {
            if (kinematicDofs_) {
                const auto node = globalDofIndex(nodeId, 1) / 3;
                if (boundary.degreeOfFreedom < 1 || boundary.degreeOfFreedom > NodalBoundary::dofCount)
                    throw std::invalid_argument("Invalid prescribed degree of freedom");
                if (boundary.degreeOfFreedom <= 3 || kinematicDofs_->isReference(node))
                    kinematicDofs_->prescribe(conditions.prescribed, node, boundary.degreeOfFreedom, boundary.displacement);
                return;
            }
            const auto dof = globalDofIndex(nodeId, boundary.degreeOfFreedom);
            auto &prescribed = conditions.prescribed[dof];
            if (prescribed.has_value() && *prescribed != boundary.displacement)
                throw std::invalid_argument("Conflicting prescribed displacement at node " + std::to_string(nodeId) + ", direction " +
                                            std::to_string(boundary.degreeOfFreedom));
            prescribed = boundary.displacement;
        });
    }
    return conditions;
}

std::vector<std::size_t> AnalysisProblemBuilder::elementDofs(const SolidElement3D &element) const {
    std::vector<std::size_t> dofs;
    dofs.reserve(element.dofCount());
    for (const auto &node : element.nodes()) {
        const auto gx = globalDofIndex(node.id, 1);
        dofs.push_back(gx);
        dofs.push_back(gx + 1);
        dofs.push_back(gx + 2);
    }
    return dofs;
}

std::vector<AnalysisElement> AnalysisProblemBuilder::analysisElements() const {
    std::vector<AnalysisElement> elements;
    elements.reserve(elements_.size());
    for (const auto &entry : elements_)
        elements.push_back({entry.element, elementDofs(*entry.element), entry.sourceId});
    return elements;
}

RawLinearSystem AnalysisProblemBuilder::buildElasticSystem(linalg::MatrixStorage storage) {
    auto elements = analysisElements();
    const auto assemble = [&elements](auto &stiffness) {
        for (const auto &entry : elements)
            addElementStiffness(stiffness, entry.element->computeElasticStiffness(), entry.globalDofs);
    };
    if (storage == linalg::MatrixStorage::Dense) {
        linalg::MatrixX stiffness(globalDofCount(), globalDofCount());
        assemble(stiffness);
        if (kinematicDofs_)
            stiffness = kinematicDofs_->projectStiffness(stiffness);
        return {std::move(stiffness), {}, {}, std::move(elements), kinematicDofs_};
    }
    if (native_ && !kinematicDofs_) {
        linalg::Csr::Pattern pattern(globalDofCount());
        for (const auto &e : elements)
            for (auto i : e.globalDofs)
                pattern[i].insert(pattern[i].end(), e.globalDofs.begin(), e.globalDofs.end());
        auto matrix = std::make_shared<linalg::Csr>(std::move(pattern));
        for (const auto &e : elements) {
            const auto k = e.element->computeElasticStiffness();
            const auto &d = e.globalDofs;
            for (std::size_t i = 0; i < d.size(); ++i)
                for (std::size_t j = 0; j < d.size(); ++j)
                    matrix->add(d[i], d[j], k(i,j));
        }
        return {matrix, {}, {}, std::move(elements), {}};
    }
    if (!sparseStiffness_) {
        auto stiffness = makeStiffnessPattern(globalDofCount(), elements);
        assemble(stiffness);
        if (kinematicDofs_)
            stiffness = kinematicDofs_->projectStiffness(stiffness);
        sparseStiffness_ = std::make_shared<const linalg::SparseMatrixX>(std::move(stiffness));
    }
    return {sparseStiffness_, {}, {}, std::move(elements), kinematicDofs_};
}

ExplicitDynamicsProblem AnalysisProblemBuilder::buildExplicitDynamicsProblem(NodalConditions conditions) const {
    if (elements_.empty())
        throw std::invalid_argument("Explicit dynamics requires at least one element");
    if (hasPlasticity_) {
        std::unordered_set<std::string> plasticMaterials;
        for (const auto &data : model_.matDatabase.materials)
            if (data.plasticity)
                plasticMaterials.insert(data.name);
        for (const auto &entry : elements_) {
            if (!entry.sourceId)
                continue;
            const auto &name = model_.matDatabase.materialNameFor(*entry.sourceId);
            if (plasticMaterials.count(name))
                throw std::invalid_argument("Element" + std::to_string(*entry.sourceId) +
                                            " requires a linear elastic material for explicit dynamics: " + name);
        }
    }

    ExplicitDynamicsProblem problem{linalg::VectorX(globalDofCount(), 0.0),   std::move(conditions.forces),
                                    std::move(conditions.prescribed),         {},
                                    std::move(conditions.timeDependentLoads), analysisElements()};
    problem.elements.reserve(elements_.size());
    for (const auto &entry : problem.elementDefinitions) {
        const auto &element = *entry.element;
        const auto &dofs = entry.globalDofs;
        try {
            const auto mass = element.computeLumpedMass();
            if (mass.size() != dofs.size())
                throw std::invalid_argument("Lumped mass dimensions do not match element DOFs");
            for (std::size_t i = 0; i < dofs.size(); ++i)
                problem.lumpedMass[dofs[i]] += mass[i];
        } catch (const std::invalid_argument &error) {
            if (!entry.sourceId)
                throw;
            throw std::invalid_argument("Element " + std::to_string(*entry.sourceId) + ": " + error.what());
        }
        problem.elements.push_back({dofs, element.computeElasticStiffness()});
    }

    for (std::size_t dof = 0; dof < problem.lumpedMass.size(); ++dof) {
        const double mass = problem.lumpedMass[dof];
        if (!std::isfinite(mass) || mass < 0.0 || (mass == 0.0 && !problem.prescribedDisplacements[dof]))
            throw std::invalid_argument("Invalid lumped mass at global DOF " + std::to_string(dof));
    }
    return problem;
}
