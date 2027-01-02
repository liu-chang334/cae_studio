#include "MainWindow.h"
#include "MinimalUi.h"
#include "NativeDeck.h"
#include "PartModule.h"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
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
    addFile("new", tr("新建工程"), "Ctrl+Alt+N", [this] { parts_->newDocument(); });
    addFile("open", tr("打开工程…"), "Ctrl+Alt+O", [this] { openProject(); });
    addFile("save", tr("保存工程"), "Ctrl+Alt+S", [this] { saveProject(false); });
    addFile("as", tr("工程另存为…"), "Ctrl+Alt+Shift+S", [this] { saveProject(true); });
    file->insertSeparator(first);
    auto command = [&](int module, QString key, QString title) {
        auto *a = new QAction(title, this);
        connect(a, &QAction::triggered, this, [this, key, module] {
            if (module_ != module && key != "writeInput")
                selectModule(module);
            activateStudy(key);
        });
        a->setObjectName("native." + key);
        commands_.insert(key, a);
        a->setProperty("module", module);
    };
    command(Property, "property", tr("创建或编辑材料…"));
    command(Property, "section", tr("创建或编辑实体截面…"));
    command(Property, "assign", tr("赋予截面…"));
    command(Property, "property.manager", tr("材料管理器…"));
    command(Property, "section.manager", tr("截面管理器…"));
    command(Assembly, "assembly.manager", tr("实例管理器…"));
    command(Step, "step.manager", tr("分析步管理器…"));
    command(Assembly, "assembly", tr("创建或编辑实例…"));
    command(Step, "step", tr("静力步…"));
    for (QString id : {"set", "surface"}) {
        auto label = id == "set" ? tr("集合") : tr("表面");
        command(Load, id, tr("创建") + label + "…");
        command(Load, id + ".manager", label + tr("管理器…"));
    }
    command(Load, "fixed", tr("创建边界条件…"));
    command(Load, "fixed.manager", tr("边界条件管理器…"));
    command(Load, "pressure.manager", tr("载荷管理器…"));
    command(Load, "displacement", tr("指定位移…"));
    command(Load, "pressure", tr("均布面压力…"));
    command(Mesh, "mesh", tr("全局种子…"));
    command(Mesh, "controls", tr("网格控制…"));
    command(Mesh, "element", tr("单元类型…"));
    command(Mesh, "generate", tr("生成网格"));
    command(Mesh, "verify", tr("验证网格"));
    command(Mesh, "deleteMesh", tr("删除网格…"));
    command(Job, "createJob", tr("创建作业…"));
    command(Job, "jobs", tr("作业管理器…"));
    command(Job, "backend", tr("编辑作业…"));
    command(Job, "monitor", tr("监视…"));
    command(Job, "results", tr("查看结果"));
    command(Job, "writeInput", tr("写出输入文件…"));
    command(Job, "dataCheck", tr("数据检查"));
    command(Job, "submit", tr("提交作业"));
    command(Visualization, "query", tr("区域查询与平衡…"));
    setupCommands();
    setupObjects();
    parts_->allowRemoval = [this](QString role) {
        QStringList names;
        for (auto &r : project_.study.regions)
            if (r.roles.contains(role) && project_.study.bound(r))
                names << r.name;
        return names.empty() ||
               QMessageBox::question(this, tr("区域引用"), tr("删除后 %1 将失效，须手动重选。继续？").arg(names.join(", ")),
                                     QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes;
    };
    parts_->directory = [this] { return browserPath_; };
    parts_->projectOwnsChanges = [this] { return projectDirty_ || !projectPath_.isEmpty(); };
    parts_->confirmProject = [this] { return confirmProject(); };
    connect(parts_, &PartModule::documentReplaced, this, [this] {
        if (pick_)
            finishPick(false);
        invalidateNative(true);
        project_ = {};
        documentId_ = cae::newId();
        activeRun_.clear();
        projectPath_.clear();
        savedModel_ = {};
        projectDirty_ = false;
        jobStatus_.clear();
        runLog_.clear();
        submittedRevision_ = 0;
        switchWorkspace(Workspace::Part);
        module_ = Part;
    });
    connect(parts_, &PartModule::changed, this, [this] {
        if (parts_->parameters()) {
            project_.study.owner = parts_->ownerId();
            project_.study.hole = parts_->holeId();
        }
        if (!savedModel_.isEmpty())
            refreshDirty();
        if (native_ && meshedSolid_ != parts_->solid())
            invalidateNative(true);
        refreshProject();
    });
}

