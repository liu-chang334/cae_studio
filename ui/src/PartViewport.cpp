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
    renderer_->GradientBackgroundOn();
    renderer_->SetBackground(0.36, 0.48, 0.63);
    renderer_->SetBackground2(0.095, 0.16, 0.285);
    vtkNew<vtkLightKit> lighting;
    lighting->SetKeyLightIntensity(0.84);
    lighting->SetKeyLightAngle(42, -25);
    lighting->AddLightsToRenderer(renderer_);
    renderer_->GetActiveCamera()->ParallelProjectionOn();
    vtkNew<vtkAxesActor> axes;
    for (auto *label : {axes->GetXAxisCaptionActor2D(), axes->GetYAxisCaptionActor2D(), axes->GetZAxisCaptionActor2D()}) {
        label->GetCaptionTextProperty()->SetColor(1., 1., 1.);
        label->GetCaptionTextProperty()->ShadowOff();
    }
    axes_->SetOrientationMarker(axes);
    axes_->SetInteractor(interactor());
    axes_->SetCurrentRenderer(renderer_);
    axes_->SetViewport(0.01, 0.02, 0.16, 0.21);
    axes_->SetEnabled(1);
    axes_->InteractiveOff();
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
    selected_ = -1;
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
            edges_->GetProperty()->SetColor(0.86, 0.94, 1.0);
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

void PartViewport::selectFace(int index) {
    if (selected_ >= 0)
        faces_[selected_]->GetProperty()->SetColor(0.68, 0.81, 0.91);
    selected_ = index >= 0 && index < int(faces_.size()) ? index : -1;
    if (selected_ >= 0)
        faces_[selected_]->GetProperty()->SetColor(1.0, 0.64, 0.12);
    renderWindow()->Render();
    emit faceSelected(selected_);
}

void PartViewport::mousePressEvent(QMouseEvent *event) {
    press_ = event->position().toPoint();
    click_ = event->button() == Qt::LeftButton;
    QVTKOpenGLNativeWidget::mousePressEvent(event);
}

void PartViewport::mouseMoveEvent(QMouseEvent *event) {
    if ((event->position().toPoint() - press_).manhattanLength() >= QApplication::startDragDistance())
        click_ = false;
    QVTKOpenGLNativeWidget::mouseMoveEvent(event);
}

void PartViewport::mouseReleaseEvent(QMouseEvent *event) {
    QVTKOpenGLNativeWidget::mouseReleaseEvent(event);
    if (!click_ || event->button() != Qt::LeftButton || faces_.empty())
        return;
    click_ = false;
    vtkNew<vtkCellPicker> picker;
    picker->SetTolerance(0.0005);
    const double scale = effectiveDevicePixelRatio();
    picker->Pick(event->position().x() * scale, renderWindow()->GetSize()[1] - 1 - event->position().y() * scale, 0, renderer_);
    const auto hit = std::find_if(faces_.begin(), faces_.end(), [&](const auto &a) { return a.GetPointer() == picker->GetActor(); });
    selectFace(hit == faces_.end() ? -1 : int(hit - faces_.begin()));
}
