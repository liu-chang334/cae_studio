#include "MainWindow.h"
#include "MinimalUi.h"
#include "PartModule.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QEventLoop>
#include <QFileDialog>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
const QString projectFilter = QStringLiteral("CAEStudio 工程 (*.caeproj)");
}

void MainWindow::setupNative() {
    auto *file = menuBar()->actions().first()->menu();
    auto *first = file->actions().first();
    auto addFile = [&](QString key, QString text, QString shortcut, auto fn) {
        auto *a = new QAction(text, this);
        a->setObjectName("project." + key);
        a->setShortcut(QKeySequence(shortcut));
        connect(a, &QAction::triggered, this, fn);
        file->insertAction(first, a);
    };
    addFile("open", tr("打开工程…"), "Ctrl+Alt+O", [this] { openProject(); });
    addFile("save", tr("保存工程"), "Ctrl+Alt+S", [this] { saveProject(false); });
    addFile("as", tr("工程另存为…"), "Ctrl+Alt+Shift+S", [this] { saveProject(true); });
    file->insertSeparator(first);
    auto *menu = menuBar()->addMenu(tr("有限元"));
    studyBar_ = new QToolBar(centralWidget());
    studyBar_->setMovable(false);
    studyBar_->setStyleSheet("QToolBar{background:#f5f8fc;border:0;border-bottom:1px solid #bfccda;padding:4px;spacing:7px}"
                             "QToolButton{background:white;border:1px solid #a8bbcd;border-radius:3px;padding:4px 10px;color:#184166}"
                             "QToolButton:hover{background:#e3f1ff;border-color:#4183bb} QLabel{color:#345775;padding-left:8px;}");
    static_cast<QVBoxLayout *>(centralWidget()->layout())->insertWidget(1, studyBar_);
    auto command = [&](int module, QString key, QString title) {
        auto *a = menu->addAction(title, this, [this, key] { activateStudy(key); });
        a->setObjectName("native." + key);
        auto *button = new QToolButton;
        button->setDefaultAction(a);
        studyBar_->addWidget(button)->setData(module);
    };
    command(Property, "property", tr("材料与实体截面…"));
    command(Assembly, "assembly", tr("管理实例…"));
    command(Step, "step", tr("静力步…"));
    command(Load, "fixed", tr("固定面…"));
    command(Load, "displacement", tr("指定位移…"));
    command(Load, "pressure", tr("均布面压力…"));
    command(Mesh, "mesh", tr("种子与划分…"));
    command(Job, "backend", tr("求解器…"));
    command(Job, "submit", tr("提交作业"));
    studyHint_ = new QLabel;
    studyHint_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    studyBar_->addWidget(studyHint_);
    menu->addAction(viewResultsAction_);
    const QStringList icons = {"model", "block", "analysis-steps", "show-loads", "select-element", "solve"};
    for (int m = Property; m <= Job; ++m) {
        auto *item = new QTreeWidgetItem(partRoot_);
        item->setIcon(0, loadUiIcon(":/icons/" + icons[m - 1] + ".svg"));
        item->setData(0, Qt::UserRole + 2, m);
        studyItems_.append(item);
    }
    parts_->confirmProject = [this] { return confirmProject(); };
    connect(parts_, &PartModule::documentReplaced, this, [this] {
        invalidateNative(true);
        project_ = {};
        projectPath_.clear();
        projectDirty_ = false;
        jobStatus_.clear();
        module_ = Part;
    });
    connect(parts_, &PartModule::changed, this, [this] {
        if (native_ && meshedSolid_ != parts_->solid())
            invalidateNative(true);
        refreshProject();
    });
}

void MainWindow::activateStudy(const QString &command) {
    if (solving_)
        return;
    if (command == "submit") {
        if (!native_)
            appendLog(tr("作业未提交，请先在网格模块划分部件。"));
        else
            submitNative();
    } else
        editStudy(command);
    refreshProject();
}

