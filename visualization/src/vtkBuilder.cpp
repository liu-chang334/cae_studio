#include "vtkBuilder.h"
#include "AnalysisProblemBuilder.h"
#include "FEModel.h"
#include "LinearStaticSolver.h"
#include "StepAnalysis.h"
#include "Pressure.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

#include <vtkCellData.h>
#include <vtkDoubleArray.h>
#include <vtkFieldData.h>
#include <vtkIdTypeArray.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkTypeInt64Array.h>

ConditionSymbols vtkBuilder::buildConditionSymbols(const FEModel &model, const AnalysisStep *step) {
    ConditionSymbols symbols;
    if (!step)
        step = model.primaryStep();
    if (!step)
        return symbols;
    for (const auto &[id, force] : pressureForces(model, *step))
        symbols[id].forces = force;
    for (const auto &load : step->loads) {
        if (load.degreeOfFreedom < 1 || load.degreeOfFreedom > 3 || load.magnitude == 0.0)
            continue;
        std::unordered_set<MeshId> visited;
        forEachTargetNode(model.mesh.nodeSets, load.target, [&](MeshId id) {
            if (visited.insert(id).second)
                symbols[id].forces[load.degreeOfFreedom - 1] += load.magnitude;
        });
    }
    for (const auto &boundary : step->boundaries) {
        if (boundary.degreeOfFreedom < 1 || boundary.degreeOfFreedom > NodalBoundary::dofCount)
            continue;
        forEachTargetNode(model.mesh.nodeSets, boundary.target, [&](MeshId id) {
            symbols[id].prescribed[boundary.degreeOfFreedom - 1] = boundary.displacement;
        });
    }
    return symbols;
}

vtkBuildResult vtkBuilder::build(const MeshData &mesh, const std::vector<KinematicCoupling> &couplings) const {
    vtkBuildResult result;
    // 检查网格数据是否有效
    if (mesh.nodes.empty() || mesh.elements.empty()) {
        result.error = QStringLiteral("网格节点或单元为空");
        return result;
    }
    auto points = vtkSmartPointer<vtkPoints>::New();
    points->SetDataTypeToDouble();
    auto grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
    std::unordered_map<MeshId, vtkIdType> id2pid;
    id2pid.reserve(mesh.nodes.size());
    auto nodeIds = vtkSmartPointer<vtkTypeInt64Array>::New();
    nodeIds->SetName("NodeIds");
    nodeIds->SetNumberOfComponents(1);
    for (const auto &node : mesh.nodes) {
        if (id2pid.find(node.id) != id2pid.end()) {
            result.error = QStringLiteral("存在重复节点编号: %1").arg(static_cast<qlonglong>(node.id));
            return result;
        }
        const auto &xyz = node.coordinates;
        vtkIdType pid = points->InsertNextPoint(xyz[0], xyz[1], xyz[2]);
        nodeIds->InsertNextValue(static_cast<vtkTypeInt64>(node.id));
        id2pid.emplace(node.id, pid);
    }
    grid->SetPoints(points);
    grid->GetPointData()->AddArray(nodeIds);
    auto elementIds = vtkSmartPointer<vtkTypeInt64Array>::New();
    elementIds->SetName("ElementIds");
    elementIds->SetNumberOfComponents(1);
    std::vector<vtkIdType> conn;
    for (const auto &element : mesh.elements) {
        int vtkCellType = VTK_EMPTY_CELL;
        std::size_t expectedNodeCount = 0;
        switch (element.topology) {
        case CellTopology::HEXAHEDRON:
            vtkCellType = VTK_HEXAHEDRON;
            expectedNodeCount = 8;
            break;
        case CellTopology::TETRAHEDRON:
            vtkCellType = VTK_TETRA;
            expectedNodeCount = 4;
            break;
        case CellTopology::QUADRATIC_TETRAHEDRON:
            vtkCellType = VTK_QUADRATIC_TETRA;
            expectedNodeCount = 10;
            break;
        default:
            result.error = QStringLiteral("单元 %1 的拓扑类型暂不支持显示（类型值 %2）")
                               .arg(static_cast<qlonglong>(element.id))
                               .arg(static_cast<int>(element.topology));
            return result;
        }
        if (element.nodeIds.size() != expectedNodeCount) {
            result.error = QStringLiteral("单元 %1 需要 %2 个节点，实际有 %3 个")
                               .arg(static_cast<qlonglong>(element.id))
                               .arg(static_cast<qulonglong>(expectedNodeCount))
                               .arg(static_cast<qulonglong>(element.nodeIds.size()));
            return result;
        }
        conn.clear();
        for (const MeshId nodeId : element.nodeIds) {
            const auto it = id2pid.find(nodeId);
            if (it == id2pid.end()) {
                result.error = QStringLiteral("单元 %1 引用了不存在的节点 %2")
                                   .arg(static_cast<qlonglong>(element.id))
                                   .arg(static_cast<qlonglong>(nodeId));
                return result;
            }
            conn.push_back(it->second);
        }
        grid->InsertNextCell(vtkCellType, static_cast<vtkIdType>(conn.size()), conn.data());
        elementIds->InsertNextValue(static_cast<vtkTypeInt64>(element.id));  // 保留原始单元号
    }
    grid->GetCellData()->AddArray(elementIds);
    if (!couplings.empty()) {
        // 将连接点索引存入网格场数据，后处理网格浅拷贝时可直接复用。
        vtkNew<vtkIdTypeArray> links;
        links->SetName(kinematicCouplingLinks);
        links->SetNumberOfComponents(2);
        for (const auto &coupling : couplings) {
            const auto reference = id2pid.find(coupling.referenceNode);
            if (reference == id2pid.end())
                return {nullptr, QStringLiteral("运动耦合 %1 引用了不存在的参考点").arg(QString::fromStdString(coupling.name))};
            for (const auto nodeId : coupling.surfaceNodes) {
                const auto node = id2pid.find(nodeId);
                if (node == id2pid.end())
                    return {nullptr, QStringLiteral("运动耦合 %1 引用了不存在的端面节点").arg(QString::fromStdString(coupling.name))};
                const vtkIdType endpoints[]{reference->second, node->second};
                links->InsertNextTypedTuple(endpoints);
            }
        }
        grid->GetFieldData()->AddArray(links);
    }
    result.grid = grid;
    return result;
}

