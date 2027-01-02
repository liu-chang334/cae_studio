#include "MainWindow.h"
#include "MeshViewport.h"
#include "MinimalUi.h"
#include "PartModule.h"
#include "PartViewport.h"
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QLabel>
#include <QMenuBar>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <vtkCamera.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>

QAction *MainWindow::placeholder(QString key, QString title) {
    auto *a = new QAction(loadUiIcon(":/icons/model.svg"), title, this);
    a->setObjectName("reserved." + key);
    a->setEnabled(false);
    a->setToolTip(title + tr(" · 暂未实现"));
    a->setStatusTip(a->toolTip());
    return a;
}

void MainWindow::setupCommands() {
    auto *tools = findChild<QMenu *>("ToolsMenu");
    auto *models = findChild<QMenu *>("ModelMenu");
    auto *common = findChild<QToolBar *>("CommonToolbar");
    auto *sim = findChild<QToolBar *>("AnalysisToolbar");
    auto action = [this](QString id) { return findChild<QAction *>(id); };
    common->insertAction(openAction_, action("project.open"));
    common->insertAction(openAction_, action("project.save"));
    action("project.open")->setIcon(loadUiIcon(":/icons/folder.svg"));
    action("project.save")->setIcon(loadUiIcon(":/icons/save.svg"));
    models->addAction(tr("Model-1 · 部件"), this, [this] { selectModule(Part); })->setObjectName("model.native");
    models->addAction(tr("已导入模型 · INP"), this, [this] { selectModule(Input); })->setObjectName("model.input");
    models->addAction(placeholder("copy", tr("复制模型")));
    browserPath_ = QDir::currentPath();
    auto *directory = new QToolButton;
    directory->setObjectName("WorkingDirectory");
    directory->setMaximumWidth(210);
    auto update = [this, directory] {
        directory->setText(tr("工作目录  ") +
                           directory->fontMetrics().elidedText(QDir::toNativeSeparators(browserPath_), Qt::ElideLeft, 134));
        directory->setToolTip(browserPath_ + tr("\n仅改变文件对话框的起始位置，已导入模型和结果路径保持不变。"));
    };
    update();
    connect(directory, &QToolButton::clicked, this, [this, update] {
        auto path = QFileDialog::getExistingDirectory(this, tr("设置工作目录"), browserPath_);
        if (!path.isEmpty()) {
            browserPath_ = path;
            update();
        }
    });
    common->addWidget(directory);
    filter_ = new QComboBox;
    filter_->setObjectName("PickFilter");
    filter_->setAccessibleName(tr("选择过滤器"));
    for (auto [key, name] : QList<QPair<QString, QString>>{{"face", tr("几何面")},
                                                           {"element", tr("单元")},
                                                           {"node", tr("节点")},
                                                           {"edge", tr("边")},
                                                           {"vertex", tr("顶点")},
                                                           {"body", tr("实体")}})
        filter_->addItem(name, key);
    common->addWidget(filter_);
    connect(filter_, &QComboBox::activated, this, [this](int i) {
        if (filter_->itemData(i) == "element")
            pickElementAction_->trigger();
        if (filter_->itemData(i) == "node")
            pickNodeAction_->trigger();
    });
    common->addWidget(findChild<QComboBox *>("PartStyle"));
    connect(parts_, &PartModule::orientRequested, this, [this](int i) {
        if (workspace_ == Workspace::Part) {
            parts_->findChild<PartViewport *>()->orient(i);
            return;
        }
        auto *window = views_[activeView_].mesh->renderWindow();
        auto *renderer = window->GetRenderers()->GetFirstRenderer();
        auto *camera = renderer->GetActiveCamera();
        constexpr double directions[][3] = {{1, -1.45, 1}, {0, -1, 0}, {0, 0, 1}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, 0, -1}};
        camera->SetFocalPoint(0, 0, 0);
        camera->SetPosition(directions[i][0], directions[i][1], directions[i][2]);
        camera->SetViewUp(0, (i == 2 || i == 6) ? 1 : 0, (i == 2 || i == 6) ? 0 : 1);
        renderer->ResetCamera();
        renderer->ResetCameraClippingRange();
        window->Render();
        syncCameras();
    });
    insertToolBarBreak(partBar_);
    for (int i : {-1, 1, 2}) {
        auto *a = partBar_->addAction(loadUiIcon((i == 2 || i == 6) ? ":/icons/iso.svg" : ":/icons/fit.svg"), i == 2   ? tr("旋转 15°")
                                                                                                              : i == 1 ? tr("放大")
                                                                                                                       : tr("缩小"));
        a->setObjectName((i == 2 || i == 6) ? "view.rotate" : i == 1 ? "view.zoomIn" : "view.zoomOut");
        connect(a, &QAction::triggered, this, [this, i] {
            QVTKOpenGLNativeWidget *canvas = views_[activeView_].mesh;
            if (workspace_ == Workspace::Part)
                canvas = parts_->findChild<PartViewport *>();
            auto *window = canvas->renderWindow();
            auto *renderer = window->GetRenderers()->GetFirstRenderer();
            auto *camera = renderer->GetActiveCamera();
            if (i == 2)
                camera->Azimuth(15);
            else
                camera->Zoom(i == 1 ? 1.25 : .8);
            renderer->ResetCameraClippingRange();
            window->Render();
            if (workspace_ != Workspace::Part)
                syncCameras();
        });
    }
    sim->addActions({showLoadsAction_, showBoundariesAction_});
    tools->addActions({action("part.query"), pickElementAction_, pickNodeAction_, sectionAction_});
    tools->addAction(placeholder("script", tr("脚本解释器")));
    for (auto *menu : menuBar()->findChildren<QMenu *>())
        menu->setToolTipsVisible(true);
    auto page = [this](int id, QList<ToolGroup> groups) {
        auto *widget = makeModuleToolbox(groups);
        toolPages_[id] = widget;
        tools_->addWidget(widget);
    };
    auto family = [&](int id, QString title, QList<QAction *> actions) {
        auto *menu = new QMenu(title, menuBar());
        menuBar()->insertMenu(tools->menuAction(), menu);
        menu->setToolTipsVisible(true);
        menu->addActions(actions);
        menus_[id].append(menu);
    };
    auto command = [&](QString key, QString icon) {
        auto *a = commands_.value(key);
        a->setIcon(loadUiIcon(":/icons/" + icon + ".svg"));
        return a;
    };
    for (QString key : {"set", "surface"}) {
        auto menu = tools->addMenu(key == "set" ? tr("集合") : tr("表面"));
        menu->addActions({command(key, "select-element"), command(key + ".manager", "analysis-steps")});
    }
    auto *block = action("part.block");
    page(Part, {{tr("部件"), {action("part.part"), action("part.query")}},
                {tr("形状"), {block, action("part.hole")}},
                {tr("特征"), {action("part.edit"), action("part.remove")}}});
    auto *fly = toolPages_[Part]->findChild<QToolButton *>("tool.part.block");
    auto *menu = new QMenu(fly);
    menu->setToolTipsVisible(true);
    menu->addActions({block, action("part.cylinder"), action("part.sphere")});
    for (auto [key, text] : QList<QPair<QString, QString>>{
             {"sketch", tr("草图")}, {"extrude", tr("任意拉伸")}, {"revolve", tr("旋转成形")}, {"sweep", tr("扫掠")}}) {
        auto *a = placeholder(key, text);
        menus_[Part][1]->addAction(a);
        menu->addAction(a);
    }
    fly->setPopupMode(QToolButton::MenuButtonPopup);
    fly->setMenu(menu);
    auto *hold = new QTimer(fly);
    hold->setSingleShot(true);
    hold->setInterval(420);
    connect(fly, &QToolButton::pressed, hold, qOverload<>(&QTimer::start));
    connect(fly, &QToolButton::released, hold, &QTimer::stop);
    connect(hold, &QTimer::timeout, fly, [fly] {
        if (fly->isDown() && !fly->menu()->isVisible()) {
            fly->setDown(false);
            fly->showMenu();
        }
    });
    connect(menu, &QMenu::triggered, fly, [fly](QAction *a) {
        if (a->isEnabled()) {
            fly->setDefaultAction(a);
            fly->setAccessibleName(a->text());
        }
    });
    const QList<QAction *> inspect = {pickElementAction_, pickNodeAction_, sectionAction_, edgeWaveAction_};
    auto module = [&](int id, QString title, QList<QAction *> actions) {
        family(id, title, actions);
        QList<ToolGroup> groups = {{title, actions}};
        if (id == Mesh || id == Visualization || id == Job)
            groups.append(ToolGroup{tr("查询"), inspect});
        page(id, groups);
    };
    QList<QAction *> materials = {command("property", "model"), command("property.manager", "analysis-steps")};
    QList<QAction *> sections = {command("section", "section"), command("section.manager", "analysis-steps")};
    family(Property, tr("材料"), materials);
    family(Property, tr("截面"), sections);
    family(Property, tr("赋予"), {command("assign", "block")});
    page(Property, {{tr("材料"), materials}, {tr("截面"), sections}, {tr("赋予"), {commands_["assign"]}}});
    module(Assembly, tr("实例"),
           {command("assembly", "block"), command("assembly.manager", "analysis-steps"), placeholder("array", tr("阵列")),
            placeholder("position", tr("定位"))});
    module(Step, tr("分析步"),
           {command("step", "analysis-steps"), command("step.manager", "query"), placeholder("dynamic", tr("动态步"))});
    QList<QAction *> loads = {command("pressure", "show-loads"), command("pressure.manager", "analysis-steps")};
    QList<QAction *> bcs = {command("fixed", "show-boundaries"), command("fixed.manager", "analysis-steps"),
                            command("displacement", "edit")};
    family(Load, tr("载荷"), loads);
    family(Load, tr("边界条件"), bcs);
    family(Load, tr("预定义场"), {placeholder("predefined", tr("创建预定义场"))});
    page(Load, {{tr("载荷"), loads},
                {tr("边界"), bcs},
                {tr("集合"), {commands_["set"], commands_["set.manager"]}},
                {tr("表面"), {commands_["surface"], commands_["surface.manager"]}}});
    QList<QAction *> seeds = {command("mesh", "select-node"), placeholder("local", tr("局部种子"))};
    QList<QAction *> grid = {command("controls", "edit"),           command("element", "block"),
                             command("generate", "select-element"), command("verify", "query"),
                             command("deleteMesh", "remove"),       placeholder("tet", tr("任意自由四面体")),
                             placeholder("repair", tr("质量修复"))};
    family(Mesh, tr("种子"), seeds);
    family(Mesh, tr("网格"), grid);
    page(Mesh, {{tr("种子"), seeds}, {tr("网格"), grid}, {tr("查询"), inspect}});
    QList<QAction *> jobs = {command("jobs", "analysis-steps"), command("createJob", "model"), command("backend", "edit"),
                             command("dataCheck", "query"),     command("writeInput", "save"), command("submit", "solve"),
                             command("monitor", "query"),       command("results", "contour")};
    family(Job, tr("作业"),
           jobs + QList<QAction *>{placeholder("kill", tr("终止")), placeholder("queue", tr("排队")),
                                   placeholder("remote", tr("远程提交"))});
    page(Job, {{tr("作业"), jobs}});

    module(Visualization, tr("结果"), {viewResultsAction_, command("query", "query"), placeholder("odb", tr("直接读取 ODB"))});
    page(Input, {{tr("查询"), inspect},
                 {tr("分析"), {stepsAction_, solveAction_, viewResultsAction_, showLoadsAction_, showBoundariesAction_}}});
}

