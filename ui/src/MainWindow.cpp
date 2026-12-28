#include "MainWindow.h"
#include "AbaqusInpReader.h"
#include "DisplacementResultIO.h"
#include "ElasticResultIO.h"
#include "MeshViewport.h"
#include "MinimalUi.h"
#include "PardisoSolver.h"
#include "SectionDialog.h"
#include "SolveSettingsDialog.h"
#include "StepManagerDialog.h"
#include "StepResultIO.h"
#include "vtkBuilder.h"

#include <QAction>
#include <QActionGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QFutureWatcher>
#include <QGraphicsDropShadowEffect>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPalette>
#include <QPlainTextEdit>
#include <QPromise>
#include <QScreen>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStringList>
#include <QTime>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <algorithm>
#include <cmath>
#include <exception>
#include <filesystem>
#include <utility>

namespace {

const char *analysisKeyword(AnalysisType type) {
    if (type == AnalysisType::Frequency)
        return "*Frequency";
    return type == AnalysisType::ExplicitDynamics ? "*Dynamic, Explicit" : "*Static";
}

}  // namespace

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    setFont(QFont(QStringLiteral("Microsoft YaHei UI"), 9));
    setupLogWidget();
    setupCentral();
    setupStepSelector();
    setupResultPopup();
    setupToolPalettes();
    addView();
    updateActionStates();
    setMinimumSize(680, 500);
    resize(1180, 800);
    appendLog(tr("Ctrl+O 选择工作目录 · Ctrl+0 适应视图 · Ctrl+I 分析步 · F5 求解设置 · Ctrl+R 云图"));
}

void MainWindow::setupLogWidget() {
    logWidget_ = new QPlainTextEdit(this);
    logWidget_->setReadOnly(true);
    logWidget_->setMaximumBlockCount(1200);
    logWidget_->setFont(QFont(QStringLiteral("Consolas"), 9));
    logWidget_->setFrameStyle(QFrame::NoFrame);
    QPalette palette = logWidget_->palette();
    palette.setColor(QPalette::Base, Qt::transparent);
    logWidget_->setPalette(palette);
    logWidget_->viewport()->setAutoFillBackground(false);
    logWidget_->setStyleSheet(
        QStringLiteral("QPlainTextEdit { background: transparent; color: #657e88; border: none; selection-background-color: #d5e7e9; }"
                       "QScrollBar:vertical { background: transparent; width: 5px; margin: 0; }"
                       "QScrollBar::handle:vertical { background: rgba(130, 157, 166, 100); border-radius: 2px; min-height: 20px; }"
                       "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
                       "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"));
}

void MainWindow::appendLog(const QString &message) {
    const QString prefix = QStringLiteral("[%1] ").arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")));
    QString entry = message;
    entry.replace(QLatin1Char('\n'), QStringLiteral("\n") + prefix);
    logWidget_->appendPlainText(prefix + entry);
}

void MainWindow::setupStepSelector() {
    stepPanel_ = new QFrame(centralWidget());
    stepPanel_->setObjectName(QStringLiteral("StepPanel"));
    stepPanel_->setStyleSheet(
        QStringLiteral("#StepPanel { background: #f5fafa; border: 1px solid #d8e6e9; border-radius: 11px; }"
                       "QLabel { color: #5a737e; }"
                       "QComboBox { color: #3b606c; border: 1px solid #d8e6e9; border-radius: 7px; background: white;"
                       "padding: 4px 6px; }"
                       "QComboBox:disabled { color: #8a9da4; background: #f5fafa; }"
                       "QComboBox QAbstractItemView { color: #436775; background: #f7fbfb; selection-background-color: #dbecee; }"));
    auto *layout = new QHBoxLayout(stepPanel_);
    layout->setContentsMargins(10, 5, 6, 5);
    auto *label = new QLabel(tr("分析步"), stepPanel_);
    modelStepCombo_ = new QComboBox(stepPanel_);
    modelStepCombo_->setAccessibleName(tr("当前分析步"));
    modelStepCombo_->setPlaceholderText(tr("未加载模型"));
    modelStepCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    label->setBuddy(modelStepCombo_);
    layout->addWidget(label);
    layout->addWidget(modelStepCombo_, 1);
    stepPanel_->setFixedWidth(260);
    stepPanel_->adjustSize();

    connect(modelStepCombo_, &QComboBox::currentIndexChanged, this, [this] {
        if (workspace_ == Workspace::Postprocess) {
            const auto resultIndex = stepCombo_->findText(modelStepCombo_->currentText());
            if (resultIndex < 0) {
                switchWorkspace(Workspace::Preprocess);
                return;
            }
            if (resultIndex != stepCombo_->currentIndex()) {
                stepCombo_->setCurrentIndex(resultIndex);
                return;
            }
        }
        refreshConditionSymbols();
    });
}