vtkBuildResult vtkBuilder::buildResults(const MeshData &mesh, const AnalysisProblemBuilder &analysis,
                                        const LinearStaticResult &solution) const {
    auto result = buildResults(mesh, analysis, solution.displacements, solution.reactions);
    if (!result.success() || !solution.elasticFrame)
        return result;
    const auto &snapshot = solution.elasticFrame->nodes;
    if (snapshot.size() != analysis.globalDofCount() / 3)
        return {nullptr, QStringLiteral("节点结果数量与分析模型不一致")};
    std::vector<NodalFieldValues> values;
    values.reserve(mesh.nodes.size());
    for (const auto &node : mesh.nodes)
        values.push_back(snapshot[analysis.globalDofIndex(node.id, 1) / 3]);
    if (!setNodalFields(result.grid, values))
        return {nullptr, QStringLiteral("节点结果数量与网格不一致")};
    return result;
}

vtkBuildResult vtkBuilder::buildResults(const MeshData &mesh, const AnalysisProblemBuilder &analysis,
                                        const std::vector<double> &displacementValues,
                                        const std::vector<double> &reactionValues) const {
    auto result = build(mesh);  // 先用mesh构建包含grid的result
    if (!result.success())
        return result;
    if (displacementValues.size() != analysis.globalDofCount() || reactionValues.size() != analysis.globalDofCount())
        return {nullptr, QStringLiteral("结果向量维度与自由度数量不一致")};
    auto displacements = vtkSmartPointer<vtkDoubleArray>::New();  // 创建位移结果数组
    displacements->SetName("Displacements");  // 数组命名
    displacements->SetNumberOfComponents(3);  // 数组每个tuple的维度
    const std::array<const char *, 8> names = {"DisplacementMagnitude", "DisplacementX", "DisplacementY", "DisplacementZ",
                                               "ReactionMagnitude",     "ReactionX",     "ReactionY",     "ReactionZ"};
    std::array<vtkSmartPointer<vtkDoubleArray>, 8> fields;
    for (std::size_t i = 0; i < fields.size(); ++i) {  // 逐个初始化结果数组
        fields[i] = vtkSmartPointer<vtkDoubleArray>::New();
        fields[i]->SetName(names[i]);
        fields[i]->SetNumberOfComponents(1);
    }
    for (const auto &node : mesh.nodes) {
        const auto dof = analysis.globalDofIndex(node.id, 1);
        const double *u = displacementValues.data() + dof;  // 指向当前节点x方向的位移值
        const double *rf = reactionValues.data() + dof;  // 指向当前节点x方向的反力
        displacements->InsertNextTypedTuple(u);  // 向数组中追加tuple
        const std::array<double, 8> values = {std::hypot(u[0], u[1], u[2]),    u[0],  u[1],  u[2],
                                              std::hypot(rf[0], rf[1], rf[2]), rf[0], rf[1], rf[2]};
        for (std::size_t i = 0; i < fields.size(); ++i)
            fields[i]->InsertNextValue(values[i]);  // 向数组中追加值
    }
    result.grid->GetPointData()->SetVectors(displacements);  // 把3分量displacements挂到grid的点数据上
    for (const auto &field : fields)
        result.grid->GetPointData()->AddArray(field);  // 把8个结果数组挂到grid的点数据上
    return result;
}

