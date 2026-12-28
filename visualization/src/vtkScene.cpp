#include "vtkScene.h"
#include "vtkBuilder.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <queue>
#include <unordered_map>
#include <utility>
#include <vector>

#include <QStandardPaths>

#include <vtkActor.h>
#include <vtkActor2D.h>
#include <vtkAxesActor.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkCellPicker.h>
#include <vtkCellType.h>
#include <vtkCommand.h>
#include <vtkCoordinate.h>
#include <vtkCutter.h>
#include <vtkDataSetMapper.h>
#include <vtkDiscretizableColorTransferFunction.h>
#include <vtkDoubleArray.h>
#include <vtkExtractCells.h>
#include <vtkExtractEdges.h>
#include <vtkFieldData.h>
#include <vtkIdTypeArray.h>
#include <vtkLabelPlacementMapper.h>
#include <vtkLookupTable.h>
#include <vtkMatrix4x4.h>
#include <vtkNew.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkPlane.h>
#include <vtkPointData.h>
#include <vtkPointPicker.h>
#include <vtkPointSetToLabelHierarchy.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkPolyDataMapper2D.h>
#include <vtkProperty.h>
#include <vtkProperty2D.h>
#include <vtkRenderer.h>
#include <vtkScalarBarActor.h>
#include <vtkShaderProperty.h>
#include <vtkStringArray.h>
#include <vtkTableBasedClipDataSet.h>
#include <vtkTextActor.h>
#include <vtkTextProperty.h>
#include <vtkTubeFilter.h>
#include <vtkTypeInt64Array.h>
#include <vtkUniforms.h>
#include <vtkUnsignedCharArray.h>
#include <vtkUnstructuredGrid.h>

namespace {
using Point = std::array<double, 3>;
constexpr std::array<unsigned char, 3> constraintColor{23, 63, 112};

Point shifted(Point point, int axis, double distance) {
    point[axis] += distance;
    return point;
}

class SymbolGeometry {
public:
    void mark(const Point &point) {
        const auto id = points_->InsertNextPoint(point.data());
        vertices_->InsertNextCell(1, &id);
    }

    void arrow(const Point &tip, int direction, double length) {
        const auto head = shifted(tip, direction, -0.28 * length);
        line({shifted(tip, direction, -length), tip});
        for (int axis : {(direction + 1) % 3, (direction + 2) % 3}) {
            const double width = 0.12 * std::abs(length);
            line({shifted(head, axis, width), tip, shifted(head, axis, -width)});
        }
    }

    void segment(const Point &start, const Point &end) { line({start, end}); }

    vtkSmartPointer<vtkActor2D> actor(double r, double g, double b, double lineWidth = 1.5) {
        if (points_->GetNumberOfPoints() == 0)
            return nullptr;
        vtkNew<vtkPolyData> data;
        data->SetPoints(points_);
        data->SetVerts(vertices_);
        data->SetLines(lines_);
        vtkNew<vtkCoordinate> world;
        world->SetCoordinateSystemToWorld();
        vtkNew<vtkPolyDataMapper2D> mapper;
        mapper->SetInputData(data);
        mapper->SetTransformCoordinate(world);
        mapper->TransformCoordinateUseDoubleOn();
        auto actor = vtkSmartPointer<vtkActor2D>::New();
        actor->SetMapper(mapper);
        actor->GetProperty()->SetColor(r, g, b);
        actor->GetProperty()->SetLineWidth(lineWidth);
        actor->GetProperty()->SetPointSize(3.5);
        actor->GetProperty()->SetDisplayLocationToForeground();
        actor->PickableOff();
        actor->SetVisibility(false);
        return actor;
    }

    SymbolGeometry() { points_->SetDataTypeToDouble(); }

private:
    void line(std::initializer_list<Point> points) {
        lines_->InsertNextCell(static_cast<int>(points.size()));
        for (const auto &point : points)
            lines_->InsertCellPoint(points_->InsertNextPoint(point.data()));
    }

    vtkNew<vtkPoints> points_;
    vtkNew<vtkCellArray> vertices_;
    vtkNew<vtkCellArray> lines_;
};

vtkSmartPointer<vtkActor2D> makeLoadLabels(vtkPolyData *data) {
    vtkNew<vtkPointSetToLabelHierarchy> hierarchy;
    hierarchy->SetInputData(data);
    hierarchy->SetLabelArrayName("ForceLabel");
    hierarchy->SetPriorityArrayName("ForcePriority");
    auto *font = hierarchy->GetTextProperty();
    const auto timesNewRoman = QStandardPaths::locate(QStandardPaths::FontsLocation, QStringLiteral("timesi.ttf"));
    if (timesNewRoman.isEmpty()) {
        font->SetFontFamilyToTimes();
    } else {
        font->SetFontFamily(VTK_FONT_FILE);
        font->SetFontFile(timesNewRoman.toUtf8().constData());
    }
    font->SetFontSize(13);
    font->ItalicOn();
    font->SetColor(0.0, 0.0, 0.0);
    font->ShadowOff();
    font->SetBackgroundOpacity(0.0);
    vtkNew<vtkLabelPlacementMapper> mapper;
    mapper->SetInputConnection(hierarchy->GetOutputPort());
    mapper->UseDepthBufferOff();
    mapper->PlaceAllLabelsOff();
    mapper->SetMaximumLabelFraction(0.22);
    mapper->SetShapeToNone();
    mapper->SetBackgroundOpacity(0.0);
    auto actor = vtkSmartPointer<vtkActor2D>::New();
    actor->SetMapper(mapper);
    actor->GetProperty()->SetDisplayLocationToForeground();
    actor->PickableOff();
    actor->SetVisibility(false);
    return actor;
}

struct LoadLabelCell {
    int column;
    int row;
    double force;

    bool operator==(const LoadLabelCell &other) const {
        return column == other.column && row == other.row && force == other.force;
    }
};

struct LoadLabelCellHash {
    std::size_t operator()(const LoadLabelCell &cell) const {
        const auto position = static_cast<std::size_t>(cell.column) * 73856093u ^ static_cast<std::size_t>(cell.row) * 19349663u;
        return position ^ std::hash<double>{}(cell.force);
    }
};
}  // namespace

vtkScene::vtkScene() : renderer_(vtkSmartPointer<vtkRenderer>::New()) {
    renderer_->GradientBackgroundOn();  // 渐变背景
    renderer_->SetBackground(0.95, 0.975, 0.98);  // 下方柔和冷白，与日志渐变衔接
    renderer_->SetBackground2(1.0, 1.0, 1.0);  // 上方白色
    conditionObserver_ = renderer_->AddObserver(vtkCommand::StartEvent, this, &vtkScene::updateConditionOverlays);
    // renderer_->SetBackground(0.043, 0.071, 0.125);
    // renderer_->SetBackground2(0.106, 0.169, 0.251);
}

vtkScene::~vtkScene() { renderer_->RemoveObserver(conditionObserver_); }

vtkRenderer *vtkScene::renderer() const { return renderer_.GetPointer(); }

