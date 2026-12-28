#include "MainWindow.h"
#include "MeshViewport.h"
#include "MinimalUi.h"
#include "SectionDialog.h"

#include <QAction>
#include <QFrame>
#include <QToolButton>

#include <algorithm>
#include <cmath>

void MainWindow::setupCentral() {
    auto *canvas = new QWidget(this);
    canvas->setObjectName(QStringLiteral("Canvas"));
    canvas->setStyleSheet(QStringLiteral("#Canvas { background: #f4f9fa; }"));
    setCentralWidget(canvas);
    canvas->installEventFilter(this);
    logPanel_ = new SoftLogPanel(logWidget_, canvas);
}

void MainWindow::addView() {
    auto *frame = new QFrame(centralWidget());
    frame->setObjectName(QStringLiteral("ViewportFrame"));
    auto *caption = new QLabel(frame);
    caption->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *close = new QToolButton(frame);
    close->setIcon(loadUiIcon(QStringLiteral(":/icons/close.svg")));
    close->setCursor(Qt::PointingHandCursor);
    close->setToolTip(tr("关闭此视图"));
    close->setStyleSheet(QStringLiteral("QToolButton { background: transparent; border: none; border-radius: 5px; }"
                                        "QToolButton:hover { background: #c9dfe4; }"));
    auto *mesh = new MeshViewport(frame);
    frame->installEventFilter(this);
    mesh->installEventFilter(this);
    connect(close, &QToolButton::clicked, this, [this, mesh] { closeView(mesh); });
    connect(mesh, &MeshViewport::elementPicked, this, &MainWindow::showElementInfo);
    connect(mesh, &MeshViewport::nodePicked, this, &MainWindow::showNodeInfo);
    connect(mesh, &MeshViewport::selectionCleared, this, [this, mesh] {
        if (views_[activeView_].mesh == mesh)
            appendLog(tr("已取消选择"));
    });
    connect(mesh, &MeshViewport::cameraChanged, this, [this, mesh] {
        if (views_[activeView_].mesh == mesh)
            syncCameras();
    });

    const auto source = views_.isEmpty() ? nullptr : views_[activeView_].mesh;
    const auto settings = source ? views_[activeView_].contour : ContourSettings{};
    const int number = views_.isEmpty() ? 1 : views_.last().number + 1;
    views_.append(View{number, frame, caption, close, mesh, settings});
    activateView(views_.size() - 1);
    frame->lower();
    frame->show();
    if (!source)
        return;

    if (modelGrid_) {
        mesh->setMesh(resultGrid_ ? resultGrid_ : modelGrid_, false, false);
        mesh->setNodePickingEnabled(pickNodeAction_->isChecked());
        mesh->setConditionSymbols(activeConditions_, loadDisplayMode_, showBoundariesAction_->isChecked());
        mesh->setEdgeWaveEnabled(edgeWaveAction_->isChecked());
        if (sectionAction_->isChecked())
            mesh->setSectionPlane(sectionDialog_->plane());
        if (resultGrid_) {
            if (deformationCheck_->isEnabled() && deformationCheck_->isChecked())
                mesh->setDeformation(deformationScale_->value());
            renderContour(views_.last());
        }
    }
    mesh->copyCameraFrom(source);
}

void MainWindow::closeView(MeshViewport *mesh) {
    if (views_.size() <= 1)
        return;
    for (int i = 0; i < views_.size(); ++i) {
        if (views_[i].mesh != mesh)
            continue;
        const auto view = views_.takeAt(i);
        view.frame->hide();
        view.frame->deleteLater();
        const int index = activeView_ > i ? activeView_ - 1 : activeView_;
        activateView(std::min(index, int(views_.size()) - 1));
        return;
    }
}

void MainWindow::activateView(int index) {
    activeView_ = index;
    const bool multiple = views_.size() > 1;
    linkViewsAction_->setEnabled(multiple);
    if (!multiple)
        linkViewsAction_->setChecked(false);

    for (int i = 0; i < views_.size(); ++i) {
        auto &view = views_[i];
        const bool selected = i == index;
        view.frame->setStyleSheet(
            !multiple  ? QString{}
            : selected ? QStringLiteral("#ViewportFrame { background: #e3f4f2; border: 2px solid #258d89; border-radius: 7px; }"
                                        "QLabel { color: #146f6d; font-weight: 600; }")
                       : QStringLiteral("#ViewportFrame { background: #edf3f5; border: 1px solid #c6d9df; border-radius: 7px; }"
                                        "QLabel { color: #577581; }"));
        view.caption->setVisible(multiple);
        view.close->setVisible(multiple);
        const auto name = tr("视图 %1").arg(view.number);
        view.mesh->setAccessibleName(name);
        view.close->setAccessibleName(tr("关闭%1").arg(name));
        if (workspace_ != Workspace::Postprocess)
            view.caption->setText(name);
    }
    layoutOverlays();
    resultTitle_->setText(multiple ? tr("结果云图  ·  视图 %1").arg(views_[index].number) : tr("结果云图"));
    if (workspace_ == Workspace::Postprocess)
        restoreResultControls();
}

void MainWindow::layoutViews() {
    const int count = views_.size();
    if (count == 0)
        return;
    const QRect bounds = centralWidget()->rect();
    if (count == 1) {
        views_.first().frame->setGeometry(bounds);
        views_.first().mesh->layoutScene(bounds, false, double(logPanel_->height()) / std::max(1, bounds.height()));
        return;
    }

    // 工具条和日志共用，避免遮住第一列的模型或底部视口。
    constexpr int gap = 8;
    const QRect area = bounds.adjusted(118, 62, -16, -logPanel_->height() - gap);
    const int columns = int(std::ceil(std::sqrt(count)));
    const int rows = (count + columns - 1) / columns;
    const int width = std::max(1, (area.width() + gap) / columns - gap);
    const int height = std::max(1, (area.height() + gap) / rows - gap);
    for (int i = 0; i < count; ++i) {
        auto &view = views_[i];
        const int row = i / columns;
        const int rowCount = std::min(columns, count - row * columns);
        const int offset = (columns - rowCount) * (width + gap) / 2;
        view.frame->setGeometry(area.x() + offset + (i % columns) * (width + gap), area.y() + row * (height + gap), width, height);
        view.caption->setGeometry(12, 2, width - 44, 26);
        view.close->setGeometry(width - 27, 4, 21, 21);
        view.mesh->layoutScene(QRect(2, 29, std::max(1, width - 4), std::max(1, height - 32)), resultGrid_ != nullptr);
    }
}

void MainWindow::syncCameras() {
    if (!linkViewsAction_->isChecked())
        return;
    auto *source = views_[activeView_].mesh;
    for (const auto &view : views_)
        if (view.mesh != source)
            view.mesh->copyCameraFrom(source);
}

void MainWindow::applySection() {
    for (const auto &view : views_)
        view.mesh->setSectionPlane(sectionAction_->isChecked() ? std::optional(sectionDialog_->plane()) : std::nullopt);
}