bool vtkBuilder::setNodalFields(vtkUnstructuredGrid *grid, const std::vector<NodalFieldValues> &values, const ResultFields &fields) {
    if (!grid || (fields.material() && values.size() != static_cast<std::size_t>(grid->GetNumberOfPoints())))
        return false;

    auto *pointData = grid->GetPointData();
    const auto count = grid->GetNumberOfPoints();
    for (std::size_t component = 0; component < nodalFieldNames.size(); ++component) {
        const auto *name = nodalFieldNames[component];
        if (component < 6 ? !fields.strain : !fields.stress) {
            pointData->RemoveArray(name);
            continue;
        }
        auto *array = vtkDoubleArray::SafeDownCast(pointData->GetArray(name));
        if (!array) {
            auto created = vtkSmartPointer<vtkDoubleArray>::New();
            created->SetName(name);
            pointData->AddArray(created);
            array = created;
        }
        array->SetNumberOfComponents(1);
        array->SetNumberOfTuples(count);
        for (vtkIdType point = 0; point < count; ++point)
            array->SetValue(point, values[static_cast<std::size_t>(point)][component]);
        array->Modified();
    }
    grid->Modified();
    return true;
}

namespace {
bool setNodalVector(vtkUnstructuredGrid *grid, const std::vector<double> &values,
                    const std::array<const char *, 4> &names, const char *vectorName = nullptr) {
    if (!grid || (!values.empty() && values.size() != 3 * static_cast<std::size_t>(grid->GetNumberOfPoints())))
        return false;

    auto *pointData = grid->GetPointData();
    if (values.empty()) {
        if (vectorName)
            pointData->RemoveArray(vectorName);
        for (const auto *name : names)
            pointData->RemoveArray(name);
        grid->Modified();
        return true;
    }
    const auto count = grid->GetNumberOfPoints();
    const auto getArray = [&](const char *name, int components) {
        auto *array = vtkDoubleArray::SafeDownCast(pointData->GetArray(name));
        if (!array) {
            auto created = vtkSmartPointer<vtkDoubleArray>::New();
            created->SetName(name);
            pointData->AddArray(created);
            array = created;
        }
        array->SetNumberOfComponents(components);
        array->SetNumberOfTuples(count);
        return array;
    };
    auto *vectors = vectorName ? getArray(vectorName, 3) : nullptr;
    auto *magnitude = getArray(names[0], 1);
    auto *x = getArray(names[1], 1);
    auto *y = getArray(names[2], 1);
    auto *z = getArray(names[3], 1);
    if (vectors)
        pointData->SetActiveVectors(vectorName);
    for (vtkIdType point = 0; point < count; ++point) {
        const double *u = values.data() + 3 * point;
        if (vectors)
            vectors->SetTypedTuple(point, u);
        magnitude->SetValue(point, std::hypot(u[0], u[1], u[2]));
        x->SetValue(point, u[0]);
        y->SetValue(point, u[1]);
        z->SetValue(point, u[2]);
    }
    for (auto *array : {magnitude, x, y, z})
        array->Modified();
    if (vectors)
        vectors->Modified();
    grid->Modified();
    return true;
}
}  // namespace

bool vtkBuilder::setDisplacements(vtkUnstructuredGrid *grid, const std::vector<double> &displacements) {
    return setNodalVector(grid, displacements, displacementFields, "Displacements");
}

double vtkBuilder::automaticDeformationScale(vtkUnstructuredGrid *model, const StepResult &step, std::size_t frameIndex) {
    if (!model || frameIndex >= step.frames.size())
        return 1.0;
    double bounds[6];
    model->GetBounds(bounds);
    const double span = std::max({bounds[1] - bounds[0], bounds[3] - bounds[2], bounds[5] - bounds[4]});
    double maximum = 0.0;
    const auto measure = [&](const FieldResultFrame &frame) {
        const auto &u = frame.nodal.displacements;
        for (std::size_t i = 0; i + 2 < u.size(); i += 3)
            maximum = std::max(maximum, std::hypot(u[i], u[i + 1], u[i + 2]));
    };
    if (step.frames[frameIndex].frequency)
        measure(step.frames[frameIndex]);
    else
        for (const auto &frame : step.frames)
            measure(frame);
    return maximum > 0.0 && span > 0.0 ? 0.1 * span / maximum : 1.0;
}

bool vtkBuilder::setReactions(vtkUnstructuredGrid *grid, const std::vector<double> &reactions) {
    return setNodalVector(grid, reactions, reactionFields);
}