void MainWindow::syncCommands() {
    if (toolPages_.isEmpty())
        return;
    for (auto id : menus_.keys())
        for (auto *menu : menus_[id])
            menu->menuAction()->setVisible(id == module_);
    tools_->setCurrentWidget(toolPages_.value(module_, toolPages_[Part]));
    tools_->setEnabled(!pick_ && (!solving_ || module_ == Job));
    const bool geometry = workspace_ == Workspace::Part;
    findChild<QWidget *>("ContextCreatePart")->setVisible(module_ == Part);
    findChild<QComboBox *>("PartStyle")->setEnabled(geometry);
    findChild<QAction *>("model.input")->setEnabled(modelGrid_ && !native_ && !solving_);
    filter_->setCurrentIndex(filter_->findData(pick_ && pick_->command == "assign" ? "body"
                                               : geometry                          ? "face"
                                               : pickNodeAction_->isChecked()      ? "node"
                                                                                   : "element"));
    auto *model = static_cast<QStandardItemModel *>(filter_->model());
    for (int i = 0; i < model->rowCount(); ++i) {
        auto key = filter_->itemData(i);
        model->item(i)->setEnabled(geometry ? key == "face" : key == "element" || key == "node");
        if (key == "edge" || key == "vertex")
            model->item(i)->setToolTip(tr("暂未实现"));
        if (key == "body")
            model->item(i)->setToolTip(tr("赋予截面时自动使用"));
    }
    for (auto *a : commands_) {
        a->setEnabled(!pick_ && (!solving_ || a == commands_["monitor"] || a == commands_["jobs"]));
        a->setToolTip(!parts_->parameters() ? a->text() + tr(" · 请先建立单个部件") : a->text());
    }
    auto hint = [&](QAction *a, QString reason) {
        if (!a->property("baseHint").isValid())
            a->setProperty("baseHint", a->toolTip());
        a->setToolTip(reason.isEmpty() ? a->property("baseHint").toString() : a->text() + " · " + reason);
    };
    hint(findChild<QAction *>("model.input"), !modelGrid_ || native_ ? tr("按 Ctrl+O 导入 INP 工作目录") : QString{});
    hint(addViewAction_, geometry ? tr("生成网格或导入 INP 后可新增视图") : QString{});
    hint(linkViewsAction_, geometry || views_.size() < 2 ? tr("网格视口中先新增第二个视图") : QString{});
    for (auto *a : {sectionAction_, pickNodeAction_, pickElementAction_, edgeWaveAction_})
        hint(a, geometry ? tr("请生成网格或打开 INP 工作目录") : QString{});
    for (QString key : {"part.hole", "part.query", "part.edit", "part.remove"})
        hint(findChild<QAction *>(key), module_ != Part                                                      ? tr("切换到部件模块")
                                        : parts_->solid() || findChild<QComboBox *>("PartSelector")->count() ? QString{}
                                                                                                             : tr("请先创建部件"));
    if (pick_)
        return;
    if (parts_->parameters()) {
        if (!project_.material)
            commands_["section"]->setToolTip(tr("请先创建材料"));
        if (!project_.section)
            commands_["assign"]->setToolTip(tr("请先创建实体截面"));
        if (!project_.instance)
            for (auto id : {"fixed", "displacement", "pressure"})
                commands_[id]->setToolTip(tr("请先创建实例"));
        else if (!project_.step)
            for (auto id : {"displacement", "pressure"})
                commands_[id]->setToolTip(tr("请先创建静力步"));
        if (!native_)
            for (auto id : {"verify", "deleteMesh"})
                commands_[id]->setToolTip(tr("请先生成网格"));
    }
    const bool exists = !project_.jobName.isEmpty();
    commands_["results"]->setEnabled(native_ && hasResults() && !solving_);
    commands_["results"]->setToolTip(tr("完成原生作业后查看当前结果"));
    commands_["createJob"]->setEnabled(!exists && !solving_);
    commands_["createJob"]->setToolTip(exists ? tr("单作业已存在，请使用编辑作业") : tr("创建作业"));
    commands_["backend"]->setEnabled(exists && !solving_);
    commands_["monitor"]->setEnabled(exists);
    if (!exists)
        for (auto *a : {commands_["backend"], commands_["monitor"]})
            a->setToolTip(tr("请先创建作业"));
}