void MainWindow::setupResultPopup() {
    resultDialog_ = new QDialog(this, Qt::Tool | Qt::FramelessWindowHint);
    resultDialog_->setAttribute(Qt::WA_TranslucentBackground);
    resultDialog_->setWindowTitle(tr("结果云图"));
    resultDialog_->installEventFilter(this);

    auto *outer = new QVBoxLayout(resultDialog_);
    outer->setSizeConstraint(QLayout::SetFixedSize);
    outer->setContentsMargins(12, 12, 12, 12);
    auto *card = new QFrame(resultDialog_);
    card->setFixedWidth(268);
    card->setObjectName(QStringLiteral("ResultCard"));
    card->setStyleSheet(QStringLiteral(
        "QFrame#ResultCard { border: 1px solid rgba(211, 226, 229, 210); border-radius: 18px;"
        "background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 rgba(255,255,255,252), stop:1 rgba(236,246,247,247)); }"
        "QLabel { background: transparent; border: none; color: #5a737e; }"
        "QComboBox, QDoubleSpinBox { color: #436775; background: rgba(255,255,255,210); border: 1px solid #d8e6e9;"
        "border-radius: 9px; padding: 7px 10px; min-width: 100px; }"
        "QDoubleSpinBox:disabled { color: #9bafb6; background: #edf3f4; }"
        "QDoubleSpinBox:focus { border-color: #568e98; }"
        "QToolButton#UnitScale { color: #436775; background: #e4eef0; padding: 6px; }"
        "QToolButton#UnitScale:hover { background: #d5e7e9; }"
        "QToolButton#UnitScale:disabled { color: #9bafb6; }"
        "QComboBox QAbstractItemView { color: #436775; background: #f7fbfb; selection-background-color: #dbecee; }"
        "QCheckBox { color: #647e88; spacing: 8px; background: transparent; }"
        "QToolButton { border: none; border-radius: 8px; background: transparent; }"
        "QToolButton:hover { background: #e4eef0; }"
        "QToolButton#ResultPlayback { padding: 5px 12px; color: #3b606c; background: #e4eef0; }"
        "QToolButton#ResultPlayback:hover, QToolButton#ResultPlayback:checked { background: #d5e7e9; }"));
    auto *shadow = new QGraphicsDropShadowEffect(card);
    shadow->setBlurRadius(22);
    shadow->setOffset(0, 4);
    shadow->setColor(QColor(45, 73, 83, 30));
    card->setGraphicsEffect(shadow);
    outer->addWidget(card);
    auto *layout = new QVBoxLayout(card);
    layout->setContentsMargins(18, 14, 18, 20);
    layout->setSpacing(14);

    auto *heading = new QHBoxLayout();
    resultTitle_ = new PopupTitleBar(tr("结果云图"), card);
    resultTitle_->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 600; color: #3b606c;"));
    auto *close = new QToolButton(card);
    close->setIcon(loadUiIcon(QStringLiteral(":/icons/close.svg")));
    close->setIconSize(QSize(18, 18));
    close->setFixedSize(26, 26);
    close->setToolTip(tr("关闭设置 · Esc"));
    close->setAccessibleName(tr("关闭云图设置"));
    heading->addWidget(resultTitle_, 1);
    heading->addWidget(close);
    layout->addLayout(heading);
    connect(close, &QToolButton::clicked, resultDialog_, &QDialog::hide);

    stepCombo_ = new QComboBox(card);
    fieldCombo_ = new QComboBox(card);
    componentCombo_ = new QComboBox(card);
    fieldCombo_->setPlaceholderText(tr("无场输出"));
    componentCombo_->setPlaceholderText(tr("选择结果分量"));
    for (auto *combo : {stepCombo_, fieldCombo_, componentCombo_})
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    auto *form = new QFormLayout();
    form->addRow(tr("分析步"), stepCombo_);
    form->addRow(tr("结果量"), fieldCombo_);
    form->addRow(tr("分量"), componentCombo_);
    layout->addLayout(form);
    contourCheck_ = new SoftCheckBox(tr("显示云图"), card);
    legendCheck_ = new SoftCheckBox(tr("显示色标"), card);
    contourCheck_->setChecked(true);
    legendCheck_->setChecked(true);
    auto *contourRow = new QHBoxLayout();
    contourRow->addWidget(contourCheck_, 1);
    contourRow->addWidget(legendCheck_, 1);
    layout->addLayout(contourRow);

    deformationCheck_ = new SoftCheckBox(tr("显示变形"), card);
    autoScaleCheck_ = new SoftCheckBox(tr("自动放大"), card);
    autoScaleCheck_->setChecked(true);
    autoScaleCheck_->setToolTip(tr("最大显示位移约为模型尺寸的 10%。各阶振型单独计算，时间帧共用同一比例。"));
    auto *deformationRow = new QHBoxLayout();
    deformationRow->addWidget(deformationCheck_, 1);
    deformationRow->addWidget(autoScaleCheck_, 1);
    layout->addLayout(deformationRow);

    deformationScale_ = new CompactDoubleSpinBox(card);
    deformationScale_->setDecimals(8);
    deformationScale_->setRange(0.0, 1e12);
    deformationScale_->setValue(1.0);
    deformationScale_->setKeyboardTracking(false);
    deformationScale_->setButtonSymbols(QAbstractSpinBox::PlusMinus);
    deformationScale_->installEventFilter(this);
    deformationScale_->setStepType(QAbstractSpinBox::AdaptiveDecimalStepType);
    deformationScale_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    deformationScale_->setToolTip(tr("显示坐标 = 原坐标 + 放大系数 × U。手动输入会关闭自动放大，不改变结果数值。"));
    auto *scaleLabel = new QLabel(tr("放大系数"), card);
    scaleLabel->setBuddy(deformationScale_);
    unitScaleButton_ = new QToolButton(card);
    unitScaleButton_->setObjectName(QStringLiteral("UnitScale"));
    unitScaleButton_->setText(tr("1×"));
    unitScaleButton_->setToolTip(tr("将显示系数设为 1"));
    auto *scaleRow = new QHBoxLayout();
    scaleRow->addWidget(scaleLabel);
    scaleRow->addWidget(deformationScale_, 1);
    scaleRow->addWidget(unitScaleButton_);
    layout->addLayout(scaleRow);
    connect(deformationCheck_, &QCheckBox::toggled, this, &MainWindow::updateDeformation);
    connect(autoScaleCheck_, &QCheckBox::toggled, this, &MainWindow::updateDeformation);
    connect(deformationScale_, &QDoubleSpinBox::valueChanged, this, [this] {
        const QSignalBlocker block(autoScaleCheck_);
        autoScaleCheck_->setChecked(false);
        updateDeformation();
    });
    connect(unitScaleButton_, &QToolButton::clicked, this, [this] {
        const QSignalBlocker block(deformationScale_);
        const QSignalBlocker autoBlock(autoScaleCheck_);
        deformationScale_->setValue(1.0);
        autoScaleCheck_->setChecked(false);
        updateDeformation();
    });
    connect(stepCombo_, &QComboBox::currentIndexChanged, this, [this] {
        if (!showResultStep())
            appendLog(tr("无法显示该分析步的结果"));
    });
    connect(fieldCombo_, &QComboBox::currentIndexChanged, this, [this] {
        updateResultComponents();
        updateResultDisplay();
    });
    for (auto *combo : {fieldCombo_, componentCombo_})
        connect(combo, &QComboBox::activated, this, [this] { contourCheck_->setChecked(true); });
    connect(componentCombo_, &QComboBox::currentIndexChanged, this, &MainWindow::updateResultDisplay);
    connect(contourCheck_, &QCheckBox::toggled, this, &MainWindow::updateResultDisplay);
    connect(legendCheck_, &QCheckBox::toggled, this, &MainWindow::updateResultDisplay);

    frameControls_ = new QWidget(card);
    auto *timeline = new QVBoxLayout(frameControls_);
    timeline->setContentsMargins(0, 0, 0, 0);
    timeline->setSpacing(6);
    frameSlider_ = new QSlider(Qt::Horizontal, frameControls_);
    frameSlider_->setAccessibleName(tr("结果帧进度"));
    frameSlider_->setRange(0, 0);
    frameSlider_->setPageStep(1);
    timeline->addWidget(frameSlider_);

    auto *frameRow = new QHBoxLayout();
    playFramesButton_ = new QToolButton(frameControls_);
    playFramesButton_->setObjectName(QStringLiteral("ResultPlayback"));
    playFramesButton_->setText(tr("播放"));
    playFramesButton_->setCheckable(true);
    frameRow->addWidget(playFramesButton_);
    frameRow->addStretch();
    frameNumber_ = new QSpinBox(frameControls_);
    frameNumber_->setRange(1, 1);
    frameNumber_->setAccessibleName(tr("指定结果帧"));
    frameNumber_->setKeyboardTracking(false);
    frameNumber_->installEventFilter(this);
    frameRow->addWidget(frameNumber_);
    frameCountLabel_ = new QLabel(frameControls_);
    frameRow->addWidget(frameCountLabel_);
    timeline->addLayout(frameRow);
    frameTimeLabel_ = new QLabel(frameControls_);
    frameTimeLabel_->setAlignment(Qt::AlignRight);
    timeline->addWidget(frameTimeLabel_);
    layout->addWidget(frameControls_);
    frameControls_->hide();

    frameTimer_ = new QTimer(this);
    frameTimer_->setInterval(50);
    frameTimer_->setTimerType(Qt::PreciseTimer);
    connect(frameTimer_, &QTimer::timeout, this, [this]() {
        const int next = frameSlider_->value() + 1;
        frameSlider_->setValue(next > frameSlider_->maximum() ? 0 : next);
    });
    connect(playFramesButton_, &QToolButton::toggled, this, [this](bool playing) {
        playFramesButton_->setText(playing ? tr("暂停") : tr("播放"));
        if (playing) {
            contourCheck_->setChecked(true);
            if (frameSlider_->value() == frameSlider_->maximum())
                frameSlider_->setValue(0);
            frameTimer_->start();
        } else {
            frameTimer_->stop();
        }
    });
    connect(frameSlider_, &QSlider::valueChanged, this, &MainWindow::showResultFrame);
    connect(frameSlider_, &QSlider::sliderPressed, this, [this]() { playFramesButton_->setChecked(false); });
    connect(frameSlider_, &QSlider::actionTriggered, this, [this](int) { playFramesButton_->setChecked(false); });
    connect(frameNumber_, &QSpinBox::valueChanged, this, [this](int number) {
        playFramesButton_->setChecked(false);
        frameSlider_->setValue(number - 1);
    });
}