void MainWindow::selectModule(int module) {
    if (solving_)
        return;
    if (module == Visualization) {
        if (hasResults())
            showResultOptions();
        else
            appendLog(tr("没有当前模型的有效结果，请先求解。"));
    } else if (module == Input) {
        if (modelGrid_ && !native_)
            switchWorkspace(Workspace::Preprocess);
        else
            onOpenFile();
    } else {
        const bool useGrid = native_ && (module == Mesh || module == Job);
        switchWorkspace(useGrid ? Workspace::Preprocess : Workspace::Part);
        module_ = module;
    }
    syncWorkbench();
}

void MainWindow::refreshProject() {
    if (!studyBar_ || studyItems_.size() != 6)
        return;
    const auto &s = project_.study;
    const auto pending = tr("待定义");
    const auto region = [](const std::string &name) { return name.empty() ? tr("未选择") : QString::fromStdString(name); };
    const auto loading = region(s.fixed) + "  →  " + region(s.driven) +
                         (s.driven.empty() ? QString{}
                          : s.pressure     ? tr("  %1 MPa").arg(s.magnitude)
                                           : tr("  U%1 = %2 mm").arg(s.direction).arg(s.displacement));
    const QStringList state = {
        project_.section ? tr("Section-1 · E %1 MPa · ν %2").arg(s.elastic.youngModulus).arg(s.elastic.poissonRatio) : pending,
        project_.instance ? tr("Instance-1 · 恒等变换") : pending,
        project_.step ? tr("Static-1 · 小变形") : pending,
        loading,
        native_ ? tr("%1 节点 · %2 单元 · 最小体积 %3 mm³ · 最大边长比 %4")
                      .arg(native_->mesh.nodes.size())
                      .arg(native_->mesh.elements.size())
                      .arg(native_->minVolume)
                      .arg(native_->maxAspect)
                : tr("待划分 · 种子 %1 mm").arg(s.seed),
        project_.backend + " · " +
            (solving_               ? tr("运行中")
             : jobStatus_.isEmpty() ? tr("未提交")
                                    : jobStatus_)};
    for (int i = 0; i < state.size(); ++i) {
        auto *item = studyItems_[i];
        const auto label = moduleCombo_->itemText(i + 1).section(" · ", 0, 0);
        item->setText(0, label + "  " + (i == Job - 1 ? state[i].section(" · ", -1) : state[i].section(" · ", 0, 0)));
        item->setToolTip(0, state[i]);
        item->setHidden(!parts_->parameters());
    }
    for (auto *a : studyBar_->actions())
        if (a->data().isValid())
            a->setVisible(a->data().toInt() == module_);
    const bool active = module_ >= Property && module_ <= Job;
    studyBar_->setVisible(active);
    studyBar_->setEnabled(!solving_);
    if (active) {
        studyHint_->setText(state.at(module_ - 1));
        studyHint_->setToolTip(state.at(module_ - 1));
        if (!parts_->parameters())
            prompt_->setText(tr("请在部件模块创建一个长方体，可切除一个 Z 向通孔。"));
        else if (module_ == Load)
            prompt_->setText(tr("单击几何面后指定固定或加载区域。指定位移和压力共用一个加载区域，最新设置生效。"));
        else if (module_ == Job)
            prompt_->setText(native_ ? tr("提交后在消息区查看求解器、迭代次数和残差。") : tr("请先划分网格。"));
    }
    if (module_ != Input && (!projectPath_.isEmpty() || projectDirty_))
        setWindowTitle("CAEStudio — " + (projectPath_.isEmpty() ? tr("未命名工程") : QFileInfo(projectPath_).fileName()) +
                       (projectDirty_ ? " *" : ""));
}

