#include "MeshViewport.h"
#include "vtkScene.h"

#include <algorithm>

#include <QApplication>
#include <QMouseEvent>
#include <QTimer>
#include <QVariantAnimation.h>

#include <vtkAxesActor.h>
#include <vtkCamera.h>
#include <vtkCaptionActor2D.h>
#include <vtkCommand.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkPointData.h>
#include <vtkRenderer.h>
#include <vtkTextProperty.h>
#include <vtkUnstructuredGrid.h>

MeshViewport::MeshViewport(QWidget *parent) : QVTKOpenGLNativeWidget(parent), scene_(new vtkScene()) {
    auto window = vtkSmartPointer<vtkGenericOpenGLRenderWindow>::New();
    setRenderWindow(window);
    window->AddRenderer(scene_->renderer());
    cameraObserver_ =
        scene_->renderer()->GetActiveCamera()->AddObserver(vtkCommand::ModifiedEvent, this, &MeshViewport::queueCameraChange);
    // 添加坐标轴
    auto axes = vtkSmartPointer<vtkAxesActor>::New();
    // 获取三个轴标签的文字属性
    auto *xText = axes->GetXAxisCaptionActor2D()->GetCaptionTextProperty();
    auto *yText = axes->GetYAxisCaptionActor2D()->GetCaptionTextProperty();
    auto *zText = axes->GetZAxisCaptionActor2D()->GetCaptionTextProperty();
    xText->SetColor(0.0, 0.0, 0.0);
    yText->SetColor(0.0, 0.0, 0.0);
    zText->SetColor(0.0, 0.0, 0.0);
    xText->ShadowOff();
    yText->ShadowOff();
    zText->ShadowOff();
    orientationWidget_ = vtkSmartPointer<vtkOrientationMarkerWidget>::New();
    orientationWidget_->SetOrientationMarker(axes);
    orientationWidget_->SetInteractor(interactor());
    orientationWidget_->SetCurrentRenderer(scene_->renderer());
    // 分析步选择框下方显示坐标标记。
    orientationWidget_->SetViewport(0.84, 0.72, 1.00, 0.89);
    orientationWidget_->SetEnabled(1);
    orientationWidget_->InteractiveOff();
    // 导入动画配置
    importAnimation_ = new QVariantAnimation(this);
    importAnimation_->setDuration(1800);  // 动画持续时间, ms
    importAnimation_->setStartValue(0.0);  // 动画起始值
    importAnimation_->setEndValue(1.0);  // 动画结束值
    importAnimation_->setEasingCurve(QEasingCurve::InOutCubic);  // 动画曲线
    connect(importAnimation_, &QVariantAnimation::valueChanged, this,
            &MeshViewport::updateImportProgress);  // 连接导入动画进度更新信号
    // 边线传播动画，相位匀速推进并无缝循环
    edgeAnimation_ = new QVariantAnimation(this);
    edgeAnimation_->setDuration(6000);
    edgeAnimation_->setStartValue(0.0);
    edgeAnimation_->setEndValue(1.0);
    edgeAnimation_->setLoopCount(-1);  // 无限循环
    edgeAnimation_->setEasingCurve(QEasingCurve::Linear);
    connect(edgeAnimation_, &QVariantAnimation::valueChanged, this,
            &MeshViewport::updateEdgeProgress);  // 连接边线传播动画更新信号
    connect(importAnimation_, &QVariantAnimation::finished, this, &MeshViewport::refreshEdgeWave);
}

MeshViewport::~MeshViewport() {
    scene_->renderer()->GetActiveCamera()->RemoveObserver(cameraObserver_);
    edgeAnimation_->stop();
    importAnimation_->stop();
    orientationWidget_->SetEnabled(0);
    orientationWidget_->SetInteractor(nullptr);
    orientationWidget_ = nullptr;
    delete scene_;
}