void MainWindow::setupToolPalettes() {
    // 目录操作置于首个工具条顶部，快捷键继续保留。
    openAction_ = new QAction(loadUiIcon(QStringLiteral(":/icons/folder-open.svg")), tr("打开工作目录"), this);
    openAction_->setToolTip(tr("打开工作目录 · Ctrl+O"));
    openAction_->setShortcut(QKeySequence::Open);
    addAction(openAction_);
    connect(openAction_, &QAction::triggered, this, &MainWindow::onOpenFile);
    auto *fitAction = new QAction(tr("适应窗口"), this);
    fitAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+0")));
    addAction(fitAction);
    connect(fitAction, &QAction::triggered, this, [this] { views_[activeView_].mesh->resetCamera(); });

    pickElementAction_ = new QAction(loadUiIcon(QStringLiteral(":/icons/select-element.svg")), tr("选取单元"), this);
    pickNodeAction_ = new QAction(loadUiIcon(QStringLiteral(":/icons/select-node.svg")), tr("选取节点"), this);
    pickElementAction_->setToolTip(tr("选取单元"));
    pickNodeAction_->setToolTip(tr("选取节点"));
    pickElementAction_->setCheckable(true);
    pickNodeAction_->setCheckable(true);
    auto *selection = new QActionGroup(this);
    selection->setExclusive(true);
    selection->addAction(pickElementAction_);
    selection->addAction(pickNodeAction_);
    pickElementAction_->setChecked(true);
    connect(pickElementAction_, &QAction::triggered, this, [this]() {
        if (workspace_ != Workspace::Postprocess)
            switchWorkspace(Workspace::Preprocess);
        for (const auto &view : views_)
            view.mesh->setNodePickingEnabled(false);
    });
    connect(pickNodeAction_, &QAction::triggered, this, [this]() {
        if (workspace_ != Workspace::Postprocess)
            switchWorkspace(Workspace::Preprocess);
        for (const auto &view : views_)
            view.mesh->setNodePickingEnabled(true);
    });

    showLoadsAction_ = new QAction(loadUiIcon(QStringLiteral(":/icons/show-loads.svg")), tr("显示集中荷载"), this);
    showBoundariesAction_ = new QAction(loadUiIcon(QStringLiteral(":/icons/show-boundaries.svg")), tr("显示位移约束与运动耦合"), this);
    showLoadsAction_->setToolTip(tr("显示蓝色集中荷载箭头"));
    showLoadsAction_->setCheckable(true);
    connect(showLoadsAction_, &QAction::triggered, this, &MainWindow::cycleLoadDisplay);
    showBoundariesAction_->setToolTip(tr("位移约束六边形 · 淡灰蓝色为自由，深蓝色为约束\n"
                                         "右侧从上到下为平动 U1、U2、U3\n"
                                         "左侧从上到下为转动 R1、R2、R3\n"
                                         "灰蓝细线连接运动耦合的参考点和端面节点"));
    showBoundariesAction_->setCheckable(true);
    connect(showBoundariesAction_, &QAction::toggled, this, [this](bool visible) {
        for (const auto &view : views_)
            view.mesh->setConditionVisibility(loadDisplayMode_, visible);
    });
    edgeWaveAction_ = new QAction(loadUiIcon(QStringLiteral(":/icons/mesh-wave.svg")), tr("网格波浪效果"), this);
    edgeWaveAction_->setToolTip(tr("开关网格边线的波浪效果"));
    edgeWaveAction_->setCheckable(true);
    edgeWaveAction_->setChecked(false);
    connect(edgeWaveAction_, &QAction::toggled, this, [this](bool enabled) {
        for (const auto &view : views_)
            view.mesh->setEdgeWaveEnabled(enabled);
    });

    sectionAction_ = new QAction(loadUiIcon(QStringLiteral(":/icons/section.svg")), tr("剖切视图"), this);
    sectionAction_->setCheckable(true);
    sectionAction_->setShortcut(QKeySequence(QStringLiteral("Ctrl+J")));
    sectionAction_->setShortcutContext(Qt::ApplicationShortcut);
    sectionAction_->setToolTip(tr("剖切视图 · Ctrl+J"));
    addAction(sectionAction_);
    connect(sectionAction_, &QAction::toggled, this, [this](bool enabled) {
        if (!enabled) {
            if (sectionDialog_)
                sectionDialog_->hide();
            applySection();
            return;
        }
        if (!sectionDialog_) {
            sectionDialog_ = new SectionDialog(currentModel_.mesh, this);
            connect(sectionDialog_, &SectionDialog::faceRequested, this, [this] { views_[activeView_].mesh->faceSection(); });
            connect(sectionDialog_, &SectionDialog::planeChanged, this, &MainWindow::applySection);
            connect(sectionDialog_, &QDialog::finished, this, [this] { sectionAction_->setChecked(false); });
            sectionDialog_->adjustSize();
            const auto area = screen()->availableGeometry();
            const auto anchor = mapToGlobal(QPoint(width() - sectionDialog_->width() - 18, std::max(110, height() / 3)));
            sectionDialog_->move(std::clamp(anchor.x(), area.left(), std::max(area.left(), area.right() - sectionDialog_->width())),
                                 std::clamp(anchor.y(), area.top() + 32, std::max(area.top() + 32, area.bottom() - 260)));
        }
        applySection();
        sectionDialog_->show();
        sectionDialog_->raise();
    });

    stepsAction_ = new QAction(loadUiIcon(QStringLiteral(":/icons/analysis-steps.svg")), tr("分析步管理器"), this);
    stepsAction_->setShortcut(QKeySequence(QStringLiteral("Ctrl+I")));
    stepsAction_->setToolTip(tr("分析步管理器 · Ctrl+I"));
    addAction(stepsAction_);
    connect(stepsAction_, &QAction::triggered, this, [this] {
        playFramesButton_->setChecked(false);
        StepManagerDialog manager(currentModel_, stepInfo_, modelStepCombo_->currentIndex(), this);
        connect(&manager, &StepManagerDialog::stepSelected, modelStepCombo_, &QComboBox::setCurrentIndex);
        manager.exec();
    });
    solveAction_ = new QAction(loadUiIcon(QStringLiteral(":/icons/solve.svg")), tr("求解设置"), this);
    solveAction_->setShortcut(QKeySequence(QStringLiteral("F5")));
    addAction(solveAction_);
    connect(solveAction_, &QAction::triggered, this, &MainWindow::onSolve);
    viewResultsAction_ = new QAction(loadUiIcon(QStringLiteral(":/icons/contour.svg")), tr("显示云图"), this);
    viewResultsAction_->setCheckable(true);
    viewResultsAction_->setShortcut(QKeySequence(QStringLiteral("Ctrl+R")));
    viewResultsAction_->setToolTip(tr("显示位移、应变或应力云图 · Ctrl+R"));
    addAction(viewResultsAction_);
    connect(viewResultsAction_, &QAction::triggered, this, &MainWindow::showResultOptions);

    auto *addViewAction = new QAction(loadUiIcon(QStringLiteral(":/icons/add-view.svg")), tr("新增视图"), this);
    addViewAction->setToolTip(tr("新增视图 · 复制当前视图并自动排列"));
    connect(addViewAction, &QAction::triggered, this, &MainWindow::addView);
    linkViewsAction_ = new QAction(loadUiIcon(QStringLiteral(":/icons/link-views.svg")), tr("视角联动"), this);
    linkViewsAction_->setCheckable(true);
    linkViewsAction_->setToolTip(tr("视角联动 · 同步旋转、平移和缩放，保留各视图的云图分量"));
    connect(linkViewsAction_, &QAction::toggled, this, &MainWindow::syncCameras);

    selectionPalette_ = new FloatingToolPalette(tr("工作目录与前处理"), centralWidget());
    selectionPalette_->addActionButton(openAction_);
    selectionPalette_->addActionButton(pickElementAction_);
    selectionPalette_->addActionButton(pickNodeAction_);
    selectionPalette_->addActionButton(showLoadsAction_);
    selectionPalette_->addActionButton(showBoundariesAction_);
    selectionPalette_->addActionButton(sectionAction_);
    selectionPalette_->addActionButton(edgeWaveAction_);
    selectionPalette_->move(24, 72);
    analysisPalette_ = new FloatingToolPalette(tr("视图、求解与后处理"), centralWidget());
    analysisPalette_->addActionButton(addViewAction);
    analysisPalette_->addActionButton(linkViewsAction_);
    analysisPalette_->addActionButton(stepsAction_);
    analysisPalette_->addActionButton(solveAction_);
    analysisPalette_->addActionButton(viewResultsAction_);
    analysisPalette_->move(70, 72);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event) {
    if (watched == centralWidget() && event->type() == QEvent::Resize)
        layoutOverlays();
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::Wheel) {
        for (int i = 0; i < views_.size(); ++i) {
            if (i != activeView_ && (watched == views_[i].mesh || watched == views_[i].frame)) {
                activateView(i);
                break;
            }
        }
    }
    if (playFramesButton_ &&
        ((watched == resultDialog_ && event->type() == QEvent::Hide) ||
         ((watched == frameNumber_ || watched == deformationScale_) && event->type() == QEvent::FocusIn)))
        playFramesButton_->setChecked(false);
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::layoutOverlays() {
    if (logPanel_) {
        const int viewportHeight = centralWidget()->height();
        const int height = views_.size() > 1 ? std::min(112, viewportHeight / 5) : std::min(156, viewportHeight / 3);
        logPanel_->setGeometry(0, viewportHeight - height, centralWidget()->width(), height);
        layoutViews();
        logPanel_->raise();
    }
    // 等视口获得实际尺寸后再定位，避免构造期间把两个工具条挤在同一处。
    if (centralWidget()->width() < 300 || centralWidget()->height() < 300)
        return;
    if (!palettesPlaced_ && selectionPalette_ && analysisPalette_) {
        selectionPalette_->move(24, 72);
        analysisPalette_->move(70, 72);
        palettesPlaced_ = true;
    }
    for (auto *palette : {selectionPalette_, analysisPalette_}) {
        if (palette) {
            palette->keepInBounds();
            palette->raise();
        }
    }
    if (stepPanel_) {
        stepPanel_->move(centralWidget()->width() - stepPanel_->width() - 18, 12);
        stepPanel_->raise();
    }
}