void vtkScene::setMesh(vtkUnstructuredGrid *grid, bool resetView) {
    if (!grid)
        return;

    vtkSmartPointer<vtkUnstructuredGrid> incoming = grid;
    clear();
    grid_ = incoming;
    referencePoints_ = grid_->GetPoints();
    auto mapper = vtkSmartPointer<vtkDataSetMapper>::New();
    mapper->SetInputData(grid_);
    mapper->ScalarVisibilityOff();
    meshActor_ = vtkSmartPointer<vtkActor>::New();
    meshActor_->SetMapper(mapper);
    meshActor_->GetProperty()->EdgeVisibilityOff();
    renderer_->AddActor(meshActor_);
    buildMeshEdges();
    buildKinematicCouplingLines();
    setMeshRevealProgress(1.0);
    if (resetView)
        resetCamera();
    else
        renderer_->ResetCameraClippingRange();
}

bool vtkScene::setSectionPlane(const std::optional<SectionPlane> &section) {
    if (!grid_)
        return false;
    if (section) {
        auto n = section->normal;
        const double length = std::hypot(n[0], n[1], n[2]);
        if (!std::isfinite(length) || length <= 0.0 ||
            !std::all_of(section->origin.begin(), section->origin.end(), [](double x) { return std::isfinite(x); }))
            return false;
        for (auto &v : n)
            v /= length;
        if (!clipPlane_) {
            clipPlane_ = vtkSmartPointer<vtkPlane>::New();
            cutPlane_ = vtkSmartPointer<vtkPlane>::New();
            for (auto *actor : {meshActor_.GetPointer(), edgeActor_.GetPointer(), edgeWaveActor_.GetPointer()})
                if (actor)
                    actor->GetMapper()->AddClippingPlane(clipPlane_);

            // 外表面和原始边线在 GPU 上裁剪。只计算相交单元的截面，保留单元号和插值场。
            vtkNew<vtkCutter> cutter;
            cutter->SetInputData(grid_);
            cutter->SetCutFunction(cutPlane_);
            cutter->GenerateTrianglesOff();
            cutter->SetOutputPointsPrecision(vtkAlgorithm::DOUBLE_PRECISION);
            vtkNew<vtkPolyDataMapper> mapper;
            mapper->SetInputConnection(cutter->GetOutputPort());
            sectionActor_ = vtkSmartPointer<vtkActor>::New();
            sectionActor_->SetMapper(mapper);
            auto *property = sectionActor_->GetProperty();
            property->LightingOff();
            property->SetColor(0.98, 0.74, 0.39);
            property->EdgeVisibilityOn();
            property->SetEdgeColor(0.12, 0.19, 0.22);
            property->SetLineWidth(1.1);
            renderer_->AddActor(sectionActor_);
            syncSectionColors();
        }
        clipPlane_->SetOrigin(section->origin.data());
        clipPlane_->SetNormal(n.data());
        // 截面与单元面重合时，取保留侧的单元编号。
        cutPlane_->SetOrigin(section->origin.data());
        cutPlane_->SetNormal(-n[0], -n[1], -n[2]);
    } else {
        if (!clipPlane_)
            return true;
        for (auto *actor : {meshActor_.GetPointer(), edgeActor_.GetPointer(), edgeWaveActor_.GetPointer()})
            if (actor)
                actor->GetMapper()->RemoveClippingPlane(clipPlane_);
        renderer_->RemoveActor(sectionActor_);
        sectionActor_ = nullptr;
        clipPlane_ = nullptr;
        cutPlane_ = nullptr;
    }
    clearHighlight();
    rebuildOverlays();
    return true;
}

void vtkScene::faceSection() {
    if (!clipPlane_)
        return;
    auto *camera = renderer_->GetActiveCamera();
    const auto *n = clipPlane_->GetNormal();
    const auto *focus = camera->GetFocalPoint();
    const double distance = camera->GetDistance();
    camera->SetPosition(focus[0] - distance * n[0], focus[1] - distance * n[1], focus[2] - distance * n[2]);
    if (std::abs(n[2]) > 0.9)
        camera->SetViewUp(0, 1, 0);
    else
        camera->SetViewUp(0, 0, 1);
    camera->OrthogonalizeViewUp();
    renderer_->ResetCamera();
}

void vtkScene::syncSectionColors() {
    if (!sectionActor_)
        return;
    auto *surface = meshActor_->GetMapper();
    auto *section = sectionActor_->GetMapper();
    section->SetScalarVisibility(surface->GetScalarVisibility());
    if (surface->GetScalarVisibility()) {
        section->SetLookupTable(surface->GetLookupTable());
        section->UseLookupTableScalarRangeOn();
        section->SetScalarModeToUsePointFieldData();
        section->SelectColorArray(surface->GetArrayName());
        section->InterpolateScalarsBeforeMappingOn();
    }
}

bool vtkScene::setDeformation(double scale) {
    if (!grid_ || !referencePoints_ || !std::isfinite(scale))
        return false;
    auto *u = vtkDoubleArray::SafeDownCast(grid_->GetPointData()->GetArray("Displacements"));
    const auto count = referencePoints_->GetNumberOfPoints();
    vtkSmartPointer<vtkPoints> points = referencePoints_;
    if (scale != 0.0 && u) {
        if (u->GetNumberOfComponents() != 3 || u->GetNumberOfTuples() != count)
            return false;
        // 结果网格与原模型浅拷贝共享坐标。始终从原坐标计算，完成后再替换显示网格的点集。
        points = vtkSmartPointer<vtkPoints>::New();
        points->SetDataTypeToDouble();
        points->SetNumberOfPoints(count);
        for (vtkIdType i = 0; i < count; ++i) {
            Point xyz, displacement;
            referencePoints_->GetPoint(i, xyz.data());
            u->GetTypedTuple(i, displacement.data());
            for (int axis = 0; axis < 3; ++axis) {
                xyz[axis] += scale * displacement[axis];
                if (!std::isfinite(xyz[axis]))
                    return false;
            }
            points->SetPoint(i, xyz.data());
        }
    } else if (grid_->GetPoints() == referencePoints_) {
        return true;
    }

    grid_->SetPoints(points);
    if (edgeActor_) {
        auto *mapper = vtkPolyDataMapper::SafeDownCast(edgeActor_->GetMapper());
        mapper->GetInput()->SetPoints(points);
    }
    if (edgeWaveActor_) {
        renderer_->RemoveActor(edgeWaveActor_);
        edgeWaveActor_ = nullptr;  // 下次刷新时仅在启用波纹的情况下重新生成
    }
    if (highlightedNode_) {
        const auto id = *highlightedNode_;
        clearHighlight();
        if (!clipPlane_ || clipPlane_->EvaluateFunction(grid_->GetPoint(id)) >= 0)
            highlightNode(id);
    }
    rebuildOverlays();
    renderer_->ResetCameraClippingRange();
    return true;
}

void vtkScene::rebuildOverlays() {
    if (kinematicCouplingLines_) {
        renderer_->RemoveActor2D(kinematicCouplingLines_);
        kinematicCouplingLines_ = nullptr;
    }
    buildKinematicCouplingLines();
    buildConditionSymbols();
    setConditionVisibility(loadMode_, showBoundaries_);
}