void MeshViewport::setMesh(vtkUnstructuredGrid *grid, bool animateImport, bool resetView) {
    if (!grid)
        return;

    edgeAnimation_->stop();
    importAnimation_->stop();

    // 几何变形会替换点集。各视口独立持有网格容器，共享拓扑和原始数据数组。
    sourceGrid_ = grid;
    displayGrid_ = vtkSmartPointer<vtkUnstructuredGrid>::New();
    displayGrid_->ShallowCopy(grid);
    scene_->setMesh(displayGrid_, resetView);
    if (resetView)
        adjustCamera(std::min(1.0, double(width()) / std::max(1, height())));
    if (section_)
        scene_->setSectionPlane(section_);

    if (animateImport) {
        scene_->setMeshRevealProgress(0.0);
        importAnimation_->start();
    }
    refreshEdgeWave();
}

// 与随后更新的云图共用一次渲染。
bool MeshViewport::setDeformation(double scale) {
    if (!displayGrid_)
        return false;
    // 切换分析步或帧时，结果数组可能被替换或移除。
    displayGrid_->GetPointData()->ShallowCopy(sourceGrid_->GetPointData());
    return scene_->setDeformation(scale);
}

void MeshViewport::queueCameraChange() {
    // VTK 在一次旋转中会多次修改相机。等交互完成本次更新后再渲染其他窗口。
    if (copyingCamera_ || cameraChangePending_)
        return;
    cameraChangePending_ = true;
    QTimer::singleShot(0, this, [this] {
        cameraChangePending_ = false;
        emit cameraChanged();
    });
}

void MeshViewport::copyCameraFrom(MeshViewport *source) {
    copyingCamera_ = true;
    auto *renderer = scene_->renderer();
    renderer->GetActiveCamera()->DeepCopy(source->scene_->renderer()->GetActiveCamera());
    renderer->ResetCameraClippingRange();
    copyingCamera_ = false;
    renderWindow()->Render();
}

void MeshViewport::faceSection() {
    scene_->faceSection();
    adjustCamera(std::min(1.0, double(width()) / std::max(1, height())));
    renderWindow()->Render();
}

void MeshViewport::setSectionPlane(const std::optional<SectionPlane> &section) {
    if (scene_->setSectionPlane(section)) {
        section_ = section;
        renderWindow()->Render();
    }
}

bool MeshViewport::setContour(const char *arrayName, const char *title, bool showLegend, const char *legendFooter) {
    if (importAnimation_->state() == QAbstractAnimation::Running) {
        importAnimation_->stop();
        scene_->setMeshRevealProgress(1.0);
    }
    const bool success = scene_->setContour(arrayName, title, showLegend, legendFooter);

    refreshEdgeWave();
    return success;
}

void MeshViewport::setConditionSymbols(const ConditionSymbols &symbols, LoadDisplayMode loadMode, bool showBoundaries) {
    scene_->setConditionSymbols(symbols);
    setConditionVisibility(loadMode, showBoundaries);
}

void MeshViewport::setConditionVisibility(LoadDisplayMode loadMode, bool showBoundaries) {
    scene_->setConditionVisibility(loadMode, showBoundaries);
    renderWindow()->Render();
}

void MeshViewport::layoutScene(const QRect &area, bool reserveLegend, double bottomInset) {
    const double w = std::max(1, area.width());
    const double h = std::max(1, area.height());
    const double inset = reserveLegend ? std::min(0.36, 110.0 / w) : 0.0;
    const bool changed = area.size() != size() || inset != horizontalInset_;
    setGeometry(area);
    scene_->setLegendBottomInset(bottomInset);
    if (!changed)
        return;

    // 保留用户的旋转、平移和相对缩放。在分屏后按较短边取景，给右侧色标留出空间。
    const double previousFit = fit_;
    horizontalInset_ = inset;
    fit_ = std::min(1.0, w * (1.0 - inset) / h);
    if (displayGrid_) {
        adjustCamera(previousFit);
        renderWindow()->Render();
    }
}

void MeshViewport::adjustCamera(double previousFit) {
    auto *renderer = scene_->renderer();
    auto *camera = renderer->GetActiveCamera();
    camera->SetWindowCenter(horizontalInset_, 0.0);
    if (previousFit != fit_) {
        camera->Dolly(fit_ / previousFit);
        camera->SetParallelScale(camera->GetParallelScale() * previousFit / fit_);
        renderer->ResetCameraClippingRange();
    }
}

void MeshViewport::clearContour() {
    importAnimation_->stop();
    scene_->clearContour();
    refreshEdgeWave();
}