void MainWindow::refreshConditionSymbols() {
    activeConditions_.clear();
    const int index = modelStepCombo_->currentIndex();
    if (modelGrid_ && !meshOnlyPreview_ && index >= 0) {
        const auto &steps = currentModel_.steps;
        if (static_cast<std::size_t>(index) < steps.size())
            activeConditions_ = vtkBuilder::buildConditionSymbols(currentModel_, &steps[index]);
    }
    modelStepCombo_->setToolTip(modelStepCombo_->currentText());
    for (const auto &view : views_)
        view.mesh->setConditionSymbols(activeConditions_, loadDisplayMode_, showBoundariesAction_->isChecked());
}

void MainWindow::cycleLoadDisplay() {
    switch (loadDisplayMode_) {
    case LoadDisplayMode::Hidden:
        loadDisplayMode_ = LoadDisplayMode::Arrows;
        showLoadsAction_->setToolTip(tr("已显示荷载箭头 · 点击显示参考值"));
        break;
    case LoadDisplayMode::Arrows:
        loadDisplayMode_ = LoadDisplayMode::Values;
        showLoadsAction_->setToolTip(tr("已显示荷载箭头和参考值 · 点击隐藏"));
        break;
    case LoadDisplayMode::Values:
        loadDisplayMode_ = LoadDisplayMode::Hidden;
        showLoadsAction_->setToolTip(tr("显示蓝色集中荷载箭头"));
        break;
    }
    showLoadsAction_->setChecked(loadDisplayMode_ != LoadDisplayMode::Hidden);
    const auto icon = loadDisplayMode_ == LoadDisplayMode::Values ? QStringLiteral(":/icons/show-load-values.svg")
                                                                  : QStringLiteral(":/icons/show-loads.svg");
    showLoadsAction_->setIcon(loadUiIcon(icon));
    for (const auto &view : views_)
        view.mesh->setConditionVisibility(loadDisplayMode_, showBoundariesAction_->isChecked());
}

void MainWindow::syncModelStepToResult() {
    const int index = modelStepCombo_->findText(stepCombo_->currentText());
    if (index >= 0) {
        const QSignalBlocker block(modelStepCombo_);
        modelStepCombo_->setCurrentIndex(index);
    }
}

void MainWindow::showElementInfo(MeshId elementId) {
    const auto &elements = currentModel_.mesh.elements;
    const auto it =
        std::find_if(elements.begin(), elements.end(), [elementId](const MeshElement &element) { return element.id == elementId; });
    if (it == elements.end())
        return;
    QStringList nodeIds;
    for (MeshId id : it->nodeIds)
        nodeIds.append(QString::number(static_cast<qlonglong>(id)));
    appendLog(tr("单元 %1 · 节点 [%2]").arg(static_cast<qlonglong>(elementId)).arg(nodeIds.join(", ")));
    const auto *step = selectedStep();
    const auto *frame = selectedFrame();
    if (workspace_ != Workspace::Postprocess || !step || !frame || !step->fields.material())
        return;
    const auto element = static_cast<std::size_t>(it - elements.begin());
    const auto &integrationPoints = frame->material.integrationPoints;
    std::vector<IntegrationPointState> legacyPoints;
    if (!legacyFrames_.empty()) {
        QString error;
        const auto paths = ElasticResultPaths::forDisplacement(legacyResultPath_);
        legacyPoints =
            ElasticResultIO::loadIntegrationPoints(paths, *it, legacyFrames_, frameSlider_->value(), displacementFingerprint_, error);
        if (legacyPoints.empty()) {
            appendLog(error);
            return;
        }
    }
    const auto &points = legacyFrames_.empty() ? integrationPoints.at(element) : legacyPoints;
    const auto components = [](const auto &values) {
        QStringList text;
        for (const double value : values)
            text.append(QString::number(value, 'g', 8));
        return text.join(", ");
    };
    appendLog(tr("t = %1 · 积分点分量顺序 11, 22, 33, 12, 13, 23").arg(frame->nodal.time, 0, 'g', 8));
    for (std::size_t gp = 0; gp < points.size(); ++gp) {
        QString message = tr("积分点 %1").arg(gp + 1);
        if (step->fields.strain)
            message += tr(" · E [%1]").arg(components(points[gp].strain));
        if (step->fields.stress)
            message += tr(" · S [%1]").arg(components(points[gp].stress));
        appendLog(message);
    }
}