void vtkScene::buildKinematicCouplingLines() {
    auto *links = vtkIdTypeArray::SafeDownCast(grid_->GetFieldData()->GetArray(vtkBuilder::kinematicCouplingLinks));
    if (!links || links->GetNumberOfComponents() != 2)
        return;

    SymbolGeometry geometry;
    for (vtkIdType i = 0; i < links->GetNumberOfTuples(); ++i) {
        vtkIdType endpoints[2];
        links->GetTypedTuple(i, endpoints);
        Point reference, node;
        grid_->GetPoint(endpoints[0], reference.data());
        grid_->GetPoint(endpoints[1], node.data());
        if (clipPlane_) {
            const double a = clipPlane_->EvaluateFunction(reference.data());
            const double b = clipPlane_->EvaluateFunction(node.data());
            if (a < 0 && b < 0)
                continue;
            if (a < 0 || b < 0) {
                auto &outside = a < 0 ? reference : node;
                for (int axis = 0; axis < 3; ++axis)
                    outside[axis] = reference[axis] + (node[axis] - reference[axis]) * (a / (a - b));
            }
        }
        geometry.segment(reference, node);
    }
    kinematicCouplingLines_ = geometry.actor(75.0 / 255.0, 104.0 / 255.0, 135.0 / 255.0, 1.0);
    if (kinematicCouplingLines_) {
        kinematicCouplingLines_->GetProperty()->SetOpacity(0.52);
        renderer_->AddActor2D(kinematicCouplingLines_);
    }
}

void vtkScene::setConditionSymbols(const ConditionSymbols &symbols) {
    conditions_ = symbols;
    buildConditionSymbols();
}

void vtkScene::buildConditionSymbols() {
    const auto &symbols = conditions_;
    for (auto *actor : {&loadSymbols_, &loadValues_, &boundarySymbols_, &boundaryBackdrop_}) {
        if (*actor)
            renderer_->RemoveActor2D(*actor);
        *actor = nullptr;
    }
    boundaryNodes_.clear();
    boundaryGeometry_ = nullptr;
    boundaryBackdropGeometry_ = nullptr;
    boundaryView_ = {};
    loadLabels_.clear();
    shownLoadLabels_.clear();
    loadLabelData_ = nullptr;
    loadLabelView_ = {};
    if (!grid_ || symbols.empty())
        return;
    auto *nodeIds = vtkTypeInt64Array::SafeDownCast(grid_->GetPointData()->GetArray("NodeIds"));
    if (!nodeIds)
        return;
    double bounds[6];
    grid_->GetBounds(bounds);
    const double span = std::max({bounds[1] - bounds[0], bounds[3] - bounds[2], bounds[5] - bounds[4]});
    if (!std::isfinite(span) || span <= 0.0)
        return;

    double maximumForce = 0.0;
    for (const auto &entry : symbols)
        for (const double force : entry.second.forces)
            if (std::isfinite(force))
                maximumForce = std::max(maximumForce, std::abs(force));

    SymbolGeometry loads;
    std::unordered_map<double, std::size_t> forceCounts;
    for (vtkIdType index = 0; index < nodeIds->GetNumberOfTuples(); ++index) {
        const auto found = symbols.find(nodeIds->GetValue(index));
        if (found == symbols.end())
            continue;
        const auto &symbol = found->second;
        Point node;
        grid_->GetPoint(index, node.data());
        if (clipPlane_ && clipPlane_->EvaluateFunction(node.data()) < 0)
            continue;
        bool hasLoad = false;
        for (int axis = 0; axis < 3; ++axis) {
            const double force = symbol.forces[axis];
            if (std::isfinite(force) && force != 0.0) {
                const double length = std::copysign(span * 0.07 * std::max(0.28, std::abs(force) / maximumForce), force);
                loads.arrow(node, axis, length);
                loadLabels_.push_back({shifted(node, axis, -0.86 * length), force});
                ++forceCounts[force];
                hasLoad = true;
            }
        }
        if (hasLoad)
            loads.mark(node);
        unsigned int directions = 0;
        for (std::size_t dof = 0; dof < symbol.prescribed.size(); ++dof)
            if (symbol.prescribed[dof])
                directions |= 1u << dof;
        if (directions != 0)
            boundaryNodes_.push_back({node, directions});
    }
    loadSymbols_ = loads.actor(39.0 / 255.0, 107.0 / 255.0, 189.0 / 255.0);
    if (!loadLabels_.empty()) {
        for (auto &label : loadLabels_)
            label.repeated = forceCounts.at(label.force) > 1;
        loadLabelData_ = vtkSmartPointer<vtkPolyData>::New();
        vtkNew<vtkPoints> points;
        points->SetDataTypeToDouble();
        loadLabelData_->SetPoints(points);
        vtkNew<vtkStringArray> labels;
        labels->SetName("ForceLabel");
        loadLabelData_->GetPointData()->AddArray(labels);
        vtkNew<vtkDoubleArray> priorities;
        priorities->SetName("ForcePriority");
        loadLabelData_->GetPointData()->AddArray(priorities);
        loadValues_ = makeLoadLabels(loadLabelData_);
    }
    if (!boundaryNodes_.empty()) {
        boundaryGeometry_ = vtkSmartPointer<vtkPolyData>::New();
        vtkNew<vtkPolyDataMapper2D> mapper;
        mapper->SetInputData(boundaryGeometry_);
        mapper->SetScalarModeToUsePointData();
        mapper->SetColorModeToDirectScalars();
        boundarySymbols_ = vtkSmartPointer<vtkActor2D>::New();
        boundarySymbols_->SetMapper(mapper);
        boundarySymbols_->GetProperty()->SetLineWidth(1.25);
        boundarySymbols_->GetProperty()->SetDisplayLocationToForeground();
        boundarySymbols_->PickableOff();
        boundarySymbols_->SetVisibility(false);
        if (kinematicCouplingLines_) {
            boundaryBackdropGeometry_ = vtkSmartPointer<vtkPolyData>::New();
            vtkNew<vtkPolyDataMapper2D> backdropMapper;
            backdropMapper->SetInputData(boundaryBackdropGeometry_);
            backdropMapper->ScalarVisibilityOff();
            boundaryBackdrop_ = vtkSmartPointer<vtkActor2D>::New();
            boundaryBackdrop_->SetMapper(backdropMapper);
            boundaryBackdrop_->GetProperty()->SetColor(0.98, 0.99, 1.0);
            boundaryBackdrop_->GetProperty()->SetDisplayLocationToForeground();
            boundaryBackdrop_->PickableOff();
            boundaryBackdrop_->SetVisibility(false);
        }
    }
    // 耦合线已先加入渲染器，浅色衬底遮住穿过图标的线，再绘制六边形。
    for (auto *actor : {loadSymbols_.GetPointer(), boundaryBackdrop_.GetPointer(),
                        boundarySymbols_.GetPointer(), loadValues_.GetPointer()})
        if (actor)
            renderer_->AddActor2D(actor);
}

