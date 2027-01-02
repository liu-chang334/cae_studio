#include "PartViewport.h"
#include "Part.h"

#include <QApplication>
#include <QMouseEvent>

#include <vtkActor.h>
#include <vtkAxesActor.h>
#include <vtkCamera.h>
#include <vtkCaptionActor2D.h>
#include <vtkCellArray.h>
#include <vtkCellPicker.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkLightKit.h>
#include <vtkNew.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkPolyDataNormals.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkTextProperty.h>

#include <algorithm>

namespace {
vtkSmartPointer<vtkActor> makeActor(vtkPolyData *data) {
    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputData(data);
    auto actor = vtkSmartPointer<vtkActor>::New();
    actor->SetMapper(mapper);
    return actor;
}
}  // namespace

PartViewport::PartViewport(QWidget *parent)
    : QVTKOpenGLNativeWidget(parent), renderer_(vtkSmartPointer<vtkRenderer>::New()),
      axes_(vtkSmartPointer<vtkOrientationMarkerWidget>::New()) {
    vtkNew<vtkGenericOpenGLRenderWindow> window;
    setRenderWindow(window);
    window->AddRenderer(renderer_);
    renderer_->SetBackground(1, 1, 1);
    vtkNew<vtkLightKit> lighting;
    lighting->SetKeyLightIntensity(0.84);
    lighting->SetKeyLightAngle(42, -25);
    lighting->AddLightsToRenderer(renderer_);
    renderer_->GetActiveCamera()->ParallelProjectionOn();
    vtkNew<vtkAxesActor> axes;
    for (auto *label : {axes->GetXAxisCaptionActor2D(), axes->GetYAxisCaptionActor2D(), axes->GetZAxisCaptionActor2D()}) {
        label->GetCaptionTextProperty()->SetColor(.14, .20, .26);
        label->GetCaptionTextProperty()->ShadowOff();
    }
    axes_->SetOrientationMarker(axes);
    axes_->SetInteractor(interactor());
    axes_->SetCurrentRenderer(renderer_);
    axes_->SetViewport(0.01, 0.02, 0.16, 0.21);
    axes_->SetEnabled(1);
    axes_->InteractiveOff();
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    orient(0);
}

PartViewport::~PartViewport() {
    axes_->SetEnabled(0);
    axes_->SetInteractor(nullptr);
}

void PartViewport::showSolid(const cad::Solid *solid) {
    renderer_->RemoveAllViewProps();
    faces_.clear();
    edges_ = nullptr;
    selected_ = hover_ = -1;
    query_.clear();
    if (!solid) {
        renderWindow()->Render();
        return;
    }
    // 每个曲面各自生成法线，保留真实棱线，点击任一三角形即可高亮整面。
    for (const auto &face : solid->faces) {
        vtkNew<vtkPoints> points;
        points->SetDataTypeToDouble();
        for (auto xyz : face.points)
            points->InsertNextPoint(xyz.data());
        vtkNew<vtkCellArray> cells;
        for (const auto &triangle : face.triangles) {
            const vtkIdType ids[]{triangle[0], triangle[1], triangle[2]};
            cells->InsertNextCell(3, ids);
        }
        vtkNew<vtkPolyData> data;
        data->SetPoints(points);
        data->SetPolys(cells);
        vtkNew<vtkPolyDataNormals> normals;
        normals->SetInputData(data);
        normals->SplittingOff();
        normals->ConsistencyOff();
        normals->Update();
        auto actor = makeActor(normals->GetOutput());
        actor->GetProperty()->SetColor(0.68, 0.81, 0.91);
        actor->GetProperty()->SetAmbient(0.25);
        actor->GetProperty()->SetDiffuse(0.78);
        actor->GetProperty()->SetSpecular(0.22);
        actor->GetProperty()->SetSpecularPower(30);
        renderer_->AddActor(actor);
        faces_.push_back(actor);
    }
    vtkNew<vtkPoints> points;
    points->SetDataTypeToDouble();
    vtkNew<vtkCellArray> lines;
    for (const auto &edge : solid->edges) {
        lines->InsertNextCell(static_cast<int>(edge.size()));
        for (auto point : edge)
            lines->InsertCellPoint(points->InsertNextPoint(point.data()));
    }
    vtkNew<vtkPolyData> wire;
    wire->SetPoints(points);
    wire->SetLines(lines);
    edges_ = makeActor(wire);
    edges_->PickableOff();
    edges_->GetProperty()->LightingOff();
    edges_->GetProperty()->SetLineWidth(1.6f);
    renderer_->AddActor(edges_);
    fit();
    setStyle(style_);
}

void PartViewport::setStyle(int index) {
    style_ = index;
    for (auto &actor : faces_) {
        actor->GetProperty()->SetRepresentation(index == 2 ? VTK_WIREFRAME : VTK_SURFACE);
        actor->GetProperty()->SetOpacity(index == 2 ? 0.38 : 1.0);
    }
    if (edges_) {
        edges_->SetVisibility(index != 1);
        if (index == 2)
            edges_->GetProperty()->SetColor(0.18, 0.32, 0.52);
        else
            edges_->GetProperty()->SetColor(0.045, 0.09, 0.14);
    }
    renderWindow()->Render();
}

void PartViewport::fit() {
    if (faces_.empty())
        return;
    renderer_->ResetCamera();
    auto *camera = renderer_->GetActiveCamera();
    camera->SetParallelScale(camera->GetParallelScale() / aspectFit_ * 1.08);
    renderer_->ResetCameraClippingRange();
    renderWindow()->Render();
}