void MainWindow::showNodeInfo(MeshId nodeId) {
    const auto &nodes = currentModel_.mesh.nodes;
    const auto it = std::find_if(nodes.begin(), nodes.end(), [nodeId](const MeshNode &node) { return node.id == nodeId; });
    if (it == nodes.end())
        return;
    const auto &xyz = it->coordinates;
    appendLog(tr("节点 %1 · X %2 · Y %3 · Z %4")
                  .arg(static_cast<qlonglong>(nodeId))
                  .arg(xyz[0], 0, 'g', 10)
                  .arg(xyz[1], 0, 'g', 10)
                  .arg(xyz[2], 0, 'g', 10));
    const auto condition = activeConditions_.find(nodeId);
    if (condition != activeConditions_.end()) {
        const auto &symbols = condition->second;
        QStringList values;
        for (std::size_t axis = 0; axis < symbols.forces.size(); ++axis) {
            if (loadDisplayMode_ != LoadDisplayMode::Hidden && symbols.forces[axis] != 0.0)
                values.append(tr("F%1 = %2").arg(axis + 1).arg(symbols.forces[axis], 0, 'g', 8));
        }
        if (showBoundariesAction_->isChecked()) {
            for (int dof = 0; dof < NodalBoundary::dofCount; ++dof) {
                if (!symbols.prescribed[dof])
                    continue;
                const auto label = dof < NodalBoundary::translationDofCount
                                       ? tr("U%1").arg(dof + 1)
                                       : tr("R%1").arg(dof - NodalBoundary::translationDofCount + 1);
                values.append(tr("%1 = %2").arg(label).arg(*symbols.prescribed[dof], 0, 'g', 8));
            }
        }
        if (!values.empty())
            appendLog(tr("%1 · %2").arg(modelStepCombo_->currentText(), values.join(QStringLiteral(" · "))));
    }
    const auto *step = selectedStep();
    const auto *frame = selectedFrame();
    if (workspace_ != Workspace::Postprocess || !step || !frame)
        return;
    const auto point = static_cast<std::size_t>(it - nodes.begin());
    const auto &couplings = currentModel_.kinematicCouplings;
    if (std::any_of(couplings.begin(), couplings.end(), [nodeId](const auto &coupling) { return coupling.referenceNode == nodeId; })) {
        const auto formatVector = [point](const linalg::VectorX &vector) {
            return QStringLiteral("[%1, %2, %3]")
                .arg(vector[3 * point], 0, 'g', 8)
                .arg(vector[3 * point + 1], 0, 'g', 8)
                .arg(vector[3 * point + 2], 0, 'g', 8);
        };
        if (step->fields.rotation)
            appendLog(tr("参考点转角 UR %1").arg(formatVector(frame->nodal.rotations)));
        if (step->fields.reactionMoment)
            appendLog(tr("参考点反力矩 RM %1").arg(formatVector(frame->nodal.reactionMoments)));
    }
    if (!step->fields.material())
        return;
    const auto &values = frame->material.nodes[point];
    if (std::isnan(values[step->fields.strain ? 0 : 6])) {
        appendLog(tr("该节点没有相邻单元的应变或应力结果。"));
        return;
    }
    const auto components = [&values](std::size_t offset) {
        QStringList result;
        for (std::size_t i = 0; i < 6; ++i)
            result.append(QString::number(values[offset + i], 'g', 8));
        return result.join(", ");
    };
    appendLog(tr("节点分量（11, 22, 33, 12, 13, 23）"));
    if (step->fields.strain)
        appendLog(tr("应变 E（工程剪应变）[%1]").arg(components(0)));
    if (step->fields.stress)
        appendLog(tr("应力 S [%1]").arg(components(6)));
}

bool MainWindow::switchWorkspace(Workspace workspace) {
    const bool changed = workspace_ != workspace;
    if (workspace == Workspace::Postprocess) {
        if (meshOnlyPreview_ || solving_ || (changed && !loadSavedResults()))
            return false;
    } else {
        playFramesButton_->setChecked(false);
        frameControls_->hide();
        resultDialog_->hide();
        if (workspace_ == Workspace::Postprocess && modelGrid_) {
            for (auto &view : views_) {
                view.mesh->setMesh(modelGrid_, false, false);
                view.caption->setText(tr("视图 %1").arg(view.number));
            }
        }
        resultGrid_ = nullptr;
        resultSteps_.clear();
        legacyFrames_.clear();
        displacementFingerprint_.clear();
    }
    workspace_ = workspace;
    if (changed)
        layoutViews();
    if (workspace_ == Workspace::Postprocess)
        syncModelStepToResult();
    updateActionStates();
    if (workspace_ == Workspace::Postprocess)
        updateDeformation();
    if (changed || workspace_ == Workspace::Postprocess)
        refreshConditionSymbols();
    return true;
}

void MainWindow::updateActionStates() {
    const bool hasModel = modelGrid_.GetPointer() != nullptr && !workingDirectory_.isEmpty();
    const bool hasFullModel = hasModel && !meshOnlyPreview_;
    const bool hasResultFile = QFileInfo(resultFilePath_).isFile() || QFileInfo(legacyResultPath_).isFile();
    openAction_->setEnabled(!solving_);
    solveAction_->setEnabled(hasFullModel && !solving_);
    stepsAction_->setEnabled(hasFullModel && !currentModel_.steps.empty());
    viewResultsAction_->setEnabled(hasFullModel && hasResultFile && !solving_);
    pickNodeAction_->setEnabled(hasModel);
    pickElementAction_->setEnabled(hasModel);
    modelStepCombo_->setEnabled(hasFullModel);
    showLoadsAction_->setEnabled(hasFullModel);
    showBoundariesAction_->setEnabled(hasFullModel);
    edgeWaveAction_->setEnabled(hasModel);
    sectionAction_->setEnabled(hasModel);
    solveAction_->setToolTip(solving_ ? tr("正在求解并保存结果…") : tr("求解设置 · F5"));
    viewResultsAction_->setChecked(workspace_ == Workspace::Postprocess && componentCombo_->currentIndex() >= 0 &&
                                   contourCheck_->isChecked());
}

void MainWindow::showResultOptions() {
    if (workspace_ != Workspace::Postprocess && !switchWorkspace(Workspace::Postprocess)) {
        updateActionStates();  // 根据当前状态重新计算界面操作的可用性
        return;  // 切换失败, 不显示结果界面
    }
    contourCheck_->setChecked(true);
    viewResultsAction_->setChecked(componentCombo_->currentIndex() >= 0);
    resultDialog_->adjustSize();  // 自动调整结果对话框大小
    // 计算结果对话框的合适位置
    QPoint anchor = analysisPalette_->mapToGlobal(QPoint(analysisPalette_->width() + 14, 0));
    QScreen *screen = QGuiApplication::screenAt(anchor);
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (screen) {
        const QRect bounds = screen->availableGeometry().adjusted(8, 8, -8, -8);
        anchor.setX(std::clamp(anchor.x(), bounds.left(), std::max(bounds.left(), bounds.right() - resultDialog_->width() + 1)));
        anchor.setY(std::clamp(anchor.y(), bounds.top(), std::max(bounds.top(), bounds.bottom() - resultDialog_->height() + 1)));
    }
    resultDialog_->move(anchor);
    resultDialog_->show();  // 显示结果对话框
    resultDialog_->raise();  // 提升结果对话框到最前面
    resultDialog_->activateWindow();  // 设为当前活动窗口
}

MainWindow::ContourSettings MainWindow::currentContour() const {
    const auto legendTitle = componentCombo_->currentData(Qt::UserRole + 1).toString();
    return {fieldCombo_->currentData().toString(), componentCombo_->currentData().toByteArray(),
            legendTitle.isEmpty() ? componentCombo_->currentText() : legendTitle,
            contourCheck_->isChecked(), legendCheck_->isChecked()};
}

void MainWindow::restoreResultControls() {
    const auto &settings = views_[activeView_].contour;
    const QSignalBlocker fieldBlock(fieldCombo_), componentBlock(componentCombo_);
    const QSignalBlocker contourBlock(contourCheck_), legendBlock(legendCheck_);
    fieldCombo_->setCurrentIndex(fieldCombo_->findData(settings.group));
    updateResultComponents();
    componentCombo_->setCurrentIndex(componentCombo_->findData(settings.array));
    contourCheck_->setChecked(settings.visible);
    legendCheck_->setChecked(settings.legend);
    const bool visible = settings.visible && componentCombo_->currentIndex() >= 0;
    legendCheck_->setEnabled(visible);
    viewResultsAction_->setChecked(visible);
}

void MainWindow::updateResultDisplay() {
    auto &view = views_[activeView_];
    view.contour = currentContour();
    legendCheck_->setEnabled(view.contour.visible && !view.contour.array.isEmpty());
    renderContour(view);
}