void MeshViewport::setEdgeWaveEnabled(bool enabled) {
    edgeWaveEnabled_ = enabled;
    refreshEdgeWave();
}

void MeshViewport::refreshEdgeWave() {
    const bool visible = edgeWaveEnabled_ && importAnimation_->state() != QAbstractAnimation::Running;
    if (scene_->setEdgeWaveVisible(visible)) {
        if (edgeAnimation_->state() != QAbstractAnimation::Running) {
            scene_->setEdgeWavePhase(0.0, 0.0);
            edgeAnimation_->start();
        }
    } else {
        edgeAnimation_->stop();
    }
    renderWindow()->Render();
}

void MeshViewport::clear() {
    section_.reset();
    edgeAnimation_->stop();  // 停止边线传播动画
    importAnimation_->stop();  // 停止导入动画
    scene_->clear();  // 清除场景
    displayGrid_ = nullptr;
    sourceGrid_ = nullptr;
    renderWindow()->Render();  // 刷新场景
}

void MeshViewport::resetCamera() {
    scene_->resetCamera();  // 重置相机
    adjustCamera(std::min(1.0, double(width()) / std::max(1, height())));
    renderWindow()->Render();  // 刷新场景
}

void MeshViewport::mousePressEvent(QMouseEvent *event) {
    if (importAnimation_->state() == QAbstractAnimation::Running) {
        importAnimation_->stop();
        scene_->setMeshRevealProgress(1.0);
        refreshEdgeWave();
    }
    if (event->button() == Qt::LeftButton) {
        pressPosition_ = event->position().toPoint();
        clickCandidate_ = true;
    }
    QVTKOpenGLNativeWidget::mousePressEvent(event);
}

void MeshViewport::mouseMoveEvent(QMouseEvent *event) {
    if (clickCandidate_) {
        const QPoint delta = event->position().toPoint() - pressPosition_;
        if (delta.manhattanLength() >= QApplication::startDragDistance())
            clickCandidate_ = false;
    }
    QVTKOpenGLNativeWidget::mouseMoveEvent(event);
}

void MeshViewport::mouseReleaseEvent(QMouseEvent *event) {
    QVTKOpenGLNativeWidget::mouseReleaseEvent(event);
    if (event->button() != Qt::LeftButton)
        return;
    const QPoint delta = event->position().toPoint() - pressPosition_;
    const bool isClick = clickCandidate_ && delta.manhattanLength() < QApplication::startDragDistance();
    clickCandidate_ = false;
    if (!isClick)
        return;
    const double scale = effectiveDevicePixelRatio();
    const int x = qRound(event->position().x() * scale);
    const int yFromTop = qRound(event->position().y() * scale);
    const int height = renderWindow()->GetSize()[1];
    const int y = height - 1 - yFromTop;
    if (nodePickingEnabled_) {
        const auto nodeId = scene_->pickNode(x, y);
        renderWindow()->Render();
        if (nodeId)
            emit nodePicked(*nodeId);
        else
            emit selectionCleared();
        return;
    }
    const auto elementId = scene_->pickElement(x, y);
    renderWindow()->Render();  // 刷新渲染, 高亮选中单元
    if (elementId)
        emit elementPicked(*elementId);
    else
        emit selectionCleared();
}

void MeshViewport::setNodePickingEnabled(bool enabled) {
    if (nodePickingEnabled_ == enabled)
        return;
    nodePickingEnabled_ = enabled;
    scene_->clearHighlight();
    renderWindow()->Render();
    emit selectionCleared();
}

void MeshViewport::updateImportProgress(const QVariant &value) {
    const double progress = value.toDouble();
    scene_->setMeshRevealProgress(progress);  // 更新导入进度
    renderWindow()->Render();  // 刷新渲染
}

void MeshViewport::updateEdgeProgress(const QVariant &value) {
    const double phase = value.toDouble();  // 获取当前相位
    double ramp = 1.0;
    if (edgeAnimation_->currentLoop() == 0)
        ramp = std::min(phase / 0.12, 1.0);  // 首轮幅度渐强
    const double strength = ramp * ramp * (3.0 - 2.0 * ramp);  // 稳定后恒为1
    scene_->setEdgeWavePhase(phase, strength);
    renderWindow()->Render();
}