void vtkScene::setConditionVisibility(LoadDisplayMode loadMode, bool showBoundaries) {
    loadMode_ = loadMode;
    showBoundaries_ = showBoundaries;
    if (loadSymbols_)
        loadSymbols_->SetVisibility(loadMode != LoadDisplayMode::Hidden);
    if (loadValues_)
        loadValues_->SetVisibility(loadMode == LoadDisplayMode::Values);
    if (boundarySymbols_)
        boundarySymbols_->SetVisibility(showBoundaries);
    if (boundaryBackdrop_)
        boundaryBackdrop_->SetVisibility(showBoundaries);
    if (kinematicCouplingLines_)
        kinematicCouplingLines_->SetVisibility(showBoundaries);
}

void vtkScene::updateConditionOverlays() {
    const bool showValues = loadValues_ && loadValues_->GetVisibility();
    const bool showBoundaries = boundarySymbols_ && boundarySymbols_->GetVisibility();
    if ((!showValues && !showBoundaries) || !renderer_->GetRenderWindow())
        return;
    const auto *size = renderer_->GetSize();
    if (size[0] <= 0 || size[1] <= 0)
        return;
    const auto *origin = renderer_->GetOrigin();
    const OverlayView view{renderer_->GetActiveCamera()->GetMTime(), {origin[0], origin[1], size[0], size[1]}};
    if (showValues && !(loadLabelView_ == view)) {
        updateLoadLabels(size[0], size[1]);
        loadLabelView_ = view;
    }
    if (showBoundaries && !(boundaryView_ == view)) {
        updateBoundarySymbols(view.viewport);
        boundaryView_ = view;
    }
}

void vtkScene::updateLoadLabels(int width, int height) {
    constexpr double radius = 48.0;
    auto *projection = renderer_->GetActiveCamera()->GetCompositeProjectionTransformMatrix(renderer_->GetTiledAspectRatio(), 0.0, 1.0);
    std::unordered_multimap<LoadLabelCell, std::array<double, 2>, LoadLabelCellHash> occupied;
    std::vector<std::size_t> shown;
    for (std::size_t i = 0; i < loadLabels_.size(); ++i) {
        const auto &label = loadLabels_[i];
        const double world[]{label.point[0], label.point[1], label.point[2], 1.0};
        double clip[4];
        projection->MultiplyPoint(world, clip);
        if (!(clip[3] > 0.0 && clip[2] >= 0.0 && clip[2] <= clip[3] &&
              std::abs(clip[0]) <= clip[3] && std::abs(clip[1]) <= clip[3]))
            continue;

        if (label.repeated) {
            const double x = (clip[0] / clip[3] + 1.0) * width * 0.5;
            const double y = (clip[1] / clip[3] + 1.0) * height * 0.5;
            const int column = static_cast<int>(x / radius);
            const int row = static_cast<int>(y / radius);
            bool nearby = false;
            // 查相邻格，避免同值荷载仅因落在网格两侧而重复标注。
            for (int dx = -1; dx <= 1 && !nearby; ++dx) {
                for (int dy = -1; dy <= 1 && !nearby; ++dy) {
                    const auto [first, last] = occupied.equal_range({column + dx, row + dy, label.force});
                    nearby = std::any_of(first, last, [x, y](const auto &entry) {
                        const auto &point = entry.second;
                        const double horizontal = x - point[0];
                        const double vertical = y - point[1];
                        return horizontal * horizontal + vertical * vertical <= radius * radius;
                    });
                }
            }
            if (nearby)
                continue;
            occupied.emplace(LoadLabelCell{column, row, label.force}, std::array{x, y});
        }
        shown.push_back(i);
    }
    if (shown == shownLoadLabels_)
        return;

    auto *points = loadLabelData_->GetPoints();
    auto *labels = vtkStringArray::SafeDownCast(loadLabelData_->GetPointData()->GetAbstractArray("ForceLabel"));
    auto *priorities = loadLabelData_->GetPointData()->GetArray("ForcePriority");
    const auto count = static_cast<vtkIdType>(shown.size());
    points->SetNumberOfPoints(count);
    labels->SetNumberOfValues(count);
    priorities->SetNumberOfTuples(count);
    vtkIdType row = 0;
    for (const auto index : shown) {
        const auto &label = loadLabels_[index];
        char digits[std::numeric_limits<double>::max_exponent10 + 5];
        const int precision = std::trunc(label.force) == label.force ? 0 : 2;
        const auto number = std::to_chars(digits, digits + sizeof(digits), label.force, std::chars_format::fixed, precision);
        points->SetPoint(row, label.point.data());
        labels->SetValue(row, std::string(digits, number.ptr));
        priorities->SetComponent(row, 0, std::abs(label.force));
        ++row;
    }
    points->Modified();
    labels->Modified();
    priorities->Modified();
    loadLabelData_->Modified();
    shownLoadLabels_ = std::move(shown);
}

void vtkScene::updateBoundarySymbols(const std::array<int, 4> &viewport) {
    // 屏幕上固定尺寸，旋转模型时分区方向保持稳定。
    constexpr double halfSqrt3 = 0.8660254037844386;
    constexpr double radius = 9.0;
    constexpr double backdropRadius = radius + 2.0;
    constexpr std::array<std::array<double, 2>, NodalBoundary::dofCount> hex{{
        {0.0, 1.0}, {-halfSqrt3, 0.5}, {-halfSqrt3, -0.5}, {0.0, -1.0}, {halfSqrt3, -0.5}, {halfSqrt3, 0.5}}};
    // 自由度顺序为右侧从上到下 U1–U3，再到左侧从上到下 R1–R3。
    constexpr std::array<std::size_t, NodalBoundary::dofCount> sectorsByDof{5, 4, 3, 0, 1, 2};
    using Color = std::array<unsigned char, 3>;
    constexpr Color border{38, 67, 83};
    constexpr Color inactive{220, 230, 239};
    vtkNew<vtkPoints> points;
    vtkNew<vtkCellArray> outlines;
    vtkNew<vtkCellArray> polygons;
    vtkSmartPointer<vtkPoints> backdropPoints;
    vtkSmartPointer<vtkCellArray> backdropFaces;
    if (boundaryBackdropGeometry_) {
        backdropPoints = vtkSmartPointer<vtkPoints>::New();
        backdropFaces = vtkSmartPointer<vtkCellArray>::New();
    }
    vtkNew<vtkUnsignedCharArray> colors;
    colors->SetNumberOfComponents(3);

    const double visibleRadius = boundaryBackdropGeometry_ ? backdropRadius : radius;
    for (const auto &node : boundaryNodes_) {
        renderer_->SetWorldPoint(node.point[0], node.point[1], node.point[2], 1.0);
        renderer_->WorldToDisplay();
        const auto *display = renderer_->GetDisplayPoint();
        const double x = display[0] - viewport[0];
        const double y = display[1] - viewport[1];
        if (display[2] < 0.0 || display[2] > 1.0 || x < -visibleRadius || y < -visibleRadius ||
            x > viewport[2] + visibleRadius || y > viewport[3] + visibleRadius)
            continue;
        if (boundaryBackdropGeometry_) {
            backdropFaces->InsertNextCell(static_cast<int>(hex.size()));
            for (const auto &vertex : hex)
                backdropFaces->InsertCellPoint(
                    backdropPoints->InsertNextPoint(x + backdropRadius * vertex[0], y + backdropRadius * vertex[1], 0.0));
        }
        std::array<vtkIdType, 7> outline;
        for (std::size_t i = 0; i < hex.size(); ++i) {
            outline[i] = points->InsertNextPoint(x + radius * hex[i][0], y + radius * hex[i][1], 0.0);
            colors->InsertNextTypedTuple(border.data());
        }
        outline.back() = outline.front();
        outlines->InsertNextCell(outline.size(), outline.data());
        for (std::size_t i = 0; i < 3; ++i) {
            const vtkIdType divider[]{outline[i], outline[i + 3]};
            outlines->InsertNextCell(2, divider);
        }

        for (std::size_t dof = 0; dof < sectorsByDof.size(); ++dof) {
            const auto sector = sectorsByDof[dof];
            const auto &a = hex[sector];
            const auto &b = hex[(sector + 1) % hex.size()];
            const std::array centroid{(a[0] + b[0]) / 3.0, (a[1] + b[1]) / 3.0};
            const auto &color = (node.directions & (1u << dof)) != 0 ? constraintColor : inactive;
            polygons->InsertNextCell(3);
            for (const auto &vertex : {std::array{0.0, 0.0}, a, b}) {
                const double vx = 0.91 * vertex[0] + 0.09 * centroid[0];
                const double vy = 0.91 * vertex[1] + 0.09 * centroid[1];
                polygons->InsertCellPoint(points->InsertNextPoint(x + radius * vx, y + radius * vy, 0.0));
                colors->InsertNextTypedTuple(color.data());
            }
        }
    }
    boundaryGeometry_->SetPoints(points);
    boundaryGeometry_->SetLines(outlines);
    boundaryGeometry_->SetPolys(polygons);
    boundaryGeometry_->GetPointData()->SetScalars(colors);
    if (boundaryBackdropGeometry_) {
        boundaryBackdropGeometry_->SetPoints(backdropPoints);
        boundaryBackdropGeometry_->SetPolys(backdropFaces);
    }
}