void MainWindow::renderContour(View &view) {
    const auto &settings = view.contour;
    const auto name = tr("视图 %1").arg(view.number);
    view.caption->setText(name);
    const bool visible = settings.visible && fieldCombo_->findData(settings.group) >= 0;
    if (&view == &views_[activeView_])
        viewResultsAction_->setChecked(visible);
    if (!visible) {
        view.mesh->clearContour();
        return;
    }
    const auto *result = selectedStep();
    const auto &steps = currentModel_.steps;
    const auto step = std::find_if(steps.begin(), steps.end(), [result](const auto &s) { return result && s.name == result->name; });
    const auto type = step == steps.end() ? AnalysisType::Static : step->type();
    if (view.mesh->setContour(settings.array.constData(), settings.title.toUtf8().constData(), settings.legend, analysisKeyword(type))) {
        view.caption->setText(name + QStringLiteral("   ·   ") + settings.title);
    } else {
        view.mesh->clearContour();
        if (&view == &views_[activeView_])
            viewResultsAction_->setChecked(false);
        appendLog(tr("%1 无法显示结果数组 %2").arg(name, QString::fromLatin1(settings.array)));
    }
}

void MainWindow::onOpenFile() {
    if (solving_)
        return;  // 防止求解中切换模型

    const QString fullModelLabel = tr("完整模型");
    const QString meshOnlyLabel = tr("仅预览网格");
    bool accepted = false;
    const QString selectedMode = QInputDialog::getItem(this, tr("打开工作目录"), tr("读取模式"),  // 通过下拉框选择读取模式
                                                       QStringList{fullModelLabel, meshOnlyLabel}, 0, false, &accepted);
    if (!accepted)
        return;  // 用户取消选择
    const bool meshOnly = selectedMode == meshOnlyLabel;
    const auto mode = meshOnly ? AbaqusReadMode::MeshOnly : AbaqusReadMode::FullModel;

    while (true) {
        // 文件夹选择对话框, 返回选中的目录路径
        const QString selected = QFileDialog::getExistingDirectory(this, tr("选择包含唯一inp文件的工作目录"), workingDirectory_);
        if (selected.isEmpty())
            return;

        const QDir directory(selected);
        QFileInfoList inputFiles;  // 创建列表,保存找到的inp文件信息
        const auto files = directory.entryInfoList(QDir::Files | QDir::Hidden);
        for (const QFileInfo &file : files) {
            if (file.suffix().compare(QStringLiteral("inp"), Qt::CaseInsensitive) == 0)
                inputFiles.append(file);  // 添加到列表
        }
        if (inputFiles.size() != 1) {
            QMessageBox::warning(this, tr("工作目录无效"),
                                 tr("工作目录中必须恰好包含一个inp文件.\n当前找到: %1 个.").arg(inputFiles.size()));
            continue;
        }

        const QFileInfo inputInfo = inputFiles.front();
        const QString inputPath = inputInfo.absoluteFilePath();  // 取inp绝对路径
        QString error;
        const QByteArray inputHash = DisplacementResultIO::fingerprint(inputPath, error);  // 计算inp文件指纹
        if (inputHash.isEmpty()) {
            QMessageBox::warning(this, tr("读取失败"), error);
            continue;
        }

        AbaqusInpReader reader;  // 创建Abaqus inp文件读取器
        auto readResult = reader.read(std::filesystem::path(inputPath.toStdWString()), mode);  // 读取inp文件
        for (const auto &warning : readResult.warnings)
            appendLog(QString::fromStdString(warning));
        if (!readResult.success()) {
            QMessageBox::warning(this, tr("模型读取失败"), QString::fromStdString(readResult.error));
            continue;
        }
        const QByteArray hashAfterRead = DisplacementResultIO::fingerprint(inputPath, error);
        if (hashAfterRead.isEmpty() || hashAfterRead != inputHash) {
            QMessageBox::warning(this, tr("模型读取失败"), tr("读取期间inp文件发生变化或无法访问, 请重新选择."));
            continue;
        }
        const auto built = vtkBuilder{}.build(readResult.model.mesh, readResult.model.kinematicCouplings);
        if (!built.success()) {
            QMessageBox::warning(this, tr("网格构建失败"), built.error);
            continue;
        }

        // 验证成功后才替换当前模型 取消或失败不会丢失已打开的模型
        sectionAction_->setChecked(false);
        delete sectionDialog_;
        sectionDialog_ = nullptr;
        workingDirectory_ = directory.absolutePath();  // 更新当前工作目录
        inputFilePath_ = inputPath;  // 保存inp文件绝对路径
        inputFingerprint_ = inputHash;  // 保存inp文件指纹
        meshOnlyPreview_ = meshOnly;  // 记录是否处于仅预览网格模式
        const auto resultBase = directory.filePath(inputInfo.completeBaseName());
        resultFilePath_ = meshOnlyPreview_ ? QString{} : resultBase + QStringLiteral(".results");
        legacyResultPath_ = meshOnlyPreview_ ? QString{} : resultBase + QStringLiteral(".displacement.csv");
        currentModel_ = std::move(readResult.model);  // 保存读取到的模型数据
        stepInfo_ = std::move(readResult.stepInfo);
        importWarnings_ = std::move(readResult.warnings);
        modelGrid_ = built.grid;  // 保存构建好的vtk网格数据
        resultGrid_ = nullptr;  // 清除原先保存的结果网格数据
        {
            const QSignalBlocker stepBlocker(stepCombo_);
            const QSignalBlocker fieldBlocker(fieldCombo_);
            const QSignalBlocker componentBlocker(componentCombo_);  // 屏蔽分量选择框信号
            const QSignalBlocker contourBlocker(contourCheck_);  // 屏蔽云图开关信号
            const QSignalBlocker legendBlocker(legendCheck_);  // 屏蔽图例开关信号
            const QSignalBlocker deformationBlocker(deformationCheck_);
            const QSignalBlocker autoBlocker(autoScaleCheck_);
            const QSignalBlocker scaleBlocker(deformationScale_);
            deformationCheck_->setChecked(false);
            autoScaleCheck_->setChecked(true);
            deformationScale_->setValue(1.0);
            stepCombo_->clear();
            fieldCombo_->clear();
            componentCombo_->clear();
            contourCheck_->setChecked(true);  // 云图开关默认开
            legendCheck_->setChecked(true);  // 图例开关默认开
        }  // 局部作用域, 打开新模型时临时屏蔽控件信号, 重置控件后自动恢复
        const auto existingResult = QFileInfo(resultFilePath_).isFile() ? resultFilePath_ : legacyResultPath_;
        switchWorkspace(Workspace::Preprocess);
        for (auto &view : views_) {
            view.contour = {};
            view.mesh->setMesh(modelGrid_, true, true);
        }
        {
            const QSignalBlocker block(modelStepCombo_);
            modelStepCombo_->clear();
            modelStepCombo_->setPlaceholderText(meshOnlyPreview_ ? tr("仅预览网格") : tr("未加载模型"));
            if (!meshOnlyPreview_) {
                for (const auto &step : currentModel_.steps)
                    modelStepCombo_->addItem(QString::fromStdString(step.name));
                modelStepCombo_->setCurrentIndex(0);
            }
        }
        refreshConditionSymbols();
        setWindowTitle(tr("CAEStudio — %1").arg(workingDirectory_));  // 更新窗口标题
        appendLog(tr("工作目录: %1").arg(workingDirectory_));  // 更新日志
        appendLog(tr("已加载模型: %1").arg(inputFilePath_));  // 更新日志
        if (QFileInfo(existingResult).isFile())
            appendLog(tr("已有结果文件 %1, 进入后处理时读取").arg(existingResult));
        return;
    }
}