bool MainWindow::confirmProject() {
    if (solving_)
        return false;
    if (!projectDirty_)
        return true;
    const auto choice = QMessageBox::question(this, tr("保存工程"), tr("工程的分析设置已修改，是否保存工程？"),
                                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    return choice == QMessageBox::Discard || (choice == QMessageBox::Save && saveProject(false));
}

bool MainWindow::saveProject(bool choose) {
    if (solving_ || !parts_->parameters()) {
        appendLog(tr("保存工程需要单一部件且作业已结束。"));
        return false;
    }
    auto path = projectPath_;
    if (choose || path.isEmpty()) {
        path = QFileDialog::getSaveFileName(this, tr("保存工程"), path.isEmpty() ? "Model-1.caeproj" : path, projectFilter);
        if (path.isEmpty())
            return false;
        if (!path.endsWith(".caeproj", Qt::CaseInsensitive)) {
            path += ".caeproj";
            if (QFileInfo::exists(path) && QMessageBox::question(this, tr("另存为"), tr("覆盖 %1？").arg(path)) != QMessageBox::Yes)
                return false;
        }
    }
    try {
        project_.name = parts_->partName();
        project_.part = *parts_->parameters();
        project_.meshed = native_.has_value();
        project_.save(path);
        projectPath_ = path;
        projectDirty_ = false;
        parts_->markSaved();
        appendLog(tr("已保存工程 %1").arg(path));
        syncWorkbench();
        return true;
    } catch (const std::exception &e) {
        appendLog(tr("保存失败 · ") + QString::fromUtf8(e.what()));
        return false;
    }
}

void MainWindow::openProject() {
    if (solving_)
        return;
    auto path = QFileDialog::getOpenFileName(this, tr("打开工程"), projectPath_, projectFilter);
    if (!path.isEmpty())
        loadProject(path);
}

bool MainWindow::loadProject(const QString &path) {
    if (solving_)
        return false;
    try {
        auto project = NativeProject::load(path);
        auto solid = std::make_shared<cad::Solid>(cad::build(project.part));
        std::optional<cae::PartMesh> mesh;
        if (project.meshed)
            mesh = project.part.holes.empty() ? cae::blockMesh(project.part, project.study.seed)
                                              : cae::plateMesh(*solid, project.study.seed, project.study.chord);
        if (!parts_->confirmClose())
            return false;
        switchWorkspace(Workspace::Part);
        parts_->restoreProject(project.name, project.part, solid);
        project_ = std::move(project);
        projectPath_ = path;
        if (mesh)
            displayMesh(std::move(*mesh));
        jobStatus_ = tr("待复算");
        projectDirty_ = false;
        syncWorkbench();
        appendLog(tr("已打开工程 %1 · 结果待复算").arg(path));
        if (!project_.lastReport.isEmpty())
            appendLog(tr("历史作业 · ") + project_.lastReport);
        return true;
    } catch (const std::exception &e) {
        appendLog(tr("工程打开失败 · ") + QString::fromUtf8(e.what()));
        return false;
    }
}

// Release self-check. Use the same project loader, worker and VTK contour path as a desktop submission.
int MainWindow::checkProject(const QString &path) {
    setAttribute(Qt::WA_DontShowOnScreen);
    resultDialog_->setAttribute(Qt::WA_DontShowOnScreen);
    show();
    QApplication::processEvents();
    if (!QFile::exists(":/icons/contour.svg") || !loadProject(path) || !native_)
        return 10;
    submitNative();
    if (!solving_)
        return 11;
    QEventLoop loop;
    connect(solveAction_, &QAction::enabledChanged, &loop, &QEventLoop::quit);
    QTimer::singleShot(60000, &loop, &QEventLoop::quit);
    loop.exec();
    if (solving_ || workspace_ != Workspace::Postprocess || !resultGrid_ || resultSteps_.size() != 1)
        return 12;
    const auto &report = resultSteps_.front().report;
    if (report.backend != project_.backend || !(report.relative < 1e-9))
        return 13;
    for (QString group : {"U", "RF", "S"}) {
        fieldCombo_->setCurrentIndex(fieldCombo_->findData(group));
        QApplication::processEvents();
        if (currentContour().group != group || !currentContour().visible || currentContour().array.isEmpty())
            return 14;
    }
    return 0;
}