void MainWindow::activateStudy(const QString &command) {
    if (pick_)
        return;
    if (command == "query") {
        queryRegion();
        return;
    }
    if (command == "writeInput") {
        auto input = nativeInput();
        if (!input.model) {
            appendLog(tr("无法写出 · ") + input.issues.front().second);
            showJobs(false);
            return;
        }
        auto path = QFileDialog::getSaveFileName(this, tr("写出求解输入"), browserPath_ + "/Model-1.inp", tr("输入文件 (*.inp)"),
                                                 nullptr, QFileDialog::DontConfirmOverwrite);
        if (path.isEmpty())
            return;
        if (!path.endsWith(".inp", Qt::CaseInsensitive))
            path += ".inp";
        try {
            auto p = project_;
            p.name = parts_->partName();
            p.part = *parts_->parameters();
            cae::writeInput(path, p, *native_);
            appendLog(tr("已写出输入 · ") + path);
        } catch (const std::exception &e) {
            appendLog(tr("输入写出失败 · ") + QString::fromUtf8(e.what()));
        }
        return;
    }
    if (command == "dataCheck") {
        auto result = nativeInput();
        appendLog(result.description());
        showJobs(false);
        return;
    }
    if (command == "monitor" || command == "jobs") {
        showJobs(command == "monitor");
        return;
    }
    if (solving_)
        return;
    if (command == "set" || command == "surface" || command == "set.manager" || command == "surface.manager") {
        if (command.endsWith(".manager"))
            regionManager(command.startsWith("surface"));
        else
            regionDraft(command == "surface");
        return;
    }
    if (command == "results") {
        if (native_ && hasResults()) {
            if (jobs_)
                jobs_->hide();
            selectModule(Visualization);
        } else
            appendLog(tr("请先提交作业并等待完成。"));
    } else if (command == "fixed.manager" || command == "pressure.manager")
        conditionManager(command == "pressure.manager");
    else if (command.endsWith(".manager"))
        manageObject(command.section(".", 0, 0));
    else if (command == "submit")
        submitNative();
    else
        editStudy(command);
    refreshProject();
}

void MainWindow::selectModule(int module) {
    if (solving_)
        return;
    if (module == Interaction || module == Optimization || module == Sketch ||
        (moduleCombo_->findData(module) < 0 && module != Input)) {
        syncWorkbench();
        return;
    }
    if (pick_)
        finishPick(false);
    if (module == Visualization && hasResults()) {
        if (switchWorkspace(Workspace::Postprocess))
            contourCheck_->setChecked(true);
    } else {
        const bool useGrid = (native_ && (module == Mesh || module == Job)) || (module == Input && modelGrid_ && !native_);
        if (switchWorkspace(useGrid ? Workspace::Preprocess : Workspace::Part))
            module_ = module;
    }
    syncWorkbench();
}

void MainWindow::refreshProject() {
    if (toolPages_.isEmpty())
        return;
    const auto &s = project_.study;
    const auto pending = tr("待定义");
    const auto loading = tr("区域 %1 · 条件 %2").arg(s.regions.size()).arg(s.conditions.size());
    const QMap<int, QString> state = {
        {Property, project_.assigned
                       ? project_.sectionName + tr(" · E %1 MPa · ν %2").arg(s.elastic.youngModulus).arg(s.elastic.poissonRatio)
                       : pending},
        {Assembly, project_.instance ? project_.instanceName + tr(" · 恒等变换") : pending},
        {Step, project_.step ? project_.stepName + tr(" · 小变形") : pending},
        {Load, loading},
        {Mesh, native_ ? tr("%1 节点 · %2 单元 · 最小体积 %3 mm³ · 最大边长比 %4")
                             .arg(native_->mesh.nodes.size())
                             .arg(native_->mesh.elements.size())
                             .arg(native_->minVolume)
                             .arg(native_->maxAspect)
                       : tr("待划分 · 种子 %1 mm").arg(s.seed)},
        {Job, project_.backend + " · " +
                  (solving_               ? tr("运行中")
                   : jobStatus_.isEmpty() ? tr("未提交")
                                          : jobStatus_)}};
    syncJobs();
    syncObjects();
    drawConditions(project_.study);
    if (state.contains(module_)) {
        prompt_->setText(state.value(module_));
        if (!parts_->parameters())
            prompt_->setText(tr("请在部件模块创建一个长方体，可切除一个 Z 向通孔。"));
        else if (module_ == Property && !project_.assigned)
            prompt_->setText(!project_.material  ? tr("创建各向同性材料。")
                             : !project_.section ? tr("创建均质实体截面，引用已建材料。")
                                                 : tr("请选择赋予截面，并在视口选择整个实体。"));
        else if (module_ == Load)
            prompt_->setText(tr("可创建集合、表面或直接选面定义条件。"));
        else if (module_ == Job)
            prompt_->setText(native_ ? tr("提交后在消息区查看求解器、迭代次数和残差。") : tr("请先划分网格。"));
    }
    syncCommands();
    if (pick_)
        updatePick();
    if (module_ == Visualization && !hasResults())
        prompt_->setText(tr("暂无有效结果，请在作业模块提交求解。"));
    if (module_ != Input && (native_ || workspace_ == Workspace::Part) && (!projectPath_.isEmpty() || projectDirty_))
        setWindowTitle("CAEStudio — " + (projectPath_.isEmpty() ? tr("未命名工程") : QFileInfo(projectPath_).fileName()) +
                       (projectDirty_ ? " *" : ""));
}