bool MainWindow::loadSavedResults() {
    QString error;
    const QByteArray currentHash = DisplacementResultIO::fingerprint(inputFilePath_, error);
    if (currentHash.isEmpty() || currentHash != inputFingerprint_) {
        if (error.isEmpty())
            error = tr("INP 文件已被修改，请重新加载模型后再求解。");
        QMessageBox::warning(this, tr("结果读取失败"), error);
        return false;
    }
    if (resultGrid_)
        return true;

    if (QFileInfo(resultFilePath_).isFile()) {
        resultSteps_ = StepResultIO::load(resultFilePath_, currentModel_.mesh, inputFingerprint_, error);
    } else {
        displacementFingerprint_ = DisplacementResultIO::fingerprint(legacyResultPath_, error);
        if (!displacementFingerprint_.isEmpty()) {
            auto loaded = DisplacementResultIO::load(legacyResultPath_, modelGrid_, inputFingerprint_);
            if (!loaded.success()) {
                error = loaded.error;
            } else if (DisplacementResultIO::fingerprint(legacyResultPath_, error) != displacementFingerprint_) {
                error = tr("读取期间旧结果发生变化，请重新打开结果。");
            } else {
                const auto paths = ElasticResultPaths::forDisplacement(legacyResultPath_);
                legacyFrames_ = std::move(loaded.frames);
                auto nodal = ElasticResultIO::loadNodal(paths, currentModel_.mesh, legacyFrames_, displacementFingerprint_, error);
                const bool hasMaterial = !nodal.empty();
                const auto name = currentModel_.steps.size() == 1 ? currentModel_.steps.front().name : "Step-1";
                StepResult step{name, {true, false, hasMaterial, hasMaterial}, {}};
                for (std::size_t i = 0; i < legacyFrames_.size(); ++i) {
                    auto &frame = step.frames.emplace_back();
                    frame.nodal.time = legacyFrames_[i].time;
                    frame.nodal.displacements = std::move(legacyFrames_[i].displacements);
                    if (hasMaterial)
                        frame.material = {frame.nodal.time, std::move(nodal[i]), {}};
                }
                resultSteps_.push_back(std::move(step));
            }
        }
    }
    if (resultSteps_.empty()) {
        QMessageBox::warning(this, tr("结果读取失败"), error);
        return false;
    }

    resultGrid_ = vtkSmartPointer<vtkUnstructuredGrid>::New();
    resultGrid_->ShallowCopy(modelGrid_);
    {
        const QSignalBlocker block(stepCombo_);
        stepCombo_->clear();
        int lastWithResults = 0;
        for (const auto &step : resultSteps_) {
            stepCombo_->addItem(QString::fromStdString(step.name));
            if (!step.frames.empty())
                lastWithResults = stepCombo_->count() - 1;
        }
        const int current = stepCombo_->findText(modelStepCombo_->currentText());
        stepCombo_->setCurrentIndex(current >= 0 ? current : lastWithResults);
    }
    if (!showResultStep()) {
        resultGrid_ = nullptr;
        resultSteps_.clear();
        legacyFrames_.clear();
        displacementFingerprint_.clear();
        QMessageBox::warning(this, tr("结果读取失败"), tr("结果帧与网格尺寸不一致。"));
        return false;
    }
    for (const auto &view : views_)
        view.mesh->setMesh(resultGrid_, false, false);
    appendLog(tr("已读取 %1 个分析步的结果").arg(resultSteps_.size()));
    return true;
}

const StepResult *MainWindow::selectedStep() const {
    const int index = stepCombo_->currentIndex();  // 当前分析步下拉框选中的索引
    return index >= 0 && static_cast<std::size_t>(index) < resultSteps_.size() ? &resultSteps_[index] : nullptr;
}

const FieldResultFrame *MainWindow::selectedFrame() const {
    const auto *step = selectedStep();
    const auto index = static_cast<std::size_t>(frameSlider_->value());
    return step && index < step->frames.size() ? &step->frames[index] : nullptr;
}

bool MainWindow::showResultStep() {
    automaticScale_.reset();
    const auto *step = selectedStep();  // 获取当前选中的分析步结果
    if (!step)
        return false;
    playFramesButton_->setChecked(false);  // 取消播放按钮选中状态

    const auto frameCount = static_cast<int>(step->frames.size());  // 当前分析步的帧数
    const bool modal = frameCount > 0 && step->frames.front().frequency.has_value();
    const int initialFrame = modal ? 0 : frameCount - 1;
    {
        const QSignalBlocker sliderBlock(frameSlider_);  // 屏蔽滑块信号
        const QSignalBlocker numberBlock(frameNumber_);  // 屏蔽帧号输入框信号
        frameSlider_->setRange(0, std::max(0, frameCount - 1));  // 设置滑块范围
        frameSlider_->setValue(initialFrame);
        frameNumber_->setRange(1, std::max(1, frameCount));  // 设置帧号输入框范围
    }  // 信号屏蔽器局部生效
    frameCountLabel_->setText((modal ? tr("/ %1 阶") : tr("/ %1 帧")).arg(frameCount));
    playFramesButton_->setVisible(!modal);
    frameControls_->setVisible(modal || frameCount > 1);

    updateResultGroups();
    const bool success = showResultFrame(initialFrame);
    if (success && workspace_ == Workspace::Postprocess) {
        syncModelStepToResult();  // 同步结果分析步下拉框,确保与模型分析步一致
        refreshConditionSymbols();  // 刷新荷载和边界条件符号, 更新视口
    }
    return success;
}

void MainWindow::updateResultGroups() {
    const auto *step = selectedStep();
    const QSignalBlocker block(fieldCombo_);
    fieldCombo_->clear();
    if (step && step->fields.displacement) {
        const bool modal = !step->frames.empty() && step->frames.front().frequency.has_value();
        fieldCombo_->addItem(modal ? tr("U · 振型（质量归一化）") : tr("U · 位移"), QStringLiteral("U"));
    }
    if (step && step->fields.stress)
        fieldCombo_->addItem(tr("S · 应力"), QStringLiteral("S"));
    if (step && step->fields.strain)
        fieldCombo_->addItem(tr("E · 应变"), QStringLiteral("E"));
    if (step && step->fields.reaction)
        fieldCombo_->addItem(tr("RF · 支反力"), QStringLiteral("RF"));
    fieldCombo_->setEnabled(fieldCombo_->count() > 0);
    fieldCombo_->setCurrentIndex(fieldCombo_->count() > 0 ? 0 : -1);
    updateResultComponents();
    // 仅当新分析步缺少原结果量时，回退到该步的首个可用分量。
    const auto first = currentContour();
    for (auto &view : views_) {
        auto &settings = view.contour;
        if (fieldCombo_->count() && fieldCombo_->findData(settings.group) < 0) {
            settings.group = first.group;
            settings.array = first.array;
            settings.title = first.title;
        }
    }
    restoreResultControls();
}

void MainWindow::updateResultComponents() {
    const QSignalBlocker block(componentCombo_);
    componentCombo_->clear();
    const auto group = fieldCombo_->currentData().toString();
    if (group == QStringLiteral("U") || group == QStringLiteral("RF")) {
        const auto &names = group == QStringLiteral("U") ? vtkBuilder::displacementFields : vtkBuilder::reactionFields;
        componentCombo_->addItem(tr("幅值 |%1|").arg(group), QByteArray(names[0]));
        componentCombo_->setItemData(0, QStringLiteral("|%1|").arg(group), Qt::UserRole + 1);
        for (int axis = 1; axis <= 3; ++axis)
            componentCombo_->addItem(group + QString::number(axis), QByteArray(names[axis]));
    } else if (group == QStringLiteral("S") || group == QStringLiteral("E")) {
        const auto offset = group == QStringLiteral("E") ? 0 : 6;
        const auto components = {11, 22, 33, 12, 13, 23};
        int index = offset;
        for (const auto component : components)
            componentCombo_->addItem(group + QString::number(component), QByteArray(vtkBuilder::nodalFieldNames[index++]));
    }
    componentCombo_->setEnabled(componentCombo_->count() > 0);
    componentCombo_->setCurrentIndex(componentCombo_->count() > 0 ? 0 : -1);
}