bool vtkScene::setContour(const char *arrayName, const char *title, bool showLegend, const char *legendFooter) {
    if (!grid_ || !meshActor_ || !arrayName)
        return false;
    auto *mapper = vtkDataSetMapper::SafeDownCast(meshActor_->GetMapper());
    auto *array = grid_->GetPointData()->GetArray(arrayName);
    if (!mapper || !array || array->GetNumberOfComponents() != 1 || array->GetNumberOfTuples() != grid_->GetNumberOfPoints() ||
        array->GetNumberOfTuples() == 0) {
        return false;
    }
    // 每一帧以当前分量的有限值范围更新映射和色标。
    double range[2];
    array->GetFiniteRange(range);
    if (!std::isfinite(range[0]) || !std::isfinite(range[1]) || range[0] > range[1])
        return false;
    // 常量场：适当扩展范围，避免颜色控制点全部重合
    const bool constantField = range[0] == range[1];
    const double constantValue = range[0];
    if (constantField) {
        const double padding = std::max(std::abs(constantValue) * 1.0e-6, 1.0e-12);
        range[0] -= padding;
        range[1] += padding;
    }
    constexpr int colorLevels = 13;
    const double minValue = range[0];
    const double maxValue = range[1];
    const double span = maxValue - minValue;
    const double midValue = minValue + span * 0.5;
    // 2. 保留原来的蓝 -> 白 -> 红配色
    auto colors = vtkSmartPointer<vtkDiscretizableColorTransferFunction>(
        vtkDiscretizableColorTransferFunction::SafeDownCast(mapper->GetLookupTable()));
    if (!colors)
        colors = vtkSmartPointer<vtkDiscretizableColorTransferFunction>::New();
    colors->RemoveAllPoints();
    colors->SetColorSpaceToLab();
    const double colorSaturation = 1.55;
    auto addColor = [&](double t, double r, double g, double b) {
        const double peak = std::max({r, g, b});
        auto saturate = [&](double channel) { return std::clamp(peak - (peak - channel) * colorSaturation, 0.0, 1.0); };
        colors->AddRGBPoint(minValue + t * span, saturate(r), saturate(g), saturate(b));
    };
    addColor(0.00, 0.25, 0.44, 0.70);  // 柔和蓝
    addColor(0.20, 0.47, 0.66, 0.82);  // 中蓝
    addColor(0.40, 0.79, 0.87, 0.93);  // 浅蓝
    // 柔白中心保持不变
    colors->AddRGBPoint(midValue, 0.96, 0.96, 0.95);
    addColor(0.60, 0.96, 0.84, 0.79);  // 浅红
    addColor(0.80, 0.87, 0.59, 0.51);  // 中红
    addColor(1.00, 0.72, 0.32, 0.31);  // 柔和红
    colors->DiscretizeOn();
    colors->SetNumberOfValues(colorLevels);
    colors->Build();
    // 3. 使用当前选中的结果数组着色
    mapper->SetLookupTable(colors);
    mapper->UseLookupTableScalarRangeOn();
    mapper->SetScalarModeToUsePointFieldData();
    mapper->SelectColorArray(arrayName);
    mapper->InterpolateScalarsBeforeMappingOn();
    mapper->ScalarVisibilityOn();
    syncSectionColors();
    meshActor_->GetProperty()->LightingOff();
    // 4. 色标只创建一次，切换结果时复用
    if (!scalarBar_) {
        scalarBar_ = vtkSmartPointer<vtkScalarBarActor>::New();
        scalarBar_->SetOrientationToVertical();
        scalarBar_->SetBarRatio(0.25);
        scalarBar_->SetMaximumNumberOfColors(colorLevels);
        scalarBar_->SetNumberOfLabels(12);
        scalarBar_->UnconstrainedFontSizeOn();
        // 标题：Times New Roman 粗斜体
        auto *titleText = scalarBar_->GetTitleTextProperty();
        titleText->SetFontFamily(VTK_FONT_FILE);
        titleText->SetFontFile("C:/Windows/Fonts/timesbi.ttf");
        titleText->BoldOn();
        titleText->ItalicOn();
        titleText->SetFontSize(16);
        titleText->SetColor(0.0, 0.0, 0.0);
        titleText->ShadowOff();
        // 数值标签：Times New Roman 粗斜体
        auto *labelText = scalarBar_->GetLabelTextProperty();
        labelText->SetFontFamily(VTK_FONT_FILE);
        labelText->SetFontFile("C:/Windows/Fonts/timesbi.ttf");
        labelText->BoldOn();
        labelText->ItalicOn();
        labelText->SetFontSize(16);
        labelText->SetColor(0.0, 0.0, 0.0);
        labelText->ShadowOff();
        renderer_->AddActor2D(scalarBar_);

        legendFooter_ = vtkSmartPointer<vtkTextActor>::New();
        legendFooter_->SetTextScaleModeToNone();
        legendFooter_->GetPositionCoordinate()->SetCoordinateSystemToNormalizedViewport();
        auto *footerText = legendFooter_->GetTextProperty();
        footerText->ShallowCopy(labelText);
        footerText->SetJustificationToCentered();
        footerText->SetVerticalJustificationToTop();
        renderer_->AddActor2D(legendFooter_);
    }
    // 5. 每次切换结果都更新标题、颜色映射与可见性
    scalarBar_->SetTitle(title ? title : arrayName);
    scalarBar_->SetLookupTable(mapper->GetLookupTable());
    scalarBar_->SetUseCustomLabels(constantField);
    if (constantField) {
        auto *labels = scalarBar_->GetCustomLabels();
        if (!labels) {
            auto created = vtkSmartPointer<vtkDoubleArray>::New();
            created->InsertNextValue(constantValue);
            scalarBar_->SetCustomLabels(created);
        } else {
            labels->SetValue(0, constantValue);
            labels->Modified();
        }
    }
    scalarBar_->SetVisibility(showLegend);
    legendFooter_->SetInput(legendFooter ? legendFooter : "");
    legendFooter_->SetVisibility(showLegend && legendFooter && *legendFooter);
    updateLegendPosition();

    return true;
}