bool MainWindow::confirmProject() {
    if (solving_)
        return false;
    if (!projectDirty_)
        return true;
    const auto choice = QMessageBox::question(
        this, tr("保存工程"), resultDirty_ ? tr("当前计算结果尚未保存。保存工程及结果？") : tr("工程已修改，是否保存为 .caeproj？"),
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
        path = QFileDialog::getSaveFileName(this, tr("保存工程"), path.isEmpty() ? browserPath_ + "/Model-1.caeproj" : path,
                                            projectFilter);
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
        if (native_ && hasResults()) {
            cae::saveResults(path, project_, *native_, successful_, resultSteps_);
            resultDirty_ = false;
            if (jobStatus_.contains(tr("结果未保存")))
                jobStatus_ = tr("完成 · 已保存");
        } else
            project_.save(path);
        projectPath_ = path;
        savedModel_ = modelState();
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
    auto path =
        QFileDialog::getOpenFileName(this, tr("打开工程"), projectPath_.isEmpty() ? browserPath_ : projectPath_, projectFilter);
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
        parts_->restoreProject(project.name, project.part, solid, project.study.owner, project.study.hole);
        project_ = std::move(project);
        projectPath_ = path;
        if (mesh)
            displayMesh(std::move(*mesh));
        runLog_ = project_.lastReport.isEmpty() ? QString{} : tr("历史作业 · ") + project_.lastReport;
        jobStatus_ = project_.lastReport.isEmpty() ? tr("未提交") : tr("待复算");
        if (native_ && !project_.result.isEmpty()) {
            auto saved = cae::recoverResults(path, project_, *native_);
            jobStatus_ = saved.status;
            if (saved.model) {
                currentModel_ = std::move(*saved.model);
                stepInfo_.assign(1, {});
                stepInfo_[0].localLoads = currentModel_.steps.front().pressures.size();
                stepInfo_[0].localBoundaries = currentModel_.steps.front().boundaries.size();
                resultSteps_ = std::move(saved.steps);
                successful_ = saved.run;
                restoredResult_ = true;
                submittedRevision_ = revision_;
                runLog_ = tr("已验证结果 · ") + successful_.id + "\n" + QString::fromStdString(resultSteps_.front().report.summary());
                rebuildInputTree();
            } else
                runLog_ = jobStatus_ + "\n" + runLog_;
        }
        savedModel_ = modelState();
        projectDirty_ = resultDirty_ = false;
        updateActionStates();
        syncWorkbench();
        appendLog(tr("已打开工程 %1 · %2").arg(path, jobStatus_));
        if (!project_.lastReport.isEmpty())
            appendLog(tr("历史作业 · ") + project_.lastReport);
        return true;
    } catch (const std::exception &e) {
        appendLog(tr("工程打开失败 · ") + QString::fromUtf8(e.what()));
        return false;
    }
}

// Release self-check. Use the same project loader, worker and VTK contour path as a desktop submission.
int MainWindow::checkProject(const QString &path, bool restoreOnly) {
    setAttribute(Qt::WA_DontShowOnScreen);
    resultDialog_->setAttribute(Qt::WA_DontShowOnScreen);
    show();
    QApplication::processEvents();
    if (!QFile::exists(":/icons/contour.svg") || !loadProject(path) || !native_)
        return 10;
    if (restoreOnly) {
        if (!hasResults() || solveStarts_ != 0 || successful_.id.isEmpty())
            return 15;
        selectModule(Job);
    } else {
        submitNative();
        if (!solving_)
            return 11;
        QEventLoop loop;
        connect(solveAction_, &QAction::enabledChanged, &loop, &QEventLoop::quit);
        QTimer::singleShot(60000, &loop, &QEventLoop::quit);
        loop.exec();
        if (solveStarts_ != 1 || resultDirty_ == false)
            return 12;
    }
    if (solving_ || module_ != Job || !commands_["results"]->isEnabled())
        return 12;
    commands_["results"]->trigger();
    if (solving_ || workspace_ != Workspace::Postprocess || !resultGrid_ || resultSteps_.size() != 1)
        return 12;
    const auto &report = resultSteps_.front().report;
    if (report.backend != project_.backend || !(report.relative < 1e-9))
        return 13;
    for (QString group : {"U", "RF", "S", "E"}) {
        fieldCombo_->setCurrentIndex(fieldCombo_->findData(group));
        QApplication::processEvents();
        if (currentContour().group != group || !currentContour().visible || currentContour().array.isEmpty())
            return 14;
    }
    return restoreOnly && solveStarts_ ? 16 : 0;
}