void MainWindow::setupResultBar() {
    addToolBarBreak();
    resultBar_ = addToolBar(tr("结果变量"));
    resultBar_->setObjectName("ResultToolbar");
    resultBar_->setStyleSheet(
        "QToolBar{background:#edf1f5;border:0;spacing:4px;padding:3px;} QToolButton:checked{background:#c1dff5;color:#174169;}");
    resultBar_->setMovable(false);
    sourceLabel_ = new QLabel;
    sourceLabel_->setObjectName("ResultSource");
    sourceLabel_->setTextFormat(Qt::PlainText);
    sourceLabel_->setMaximumWidth(210);
    resultBar_->addWidget(sourceLabel_);
    resultBar_->addWidget(new QLabel(tr("帧")));
    quickFrame_ = new QSpinBox;
    quickFrame_->setObjectName("ResultFrame");
    quickFrame_->setKeyboardTracking(false);
    resultBar_->addWidget(quickFrame_);
    connect(quickFrame_, &QSpinBox::valueChanged, frameNumber_, &QSpinBox::setValue);
    auto combo = [&](QString name, int width) {
        auto *c = new QComboBox;
        c->setObjectName(name);
        c->setFixedWidth(width);
        resultBar_->addWidget(c);
        return c;
    };
    quickField_ = combo("ResultVariable", 135);
    quickComponent_ = combo("ResultComponent", 98);
    connect(quickField_, &QComboBox::activated, this, [this](int i) {
        const int j = fieldCombo_->findData(quickField_->itemData(i));
        if (j >= 0) {
            fieldCombo_->setCurrentIndex(j);
            contourCheck_->setChecked(true);
        }
    });
    connect(quickComponent_, &QComboBox::activated, this, [this](int i) {
        componentCombo_->setCurrentIndex(componentCombo_->findData(quickComponent_->itemData(i)));
        contourCheck_->setChecked(true);
    });
    auto toggle = [&](QString id, QString text, QCheckBox *target) {
        auto *a = resultBar_->addAction(text);
        a->setObjectName("result." + id);
        a->setCheckable(true);
        connect(a, &QAction::triggered, target, &QCheckBox::setChecked);
        return a;
    };
    resultBar_->addAction(tr("未变形"), this, [this] { deformationCheck_->setChecked(false); })->setObjectName("result.undeformed");
    quickDeform_ = toggle("deformed", tr("变形"), deformationCheck_);
    quickContour_ = toggle("contour", tr("云图"), contourCheck_);
    quickLegend_ = toggle("legend", tr("图例"), legendCheck_);
    resultBar_->addAction(viewResultsAction_);
    resultBar_->hide();
}
void MainWindow::syncResultBar() {
    if (!resultBar_)
        return;
    bool enabled = workspace_ == Workspace::Postprocess && resultGrid_;
    resultBar_->setVisible(enabled);
    if (!enabled)
        return;
    const QSignalBlocker block(quickFrame_);
    quickFrame_->setRange(1, qMax(1, frameNumber_->maximum()));
    quickFrame_->setValue(frameNumber_->value());
    quickFrame_->setToolTip(frameTimeLabel_->text());
    const auto source = resultSource();
    sourceLabel_->setText(sourceLabel_->fontMetrics().elidedText(source, Qt::ElideMiddle, 206));
    sourceLabel_->setToolTip(source);
    quickField_->clear();
    for (QString group : {"U", "RF", "S", "E"}) {
        int i = fieldCombo_->findData(group);
        quickField_->addItem(i < 0 ? group + tr(" · 未输出") : fieldCombo_->itemText(i), group);
        auto *item = static_cast<QStandardItemModel *>(quickField_->model())->item(quickField_->count() - 1);
        item->setEnabled(i >= 0);
        item->setToolTip(i < 0                           ? tr("当前分析步未请求此场量")
                         : group == "U" || group == "RF" ? tr("节点结果")
                                                         : tr("节点外推平均，拾取单元查看积分点原值"));
    }
    quickField_->setCurrentIndex(quickField_->findData(fieldCombo_->currentData()));
    quickComponent_->clear();
    for (int i = 0; i < componentCombo_->count(); ++i)
        quickComponent_->addItem(componentCombo_->itemText(i), componentCombo_->itemData(i));
    quickComponent_->setCurrentIndex(quickComponent_->findData(componentCombo_->currentData()));
    quickDeform_->setEnabled(deformationCheck_->isEnabled());
    quickDeform_->setChecked(deformationCheck_->isChecked() && deformationCheck_->isEnabled());
    quickLegend_->setChecked(legendCheck_->isChecked());
    quickLegend_->setEnabled(legendCheck_->isEnabled());
    quickContour_->setChecked(contourCheck_->isChecked());
    quickContour_->setEnabled(componentCombo_->count() > 0);
    auto *root = resultsTree_->topLevelItem(0);
    if (root && stepCombo_->currentIndex() >= 0) {
        auto *step = root->child(stepCombo_->currentIndex());
        if (step && step->child(frameSlider_->value()))
            resultsTree_->setCurrentItem(step->child(frameSlider_->value()));
    }
    prompt_->setText(tr("视口 %1 · ").arg(views_[activeView_].number) + quickComponent_->currentText() + " · " +
                     (quickField_->currentData() == "U" || quickField_->currentData() == "RF"
                          ? tr("节点结果")
                          : tr("节点外推平均 · 拾取单元查看积分点原值")) +
                     tr(" · Ctrl+R 详细设置"));
}

QString MainWindow::resultSource() const {
    if (native_)
        return (restoredResult_ ? tr("原生 · 已恢复 · ") : tr("原生 · 本次计算 · ")) + project_.jobName;
    if (!legacyFrames_.empty() || (!resultGrid_ && !QFileInfo::exists(resultFilePath_)))
        return tr("旧版 CSV · ") + QFileInfo(legacyResultPath_).fileName();
    return tr("INP · ") + QFileInfo(resultFilePath_).fileName();
}