void vtkScene::setLegendBottomInset(double inset) {
    legendBottomInset_ = inset;
    if (scalarBar_)
        updateLegendPosition();
}

void vtkScene::updateLegendPosition() {
    constexpr double rightPadding = 0.03;
    constexpr double top = 0.75;
    constexpr double defaultBottom = 0.20;
    constexpr double footerSpace = 0.07;
    constexpr double footerGap = 0.012;
    const bool showFooter = legendFooter_->GetVisibility();
    const double bottom = showFooter ? std::max(defaultBottom, legendBottomInset_ + footerSpace) : defaultBottom;
    const int viewportWidth = renderer_->GetSize()[0];
    const int viewportHeight = renderer_->GetSize()[1];
    // 数字使用固定字号，窄视口中按像素预留色标宽度，避免科学计数法的指数被截断。
    const bool compact = viewportWidth < 850 || viewportHeight < 480;
    const int fontSize = compact ? 13 : 16;
    scalarBar_->GetTitleTextProperty()->SetFontSize(fontSize);
    scalarBar_->GetLabelTextProperty()->SetFontSize(fontSize);
    legendFooter_->GetTextProperty()->SetFontSize(fontSize);
    scalarBar_->SetNumberOfLabels(std::clamp(int((top - bottom) * viewportHeight / (fontSize + 6)), 2, 12));
    const double width = std::clamp((compact ? 94.0 : 114.0) / std::max(1, viewportWidth), 0.10, 0.48);
    double center = 1.0 - rightPadding - width * 0.5;
    if (showFooter && viewportWidth > 0) {
        double textSize[2];
        legendFooter_->GetSize(renderer_, textSize);
        const double halfTextWidth = textSize[0] / (2.0 * viewportWidth);
        center = std::min(center, std::max(width * 0.5, 1.0 - rightPadding - halfTextWidth));
    }
    scalarBar_->SetPosition(center - width * 0.5, bottom);
    scalarBar_->SetWidth(width);
    scalarBar_->SetHeight(top - bottom);
    legendFooter_->SetPosition(center, bottom - footerGap);
}

void vtkScene::clearContour() {
    if (scalarBar_)
        scalarBar_->SetVisibility(false);
    if (legendFooter_)
        legendFooter_->SetVisibility(false);
    if (!meshActor_)
        return;
    auto *mapper = vtkDataSetMapper::SafeDownCast(meshActor_->GetMapper());
    if (mapper)
        mapper->ScalarVisibilityOff();
    syncSectionColors();
    meshActor_->GetProperty()->LightingOn();
    setMeshRevealProgress(1.0);
}

void vtkScene::clear() {
    if (sectionActor_)
        renderer_->RemoveActor(sectionActor_);
    sectionActor_ = nullptr;
    clipPlane_ = nullptr;
    cutPlane_ = nullptr;
    // 1. 清除高亮
    clearHighlight();
    setConditionSymbols({});
    if (kinematicCouplingLines_) {
        renderer_->RemoveActor2D(kinematicCouplingLines_);
        kinematicCouplingLines_ = nullptr;
    }
    // 2. 移除渲染器中的所有对象
    if (meshActor_)
        renderer_->RemoveActor(meshActor_);
    if (edgeActor_)
        renderer_->RemoveActor(edgeActor_);
    if (edgeWaveActor_)
        renderer_->RemoveActor(edgeWaveActor_);
    if (scalarBar_) {
        renderer_->RemoveActor2D(scalarBar_);
        scalarBar_ = nullptr;
    }
    if (legendFooter_) {
        renderer_->RemoveActor2D(legendFooter_);
        legendFooter_ = nullptr;
    }
    // 3. 重置持有的所有指针
    meshActor_ = nullptr;
    if (grid_ && referencePoints_)
        grid_->SetPoints(referencePoints_);
    referencePoints_ = nullptr;
    grid_ = nullptr;
    edgeActor_ = nullptr;
    edgeWaveActor_ = nullptr;
}

void vtkScene::resetCamera() { renderer_->ResetCamera(); }

std::optional<MeshId> vtkScene::pickElement(int x, int y) {
    // 1. 清除原有高亮对象
    clearHighlight();
    // 2. 检查网格是否存在
    if (!grid_ || !meshActor_)
        return std::nullopt;
    // 3. 选择单元
    auto picker = vtkSmartPointer<vtkCellPicker>::New();
    picker->AddPickList(meshActor_);  // 添加场景对象到选择列表
    if (sectionActor_)
        picker->AddPickList(sectionActor_);
    picker->PickFromListOn();  // 仅从列表中选择
    if (!picker->Pick(x, y, 0.0, renderer_))  // 选择单元
        return std::nullopt;  // 未选中单元
    vtkIdType cellId = picker->GetCellId();
    auto *elementIds = vtkTypeInt64Array::SafeDownCast(grid_->GetCellData()->GetArray("ElementIds"));  // 获取单元原始id数组
    if (sectionActor_ && picker->GetActor() == sectionActor_) {
        auto *ids = vtkTypeInt64Array::SafeDownCast(picker->GetDataSet()->GetCellData()->GetArray("ElementIds"));
        if (!elementIds || !ids || cellId < 0 || cellId >= ids->GetNumberOfValues())
            return std::nullopt;
        cellId = elementIds->LookupValue(ids->GetValue(cellId));
    }
    if (!elementIds || cellId < 0 || cellId >= elementIds->GetNumberOfValues())
        return std::nullopt;
    // 4. 高亮选中的单元
    highlightCell(cellId);
    return static_cast<MeshId>(elementIds->GetValue(cellId));  // 返回选中单元的原始编号
}

std::optional<MeshId> vtkScene::pickNode(int x, int y) {
    // 1. 清除原有高亮对象
    clearHighlight();
    // 2. 检查网格是否存在
    if (!grid_ || !meshActor_)
        return std::nullopt;
    // 3. 选择节点
    auto picker = vtkSmartPointer<vtkPointPicker>::New();
    picker->AddPickList(meshActor_);
    picker->PickFromListOn();
    if (!picker->Pick(x, y, 0.0, renderer_))
        return std::nullopt;
    const vtkIdType pointId = picker->GetPointId();
    auto *nodeIds = vtkTypeInt64Array::SafeDownCast(grid_->GetPointData()->GetArray("NodeIds"));
    if (!nodeIds || pointId < 0 || pointId >= nodeIds->GetNumberOfValues())
        return std::nullopt;
    if (clipPlane_ && clipPlane_->EvaluateFunction(grid_->GetPoint(pointId)) < 0)
        return std::nullopt;
    // 4. 高亮选中的节点
    highlightNode(pointId);
    return static_cast<MeshId>(nodeIds->GetValue(pointId));
}