void PartViewport::orient(int direction) {
    auto *camera = renderer_->GetActiveCamera();
    camera->SetFocalPoint(0, 0, 0);
    camera->SetViewUp(0, 0, 1);
    switch (direction) {
    case 1:
        camera->SetPosition(0, -1, 0);
        break;
    case 2:
        camera->SetPosition(0, 0, 1);
        camera->SetViewUp(0, 1, 0);
        break;
    case 5:
        camera->SetPosition(0, 1, 0);
        break;
    case 6:
        camera->SetPosition(0, 0, -1);
        camera->SetViewUp(0, 1, 0);
        break;
    case 4:
        camera->SetPosition(-1, 0, 0);
        break;
    case 3:
        camera->SetPosition(1, 0, 0);
        break;
    default:
        camera->SetPosition(1, -1.45, 1);
        break;
    }
    camera->OrthogonalizeViewUp();
    fit();
    if (isVisible() && faces_.empty())
        renderWindow()->Render();
}

void PartViewport::resizeEvent(QResizeEvent *event) {
    QVTKOpenGLNativeWidget::resizeEvent(event);
    const double fit = std::min(1.0, double(std::max(1, width())) / std::max(1, height()));
    auto *camera = renderer_->GetActiveCamera();
    camera->SetParallelScale(camera->GetParallelScale() * aspectFit_ / fit);
    aspectFit_ = fit;
}

void PartViewport::repaintFaces() {
    for (int i = 0; i < int(faces_.size()); ++i) {
        auto *prop = faces_[i]->GetProperty();
        if (i == selected_ || query_.contains(i) || (body_ && selected_ >= 0))
            prop->SetColor(1., .60, .08);
        else if (i == hover_ || (body_ && hover_ >= 0))
            prop->SetColor(.20, .88, .76);
        else
            prop->SetColor(.68, .81, .91);
    }
    renderWindow()->Render();
}
void PartViewport::selectFaces(QSet<int> faces) {
    query_ = std::move(faces);
    selected_ = query_.isEmpty() ? -1 : *query_.begin();
    repaintFaces();
    emit faceSelected(selected_);
}
void PartViewport::selectFace(int index) {
    query_.clear();
    selected_ = index >= 0 && index < int(faces_.size()) ? index : -1;
    repaintFaces();
    emit faceSelected(selected_);
}
void PartViewport::setSelecting(bool active, bool body) {
    selecting_ = active;
    body_ = active && body;
    hover_ = -1;
    repaintFaces();
}
void PartViewport::leaveEvent(QEvent *event) {
    if (hover_ != -1) {
        hover_ = -1;
        repaintFaces();
    }
    QVTKOpenGLNativeWidget::leaveEvent(event);
}
int PartViewport::hit(QMouseEvent *event) {
    vtkNew<vtkCellPicker> picker;
    picker->SetTolerance(0.0005);
    const double scale = effectiveDevicePixelRatio();
    picker->Pick(event->position().x() * scale, renderWindow()->GetSize()[1] - 1 - event->position().y() * scale, 0, renderer_);
    const auto hit = std::find_if(faces_.begin(), faces_.end(), [&](const auto &a) { return a.GetPointer() == picker->GetActor(); });
    return hit == faces_.end() ? -1 : int(hit - faces_.begin());
}
void PartViewport::mousePressEvent(QMouseEvent *event) {
    press_ = event->position().toPoint();
    click_ = true;
    if (selecting_ && event->button() == Qt::RightButton)
        return;
    QVTKOpenGLNativeWidget::mousePressEvent(event);
}
void PartViewport::mouseMoveEvent(QMouseEvent *event) {
    if ((event->position().toPoint() - press_).manhattanLength() >= QApplication::startDragDistance())
        click_ = false;
    if (!event->buttons() && !faces_.empty()) {
        int next = hit(event);
        if (hover_ != next) {
            hover_ = next;
            repaintFaces();
        }
    }
    QVTKOpenGLNativeWidget::mouseMoveEvent(event);
}
void PartViewport::mouseReleaseEvent(QMouseEvent *event) {
    if (!(selecting_ && event->button() == Qt::RightButton))
        QVTKOpenGLNativeWidget::mouseReleaseEvent(event);
    if (!click_ || (event->position().toPoint() - press_).manhattanLength() >= QApplication::startDragDistance())
        return;
    click_ = false;
    if (selecting_ && event->button() == Qt::MiddleButton) {
        emit confirmPick();
        return;
    }
    if (selecting_ && event->button() == Qt::RightButton) {
        emit contextPick(event->globalPosition().toPoint());
        return;
    }
    if (event->button() != Qt::LeftButton || faces_.empty())
        return;
    int index = hit(event);
    if (!body_ && index >= 0 && (event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier))) {
        if (selected_ >= 0)
            query_.insert(selected_);
        if (event->modifiers() & Qt::ControlModifier)
            query_.remove(index);
        else
            query_.insert(index);
        selected_ = query_.isEmpty() ? -1 : query_.contains(index) ? index : *query_.begin();
        repaintFaces();
        emit faceSelected(selected_);
        return;
    }
    selectFace(index);
}

void PartViewport::keyPressEvent(QKeyEvent *event) {
    if (selecting_ && event->key() == Qt::Key_Escape) {
        emit cancelPick();
        return;
    }
    if (selecting_ && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
        emit confirmPick();
        return;
    }
    QVTKOpenGLNativeWidget::keyPressEvent(event);
}