bool MainWindow::showResultFrame(int index) {
    const auto *step = selectedStep();
    if (!step || !resultGrid_)
        return false;
    if (!(index == -1 && step->frames.empty()) && (index < 0 || static_cast<std::size_t>(index) >= step->frames.size()))
        return false;
    const FieldResultFrame empty;
    const auto &frame = index < 0 ? empty : step->frames[static_cast<std::size_t>(index)];
    if (!vtkBuilder::setDisplacements(resultGrid_, frame.nodal.displacements) ||
        !vtkBuilder::setReactions(resultGrid_, frame.nodal.reactions) ||
        !vtkBuilder::setNodalFields(resultGrid_, frame.material.nodes, step->fields))
        return false;
    const QSignalBlocker block(frameNumber_);
    frameNumber_->setValue(index + 1);
    if (frame.frequency) {
        frameTimeLabel_->setText(tr("第 %1 阶 · %2 Hz").arg(index + 1).arg(*frame.frequency, 0, 'g', 8));
        automaticScale_.reset();
    } else {
        frameTimeLabel_->setText(index < 0 ? QString{} : tr("步时间 t = %1").arg(frame.nodal.time, 0, 'g', 8));
    }
    updateDeformation();
    return true;
}

void MainWindow::updateDeformation() {
    // 首帧读入时视口仍显示前处理网格，待 switchWorkspace 完成切换再应用变形。
    if (workspace_ != Workspace::Postprocess || !resultGrid_)
        return;
    const auto *frame = selectedFrame();
    const bool available = frame && !frame->nodal.displacements.empty();
    bool enabled = available && deformationCheck_->isChecked();
    deformationCheck_->setEnabled(available);
    deformationCheck_->setToolTip(available ? tr("按当前帧的节点位移 U 显示变形") : tr("当前分析步没有节点位移 U"));
    if (enabled && autoScaleCheck_->isChecked()) {
        if (!automaticScale_) {
            const double factor = vtkBuilder::automaticDeformationScale(modelGrid_, *selectedStep(), frameSlider_->value());
            automaticScale_ = QString::number(factor, 'g', 6).toDouble();
        }
        const QSignalBlocker block(deformationScale_);
        deformationScale_->setValue(std::max(1e-8, *automaticScale_));
    }
    const double scale = enabled ? deformationScale_->value() : 0.0;
    if (!std::all_of(views_.cbegin(), views_.cend(), [scale](const View &view) { return view.mesh->setDeformation(scale); })) {
        const QSignalBlocker block(deformationCheck_);
        deformationCheck_->setChecked(false);
        enabled = false;
        for (const auto &view : views_)
            view.mesh->setDeformation(0.0);
        appendLog(tr("变形坐标无效，已恢复原始几何。请减小放大系数。"));
    }
    autoScaleCheck_->setEnabled(enabled);
    deformationScale_->setEnabled(enabled);
    unitScaleButton_->setEnabled(enabled);
    for (auto &view : views_)
        renderContour(view);
}

void MainWindow::onSolve() {
    if (meshOnlyPreview_ || solving_ || !modelGrid_ || resultFilePath_.isEmpty())
        return;  // 如果是网格预览模式/正在求解/vtk网格为空/没有设置结果文件路径, 则不求解直接返回
    const auto *step = currentModel_.primaryStep();
    if (!step) {
        appendLog(tr("模型缺少分析步"));
        return;
    }
    const auto type = step->type();
    QString selectedMethod = type == AnalysisType::ExplicitDynamics ? tr("显式中心差分法") : tr("Lanczos 模态分析 · 质量归一化");
    auto constraintMethod = LinearStaticConstraintMethod::Reduction;
    auto matrixStorage = linalg::MatrixStorage::Sparse;
    auto sparseMethod = linalg::SparseSolverMethod::EigenCholesky;
    if (type == AnalysisType::Frequency) {
        sparseMethod = preferredDirectSolver(currentModel_);
        selectedMethod += sparseMethod == linalg::SparseSolverMethod::Pardiso ? tr(" · MKL PARDISO") : tr(" · Eigen Cholesky");
    }
    playFramesButton_->setChecked(false);
    SolveSettingsDialog settings(importWarnings_, this);
    if (type == AnalysisType::Static) {
        const bool plastic = currentModel_.matDatabase.hasPlasticity();
        const bool pardiso = !plastic && linalg::PardisoSolver::available();
        settings.addStaticOptions(plastic, pardiso, pardiso && preferredDirectSolver(currentModel_) == linalg::SparseSolverMethod::Pardiso);
    } else {
        settings.setMethodLabel(selectedMethod);
    }
    if (settings.exec() != QDialog::Accepted)
        return;
    if (type == AnalysisType::Static) {
        if (settings.usePenalty())
            constraintMethod = LinearStaticConstraintMethod::Penalty;
        using SolverChoice = SolveSettingsDialog::SolverChoice;
        const auto solver = settings.solverChoice();
        if (solver == SolverChoice::Dense)
            matrixStorage = linalg::MatrixStorage::Dense;
        else if (solver == SolverChoice::NativeSparse)
            sparseMethod = linalg::SparseSolverMethod::NativePcg;
        else if (solver == SolverChoice::Pardiso)
            sparseMethod = linalg::SparseSolverMethod::Pardiso;
        selectedMethod = settings.staticMethodLabel();
        if (std::any_of(currentModel_.steps.begin(), currentModel_.steps.end(),
                        [](const AnalysisStep &s) { return s.type() == AnalysisType::Frequency; }))
            selectedMethod += tr(" + Lanczos 模态分析");
    }

    QString error;
    const QByteArray currentHash = DisplacementResultIO::fingerprint(inputFilePath_, error);  // 计算文件指纹
    if (currentHash.isEmpty()) {
        QMessageBox::warning(this, tr("无法求解"), error);
        return;
    }
    if (currentHash != inputFingerprint_) {
        QMessageBox::warning(this, tr("无法求解"), tr("inp文件已被修改, 请重新选择工作目录加载模型."));
        return;
    }

    solving_ = true;
    switchWorkspace(Workspace::Solve);
    updateActionStates();
#ifndef NDEBUG
    appendLog(tr("当前为 Debug 构建，大模型建议使用 Release 或 RelWithDebInfo。"));
#endif
    appendLog(tr("正在求解(%1)...").arg(selectedMethod));

    // 实例化监视器
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::resultReadyAt, this,
            [this, watcher](int index) { appendLog(watcher->resultAt(index)); });
    // 登记回调,当watcher发出finished信号时,执行回调函数(lambda)
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher] {
        watcher->deleteLater();
        // 更新界面和日志
        solving_ = false;
        updateActionStates();
    });

    // QtConcurrent::run()创建后台任务,将lambda提交给线程池
    // setFuture()让监视器跟踪任务
    watcher->setFuture(QtConcurrent::run([model = currentModel_, outputPath = resultFilePath_, inputHash = inputFingerprint_,
                                          constraintMethod, matrixStorage, sparseMethod](QPromise<QString> &progress) {
        try {
            QElapsedTimer timer;
            timer.start();
            const auto steps = solveSteps(model, constraintMethod, matrixStorage, sparseMethod,
                                          [&](const std::string &stepName, double seconds) {
                                              progress.addResult(tr("%1 完成 · %2 秒").arg(QString::fromStdString(stepName))
                                                                     .arg(seconds, 0, 'f', 2));
                                          });
            QString error;
            if (!StepResultIO::save(outputPath, model.mesh, steps, inputHash, error)) {
                progress.addResult(error);
                return;
            }
            QStringList messages;
            for (const auto &result : steps) {
                if (result.frames.empty() || !result.frames.front().frequency)
                    continue;
                QStringList values;
                for (const auto &frame : result.frames)
                    values << QString::number(*frame.frequency, 'g', 8);
                messages << tr("%1 · 各阶固有频率 (Hz)  %2").arg(QString::fromStdString(result.name), values.join(", "));
            }
            messages << tr("分析步结果已保存到 %1 · 求解及保存共 %2 秒").arg(outputPath).arg(timer.elapsed() / 1000.0, 0, 'f', 2);
            progress.addResult(messages.join('\n'));
        } catch (const std::exception &error) {
            progress.addResult(QString::fromUtf8(error.what()));
        }
    }));
    // 等后台lambda返回后,watcher发出finished信号
    // Qt在界面线程执行完成回调
}