void vtkScene::clearHighlight() {
    highlightedNode_.reset();
    if (highlightActor_) {
        renderer_->RemoveActor(highlightActor_);  // 移除渲染器中的高亮对象
        highlightActor_ = nullptr;  // 将持有的高亮对象设为nullptr
    }
}

void vtkScene::highlightCell(vtkIdType cellId) {
    // 1. 装填提取单元对象
    auto extract = vtkSmartPointer<vtkExtractCells>::New();
    extract->SetInputData(grid_);  // 装入原始完整网格
    extract->AddCellIds(&cellId, 1);  // 添加提取对象id
    auto mapper = vtkSmartPointer<vtkDataSetMapper>::New();
    if (clipPlane_) {
        vtkNew<vtkTableBasedClipDataSet> clip;
        clip->SetInputConnection(extract->GetOutputPort());
        clip->SetClipFunction(clipPlane_);
        mapper->SetInputConnection(clip->GetOutputPort());
    } else {
        mapper->SetInputConnection(extract->GetOutputPort());
    }
    mapper->ScalarVisibilityOff();  // 不显示标量场
    // 2. 设置深度偏移, 防止深度冲突
    vtkMapper::SetResolveCoincidentTopologyToPolygonOffset();  // 启用Polygon-Offset模式
    mapper->SetRelativeCoincidentTopologyPolygonOffsetParameters(0.0, -4.0);  // 设置相对深度偏移
    // 3. 装填场景对象
    highlightActor_ = vtkSmartPointer<vtkActor>::New();
    highlightActor_->SetMapper(mapper);
    highlightActor_->GetProperty()->SetColor(1.0, 0.0, 0.0);  // rgb(255, 0, 0)
    highlightActor_->PickableOff();
    renderer_->AddActor(highlightActor_);
}

void vtkScene::highlightNode(vtkIdType pointId) {
    highlightedNode_ = pointId;
    // 1. 拿坐标
    double xyz[3];
    grid_->GetPoint(pointId, xyz);
    // 2. 在相同位置创建VTK_VERTEX对象充当marker
    auto points = vtkSmartPointer<vtkPoints>::New();
    points->SetDataTypeToDouble();
    const vtkIdType markerPointId = points->InsertNextPoint(xyz);
    auto marker = vtkSmartPointer<vtkUnstructuredGrid>::New();
    marker->SetPoints(points);
    marker->InsertNextCell(VTK_VERTEX, 1, &markerPointId);
    // 3. 装填映射器
    auto mapper = vtkSmartPointer<vtkDataSetMapper>::New();
    mapper->SetInputData(marker);
    mapper->ScalarVisibilityOff();
    vtkMapper::SetResolveCoincidentTopologyToPolygonOffset();
    mapper->SetRelativeCoincidentTopologyPointOffsetParameter(-4.0);
    // 4. 装填场景对象
    highlightActor_ = vtkSmartPointer<vtkActor>::New();
    highlightActor_->SetMapper(mapper);
    highlightActor_->GetProperty()->SetColor(1.0, 0.0, 0.0);  // rgb(255, 0, 0)
    highlightActor_->GetProperty()->SetPointSize(10.0);  // 点大小
    highlightActor_->PickableOff();
    renderer_->AddActor(highlightActor_);
}

void vtkScene::setMeshRevealProgress(double progress) {
    if (!meshActor_)
        return;
    const double t = std::clamp(progress, 0.0, 1.0);
    double startColor[3] = {255 / 255.0, 255 / 255.0, 255.0 / 255.0};  // rgb(255, 255, 255) 起始颜色
    double surfColor[3] = {17 / 255.0, 128 / 255.0, 134 / 255.0};  // rgb(17, 128, 134)网格目标颜色
    double edgeColor[3] = {0.0 / 255.0, 0.0 / 255.0, 0.0 / 255.0};  // rgb(0, 0, 0)边线目标颜色
    double surface[3];
    double edge[3];
    // 1. 计算当前进度下的表面颜色和边线颜色
    for (int i = 0; i < 3; ++i) {
        surface[i] = startColor[i] + t * (surfColor[i] - startColor[i]);
        edge[i] = startColor[i] + t * (edgeColor[i] - startColor[i]);
    }
    // 2. 设置网格属性
    meshActor_->GetProperty()->SetOpacity(1.0);  // 不透明
    meshActor_->GetProperty()->SetColor(surface);  // 表面颜色
    meshActor_->GetProperty()->SetEdgeColor(edge);  // 边线颜色
    meshActor_->GetProperty()->SetAmbient(1.0 - 0.60 * t);  // 环境光系数
    meshActor_->GetProperty()->SetDiffuse(0.60 * t);  // 漫反射系数
    meshActor_->GetProperty()->SetSpecular(0.12 * t);  // 镜面反射系数
    meshActor_->GetProperty()->SetSpecularPower(24.0);  // 镜面高光集中程度
    if (edgeActor_)
        edgeActor_->GetProperty()->SetColor(edge);
}

void vtkScene::buildMeshEdges() {
    // 1. 提取所有边线
    auto extract = vtkSmartPointer<vtkExtractEdges>::New();
    // 边线拓扑只提取一次，保留原始节点编号，切换振型或时间帧时直接更换坐标。
    extract->UseAllPointsOn();
    extract->SetInputData(grid_);
    extract->Update();
    auto *edges = extract->GetOutput();
    if (edges->GetNumberOfPoints() == 0 || edges->GetNumberOfLines() == 0)
        return;
    auto mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
    mapper->SetInputData(edges);
    mapper->ScalarVisibilityOff();
    vtkMapper::SetResolveCoincidentTopologyToPolygonOffset();
    mapper->SetRelativeCoincidentTopologyLineOffsetParameters(0.0, -1.0);
    edgeActor_ = vtkSmartPointer<vtkActor>::New();
    edgeActor_->SetMapper(mapper);
    edgeActor_->GetProperty()->SetColor(0.0, 0.0, 0.0);
    edgeActor_->GetProperty()->SetLineWidth(1.5);
    edgeActor_->GetProperty()->LightingOff();
    edgeActor_->PickableOff();
    renderer_->AddActor(edgeActor_);
}

void vtkScene::buildEdgeWave(vtkPolyData *edges) {
    const auto count = edges->GetNumberOfPoints();
    // 2. 构建邻接表
    using Neighbor = std::pair<vtkIdType, double>;  // 相邻点id和距离
    std::vector<std::vector<Neighbor>> adjacency(static_cast<std::size_t>(count));  // 邻接表
    auto *lines = edges->GetLines();  // 获取线单元集合
    vtkIdType size = 0;
    const vtkIdType *ids = nullptr;
    lines->InitTraversal();
    while (lines->GetNextCell(size, ids)) {  // 遍历所有线单元
        for (vtkIdType i = 1; i < size; ++i) {  // 遍历线单元中的所有点
            double a[3], b[3];
            edges->GetPoint(ids[i - 1], a);  // 根据点编号读取两个端点坐标
            edges->GetPoint(ids[i], b);
            const double length = std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);  // 计算两个端点之间的距离
            adjacency[ids[i - 1]].emplace_back(ids[i], length);  // 记录a->b
            adjacency[ids[i]].emplace_back(ids[i - 1], length);  // 记录b->a
        }
    }
    // 3. 计算每个点到所在部件波源的最短边线路径距离
    std::vector<double> distance(static_cast<std::size_t>(count), std::numeric_limits<double>::infinity());
    using Visit = std::pair<double, vtkIdType>;  // 到波源的距离, 点编号
    std::priority_queue<Visit, std::vector<Visit>, std::greater<Visit>> pending;
    for (vtkIdType source = 0; source < count; ++source) {  // 每个部件选自己第一个点作为波源
        if (std::isfinite(distance[source]))
            continue;
        distance[source] = 0.0;
        pending.emplace(0.0, source);
        while (!pending.empty()) {
            const auto [currentDistance, point] = pending.top();
            pending.pop();
            if (currentDistance > distance[point])
                continue;
            for (const auto &[next, length] : adjacency[point]) {
                const double candidate = currentDistance + length;
                if (candidate < distance[next]) {
                    distance[next] = candidate;
                    pending.emplace(candidate, next);
                }
            }
        }
    }
    const double maxDistance = *std::max_element(distance.begin(), distance.end());
    const int segments = static_cast<int>(std::clamp<vtkIdType>(200000 / edges->GetNumberOfLines(), 2, 24));
    auto wavePoints = vtkSmartPointer<vtkPoints>::New();
    wavePoints->SetDataTypeToDouble();
    auto waveLines = vtkSmartPointer<vtkCellArray>::New();
    auto waveDistances = vtkSmartPointer<vtkDoubleArray>::New();
    waveDistances->SetName("EdgeWaveDistance");
    auto waveCenters = vtkSmartPointer<vtkDoubleArray>::New();
    waveCenters->SetName("EdgeWaveCenter");
    waveCenters->SetNumberOfComponents(3);
    lines->InitTraversal();
    while (lines->GetNextCell(size, ids)) {
        for (vtkIdType i = 1; i < size; ++i) {
            double a[3], b[3];
            edges->GetPoint(ids[i - 1], a);
            edges->GetPoint(ids[i], b);
            const double length = std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
            if (length <= 0.0)
                continue;
            waveLines->InsertNextCell(segments + 1);
            for (int step = 0; step <= segments; ++step) {
                const double t = static_cast<double>(step) / segments;
                const vtkIdType point =
                    wavePoints->InsertNextPoint(a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]), a[2] + t * (b[2] - a[2]));
                waveLines->InsertCellPoint(point);
                const double travel = std::min(distance[ids[i - 1]] + t * length, distance[ids[i]] + (1.0 - t) * length);
                waveDistances->InsertNextValue(maxDistance > 0.0 ? travel / maxDistance : 0.0);
                waveCenters->InsertNextTuple3(a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]), a[2] + t * (b[2] - a[2]));
            }
        }
    }
    double bounds[6];
    grid_->GetBounds(bounds);
    const double diagonal = std::hypot(bounds[1] - bounds[0], bounds[3] - bounds[2], bounds[5] - bounds[4]);
    auto wave = vtkSmartPointer<vtkPolyData>::New();
    wave->SetPoints(wavePoints);
    wave->SetLines(waveLines);
    wave->GetPointData()->AddArray(waveDistances);
    wave->GetPointData()->AddArray(waveCenters);
    auto tube = vtkSmartPointer<vtkTubeFilter>::New();
    tube->SetInputData(wave);
    tube->SetRadius(diagonal * 0.00165);  // 波纹线条本身的粗细
    tube->SetVaryRadiusToVaryRadiusOff();
    tube->SetNumberOfSides(8);
    tube->CappingOn();
    auto waveMapper = vtkSmartPointer<vtkPolyDataMapper>::New();
    tube->Update();
    waveMapper->SetInputData(tube->GetOutput());
    waveMapper->ScalarVisibilityOff();
    waveMapper->SetVBOShiftScaleMethod(vtkPolyDataMapper::DISABLE_SHIFT_SCALE);
    waveMapper->MapDataArrayToVertexAttribute("waveCenterMC", "EdgeWaveCenter", vtkDataObject::FIELD_ASSOCIATION_POINTS, -1);
    waveMapper->MapDataArrayToVertexAttribute("waveDistanceMC", "EdgeWaveDistance", vtkDataObject::FIELD_ASSOCIATION_POINTS, -1);
    edgeWaveActor_ = vtkSmartPointer<vtkActor>::New();
    edgeWaveActor_->SetMapper(waveMapper);
    if (clipPlane_)
        waveMapper->AddClippingPlane(clipPlane_);
    edgeWaveActor_->GetProperty()->SetColor(0.0, 0.0, 0.0);
    edgeWaveActor_->GetProperty()->LightingOff();
    auto *shader = edgeWaveActor_->GetShaderProperty();
    shader->GetVertexCustomUniforms()->SetUniformf("wavePhase", 0.0f);
    shader->GetVertexCustomUniforms()->SetUniformf("waveStrength", 0.0f);
    shader->AddVertexShaderReplacement("//VTK::PositionVC::Dec", true,
                                       "//VTK::PositionVC::Dec\n"
                                       "in vec3 waveCenterMC;\n"
                                       "in float waveDistanceMC;\n",
                                       false);
    shader->AddVertexShaderReplacement("//VTK::PositionVC::Impl", true,
                                       "float crest = 0.5 + 0.5 * cos(6.28318530718 * (2.0 * waveDistanceMC - wavePhase));\n"
                                       "float sharpness = 0.5; // 越小波峰越宽\n"
                                       "float radiusScale = waveStrength * (0.003 + 0.997 * pow(crest, sharpness));\n"
                                       "vec4 waveVertexMC = vec4(waveCenterMC + (vertexMC.xyz - waveCenterMC) * radiusScale, "
                                       "1.0);\n"
                                       "#define vertexMC waveVertexMC\n"
                                       "//VTK::PositionVC::Impl\n"
                                       "#undef vertexMC\n",
                                       false);
    edgeWaveActor_->PickableOff();  // 禁止此装饰性波纹参与拾取
    renderer_->AddActor(edgeWaveActor_);
}

bool vtkScene::setEdgeWaveVisible(bool visible) {
    if (visible && !edgeWaveActor_ && edgeActor_) {
        auto *mapper = vtkPolyDataMapper::SafeDownCast(edgeActor_->GetMapper());
        buildEdgeWave(mapper->GetInput());
    }
    if (!edgeWaveActor_)
        return false;
    edgeWaveActor_->SetVisibility(visible);
    return visible;
}

void vtkScene::setEdgeWavePhase(double phase, double strength) {
    if (!edgeWaveActor_)
        return;
    edgeWaveActor_->GetShaderProperty()->GetVertexCustomUniforms()->SetUniformf("wavePhase", static_cast<float>(phase));
    edgeWaveActor_->GetShaderProperty()->GetVertexCustomUniforms()->SetUniformf("waveStrength",
                                                                                static_cast<float>(std::clamp(strength, 0.0, 1.0)));
}
