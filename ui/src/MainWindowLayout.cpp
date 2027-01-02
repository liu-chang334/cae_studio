#include "MainWindow.h"
#include "MinimalUi.h"
#include "PartModule.h"

#include <QAction>
#include <QCloseEvent>
#include <QComboBox>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
QTreeWidgetItem *branch(QTreeWidgetItem *parent, const QString &name, const QString &icon = "folder") {
    auto *item = new QTreeWidgetItem(parent, {name});
    item->setIcon(0, loadUiIcon(":/icons/" + icon + ".svg"));
    item->setToolTip(0, name);
    return item;
}
QTreeWidget *makeTree(const QString &name) {
    auto *tree = new QTreeWidget;
    tree->setObjectName(name);
    tree->setHeaderHidden(true);
    tree->setIndentation(17);
    tree->setUniformRowHeights(true);
    tree->setIconSize({17, 17});
    tree->header()->setStretchLastSection(false);
    tree->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    return tree;
}
void enableItem(QComboBox *combo, int index, bool enabled) {
    if (auto *model = qobject_cast<QStandardItemModel *>(combo->model()))
        model->item(index)->setEnabled(enabled);
}
}  // namespace

void MainWindow::setupWorkbench(QAction *fit, QAction *addView) {
    addViewAction_ = addView;
    menuBar()->setStyleSheet("QMenuBar {background:#f8fafc; color:#233d59; border-bottom:1px solid #c5d1df;}"
                             "QMenuBar::item {padding:5px 10px; color:#233d59;}"
                             "QMenuBar::item:disabled {color:#8190a1;}"
                             "QMenuBar::item:selected {background:#d6e9fa;}");
    centralWidget()->setObjectName("Workbench");
    centralWidget()->setStyleSheet(R"(
        QWidget#Workbench, QWidget#Context, QWidget#Tools, QWidget#Messages {background:#edf1f5;color:#203348;}
        QWidget#Context {border-bottom:1px solid #acbac9;}
        QWidget#Context QLabel {color:#243b54;}
        QWidget#Context QComboBox {padding:2px 6px; min-height:19px; color:#1e344e; background:white; border:1px solid #a9b9ca;}
        QWidget#Context QComboBox:disabled {color:#8896a8; background:#f1f3f6;}
        QWidget#Context QComboBox QAbstractItemView {background:white;color:#243b54;selection-background-color:#2167ae;selection-color:white;}
        QWidget#Tools {border-right:1px solid #a4b2c0;}
        QWidget#Tools QLabel {color:#38536e; font-size:12px; padding:3px;
                              background:#dce4ed; border-top:1px solid #c1cfdb;}
        QWidget#Tools QToolButton, QWidget#Messages QToolButton, QWidget#Context QToolButton {border:1px solid transparent; padding:2px; color:#244766;}
        QToolButton:hover {background:#d1e5fa;border:1px solid #8aaece;}
        QToolButton:checked, QToolButton:pressed {background:#b7d7f7;border:1px solid #548ac0;}
        QSplitter::handle {background:#bcc8d4;}
        QSplitter::handle:hover {background:#6293bd;}
        QTabWidget::pane {border:0; background:white;}
        QTabBar::tab {padding:6px 19px; color:#395572; background:#dce3eb; border-top:2px solid transparent;}
        QTabBar::tab:selected {color:#194e82; background:white; border-top-color:#2267a9;}
        QTreeWidget {outline:0; border:0; background:#ffffff; color:#24364a; padding:4px 0;}
        QTreeWidget::item {height:23px; padding-right:5px; }
        QTreeWidget::item:hover {background:#eaf2fb;}
        QTreeWidget::item:selected {background:#cce3fa; color:#123f6b;}
        QLabel#Prompt {background:#e5edf6; padding:5px 10px; color:#1f405e; border-top:1px solid #a7bbcf;}
        QLabel#MessageHeader {color:#304761; font-weight:600; padding-left:9px;}
    )");
    auto *outer = new QVBoxLayout(centralWidget());
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    auto *context = new QWidget;
    context->setObjectName("Context");
    auto *row = new QHBoxLayout(context);
    row->setContentsMargins(10, 5, 10, 5);
    row->setSpacing(8);
    moduleCombo_ = new QComboBox;
    moduleCombo_->setObjectName("ModuleSelector");
    moduleCombo_->setAccessibleName(tr("模块"));
    moduleCombo_->addItems({tr("部件 · Part"),tr("属性 · Property"),tr("装配 · Assembly"),tr("分析步 · Step"),
                            tr("载荷 · Load"),tr("网格 · Mesh"),tr("作业 · Job"),tr("可视化 · Visualization"),tr("导入 · INP")});
    moduleCombo_->setFixedWidth(166);
    modelCombo_ = new QComboBox;
    modelCombo_->setObjectName("ModelSelector");
    modelCombo_->setAccessibleName(tr("模型"));
    modelCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    modelCombo_->setFixedWidth(162);
    modelCombo_->addItem("Model-1");
    row->addWidget(new QLabel(tr("模块")));
    row->addWidget(moduleCombo_);
    row->addSpacing(8);
    row->addWidget(new QLabel(tr("模型")));
    row->addWidget(modelCombo_);
    row->addSpacing(8);
    partContext_ = new QWidget;
    parts_ = new PartModule(centralWidget());
    parts_->setupContext(partContext_);
    row->addWidget(partContext_, 1);
    row->addWidget(stepPanel_, 1);
    outer->addWidget(context);

    auto *split = new QSplitter(Qt::Vertical);
    auto *middle = new QSplitter(Qt::Horizontal);
    for (auto *s : {split, middle}) {
        s->setChildrenCollapsible(false);
        s->setHandleWidth(4);
    }
    treeTabs_ = new QTabWidget;
    treeTabs_->setMinimumWidth(145);
    treeTabs_->setDocumentMode(true);
    modelTree_ = makeTree("ModelTree");
    resultsTree_ = makeTree("ResultsTree");
    treeTabs_->addTab(modelTree_, tr("模型"));
    treeTabs_->addTab(resultsTree_, tr("结果"));
    auto *db = branch(modelTree_->invisibleRootItem(), tr("模型数据库"), "model");
    partRoot_ = branch(db, "Model-1", "model");
    db->setExpanded(true);
    partRoot_->setExpanded(true);
    parts_->setupTree(branch(partRoot_, tr("部件")));
    modelTree_->setContextMenuPolicy(Qt::CustomContextMenu);
    middle->addWidget(treeTabs_);
    pages_ = new QStackedWidget;
    pages_->addWidget(parts_);
    auto *meshPage = new QWidget;
    auto *meshLayout = new QHBoxLayout(meshPage);
    meshLayout->setSpacing(0);
    meshLayout->setContentsMargins(0, 0, 0, 0);
    meshLayout->addWidget(makeModuleToolbox({{tr("选取"), {pickElementAction_, pickNodeAction_}},
                                             {tr("显示"), {showLoadsAction_, showBoundariesAction_, sectionAction_, edgeWaveAction_}},
                                             {tr("视口"), {addView, linkViewsAction_}},
                                             {tr("分析"), {stepsAction_, solveAction_, viewResultsAction_}}}));
    meshLayout->addWidget(meshCanvas_, 1);
    pages_->addWidget(meshPage);
    middle->addWidget(pages_);
    middle->setStretchFactor(1, 1);
    middle->setSizes({244, 1036});

    auto *upper = new QWidget;
    auto *body = new QVBoxLayout(upper);
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(0);
    body->addWidget(middle, 1);
    prompt_ = new QLabel;
    prompt_->setObjectName("Prompt");
    prompt_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    body->addWidget(prompt_);
    split->addWidget(upper);
    auto *messages = new QWidget;
    messages->setObjectName("Messages");
    auto *logs = new QVBoxLayout(messages);
    logs->setContentsMargins(0, 0, 0, 0);
    logs->setSpacing(1);
    auto *head = new QHBoxLayout;
    auto *title = new QLabel(tr("消息区"));
    title->setObjectName("MessageHeader");
    head->addWidget(title);
    head->addStretch();
    auto *clear = new QToolButton;
    clear->setText(tr("清空消息"));
    connect(clear, &QToolButton::clicked, logWidget_, &QPlainTextEdit::clear);
    head->addWidget(clear);
    head->addSpacing(5);
    logs->addLayout(head);
    logs->addWidget(logWidget_, 1);
    split->addWidget(messages);
    split->setStretchFactor(0, 1);
    split->setSizes({690, 110});
    outer->addWidget(split, 1);

    auto *file = menuBar()->addMenu(tr("文件(&F)"));
    auto *edit = menuBar()->addMenu(tr("编辑(&E)"));
    auto *view = menuBar()->addMenu(tr("视图(&V)"));
    auto *viewport = menuBar()->addMenu(tr("视口(&W)"));
    auto *part = menuBar()->addMenu(tr("部件(&P)"));
    auto *shape = menuBar()->addMenu(tr("形状(&S)"));
    auto *analysis = menuBar()->addMenu(tr("分析(&A)"));
    auto *result = menuBar()->addMenu(tr("结果(&R)"));
    for (auto *menu : {edit, part, shape})
        menu->setObjectName("PartCommands");
    auto *common = addToolBar(tr("通用"));
    common->setObjectName("CommonToolbar");
    common->addAction(openAction_);
    common->addAction(fit);
    common->addSeparator();
    partBar_ = addToolBar(tr("部件建模"));
    partBar_->setObjectName("PartToolbar");
    parts_->createMenus(file, edit, part, shape, view, partBar_);
    auto *simulation = addToolBar(tr("分析与结果"));
    simulation->setObjectName("AnalysisToolbar");
    simulation->addActions({addView, linkViewsAction_, sectionAction_, stepsAction_, solveAction_, viewResultsAction_});
    for (auto *bar : {common, partBar_, simulation}) {
        bar->setMovable(false);
        bar->setIconSize(QSize(22, 22));
        bar->setStyleSheet("QToolBar {background:#edf1f5; border:0; spacing:2px; padding:3px;}"
                           "QToolButton {padding:3px;border:1px solid transparent;}"
                           "QToolButton:hover {background:#d1e5fa;border-color:#91b5d7;}"
                           "QToolButton:checked{background:#bfdbfa;border-color:#82a9cd;}"
                           "QToolBar::separator {width:1px; background:#bdc9d4; margin:4px;}");
    }
    file->addSeparator();
    file->addAction(openAction_);
    file->addSeparator();
    file->addAction(tr("退出"), QKeySequence("Alt+F4"), this, &QWidget::close);
    view->addSeparator();
    view->addActions({fit, sectionAction_, edgeWaveAction_});
    viewport->addActions({addView, linkViewsAction_});
    analysis->addActions({stepsAction_, showLoadsAction_, showBoundariesAction_, solveAction_});
    result->addAction(viewResultsAction_);
    auto *help = menuBar()->addMenu(tr("帮助(&H)"));
    help->addAction(tr("操作说明"), this, [this] {
        QMessageBox::information(this, tr("CAEStudio 操作说明"),
                                 tr("部件    Ctrl+P 创建实体。双击模型树中的基体或通孔修改尺寸，单击面查看面积。\n"
                                    "Ctrl+S 保存参数和特征，Ctrl+Shift+O 打开部件文件。\n\n"
                                    "网格与分析    Ctrl+O 打开含一个 INP 的工作目录，Ctrl+I 查看分析步，F5 求解。\n"
                                    "可视化    Ctrl+R 查看结果，Ctrl+J 剖切。Ctrl+0 适应窗口。\n\n"
                                    "部件和 INP 独立保存，使用有限元菜单设置部件分析。"));
    });

    connect(parts_, &PartModule::message, this, &MainWindow::appendLog);
    connect(parts_, &PartModule::openInp, this, &MainWindow::onOpenFile);
    connect(parts_, &PartModule::changed, this, [this] {
        if (workspace_ == Workspace::Part)
            syncWorkbench();
    });
    connect(moduleCombo_,&QComboBox::activated,this,&MainWindow::selectModule);
    connect(modelCombo_, &QComboBox::activated, this,
            [this](int index) { switchWorkspace(index == 0 ? Workspace::Part : Workspace::Preprocess); });
    const auto activate = [this](QTreeWidgetItem *item, bool edit) {
        if (solving_)
            return;
        if (item->data(0,Qt::UserRole+2).isValid()) {
            selectModule(item->data(0,Qt::UserRole+2).toInt());
            return;
        }
        auto *parent = item;
        while (parent && parent != partRoot_ && parent != inputRoot_)
            parent = parent->parent();
        if (parent == partRoot_) {
            if (workspace_ != Workspace::Part)
                switchWorkspace(Workspace::Part);
            if (item != partRoot_)
                parts_->activateTreeItem(item, edit);
        } else if (parent && parent == inputRoot_) {
            if (workspace_ == Workspace::Part)
                switchWorkspace(Workspace::Preprocess);
            if (item->data(0, Qt::UserRole).isValid()) {
                modelStepCombo_->setCurrentIndex(item->data(0, Qt::UserRole).toInt());
                if (edit)
                    stepsAction_->trigger();
            }
        }
    };
    connect(modelTree_, &QTreeWidget::currentItemChanged, this, [activate](auto *item, auto *) {
        if (item)
            activate(item, false);
    });
    connect(modelTree_, &QTreeWidget::itemDoubleClicked, this, [activate](auto *item, int) { activate(item, true); });
    connect(modelTree_, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &point) {
        auto *item = modelTree_->itemAt(point);
        if (!item || solving_ || item->data(0,Qt::UserRole+2).isValid())
            return;
        auto *parent = item;
        while (parent && parent != partRoot_)
            parent = parent->parent();
        if (!parent || item == partRoot_)
            return;
        if (workspace_ != Workspace::Part)
            switchWorkspace(Workspace::Part);
        parts_->treeMenu(item, modelTree_->viewport()->mapToGlobal(point));
    });
    connect(resultsTree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item, int) {
        if (solving_ || !item->data(0, Qt::UserRole).isValid())
            return;
        if (workspace_ == Workspace::Part)
            switchWorkspace(Workspace::Preprocess);
        if (item->data(0, Qt::UserRole).toInt() >= 0)
            modelStepCombo_->setCurrentIndex(item->data(0, Qt::UserRole).toInt());
        if (viewResultsAction_->isEnabled())
            showResultOptions();
    });
    rebuildInputTree();
}

void MainWindow::rebuildInputTree() {
    const QSignalBlocker block(modelTree_);
    delete inputRoot_;
    inputRoot_ = nullptr;
    resultsTree_->clear();
    if (!modelGrid_) {
        if (modelCombo_->count() > 1) modelCombo_->removeItem(1);
        branch(resultsTree_->invisibleRootItem(), tr("尚未加载模型"), "contour");
        return;
    }
    const auto name = native_ ? tr("Model-1 · 网格") : QFileInfo(inputFilePath_).fileName();
    inputRoot_ = branch(partRoot_->parent(), name, "select-element");
    inputRoot_->setExpanded(true);
    if (modelCombo_->count() == 1)
        modelCombo_->addItem(name);
    else
        modelCombo_->setItemText(1, name);
    const auto &mesh = currentModel_.mesh;
    auto *grid = branch(inputRoot_, tr("网格"), "select-element");
    branch(grid, tr("节点 (%1)").arg(mesh.nodes.size()), "select-node");
    branch(grid, tr("单元 (%1)").arg(mesh.elements.size()), "select-element");
    grid->setExpanded(true);
    auto *sets = branch(inputRoot_, tr("节点集 (%1)").arg(mesh.nodeSets.size()));
    for (const auto &[key, values] : mesh.nodeSets)
        branch(sets, QString::fromStdString(key) + tr(" (%1)").arg(values.size()), "select-node");
    sets = branch(inputRoot_, tr("单元集 (%1)").arg(mesh.elemSets.size()));
    for (const auto &[key, values] : mesh.elemSets)
        branch(sets, QString::fromStdString(key) + tr(" (%1)").arg(values.size()), "select-element");
    if (!meshOnlyPreview_) {
        const auto &materials = currentModel_.matDatabase.materials;
        auto *material = branch(inputRoot_, tr("材料 (%1)").arg(materials.size()));
        for (const auto &m : materials)
            branch(material, QString::fromStdString(m.name), "model");
        auto *steps = branch(inputRoot_, tr("分析步 (%1)").arg(currentModel_.steps.size()), "analysis-steps");
        const bool saved = this->hasResults();
        auto *results = branch(resultsTree_->invisibleRootItem(), saved ? name : tr("尚无分析结果"), "contour");
        if (saved)
            results->setData(0, Qt::UserRole, -1);
        int index = 0;
        for (const auto &step : currentModel_.steps) {
            const auto label = QString::fromStdString(step.name);
            auto *entry = branch(steps, label, "analysis-steps");
            entry->setData(0, Qt::UserRole, index);
            branch(entry, tr("载荷 (%1)").arg(step.loads.size() + step.pressures.size()), "show-loads");
            branch(entry, tr("边界条件 (%1)").arg(step.boundaries.size()), "show-boundaries");
            if (saved)
                branch(results, label, "contour")->setData(0, Qt::UserRole, index);
            ++index;
        }
        results->setExpanded(true);
        steps->setExpanded(true);
    } else
        branch(resultsTree_->invisibleRootItem(), tr("仅预览网格"), "select-element");
    modelTree_->setCurrentItem(inputRoot_);
}

void MainWindow::syncWorkbench() {
    const bool part = workspace_ == Workspace::Part;
    const bool results = workspace_ == Workspace::Postprocess;
    const bool hasResults =
        !meshOnlyPreview_ && modelGrid_ && (this->hasResults());
    pages_->setCurrentIndex(part ? 0 : 1);
    parts_->setActive(part);
    partBar_->setEnabled(part);
    for (auto *menu : menuBar()->findChildren<QMenu *>("PartCommands"))
        menu->setEnabled(part);
    partContext_->setVisible(part);
    stepPanel_->setVisible(!part);
    moduleCombo_->setEnabled(!solving_);
    modelCombo_->setEnabled(!solving_);
    moduleCombo_->setCurrentIndex(module_);
    enableItem(moduleCombo_, Visualization, hasResults);
    modelCombo_->setCurrentIndex(part ? 0 : 1);
    modelCombo_->setToolTip(modelCombo_->currentText());
    {
        const QSignalBlocker block(modelTree_);
        auto *root = modelTree_->currentItem();
        while (root && root != partRoot_ && root != inputRoot_)
            root = root->parent();
        if (part && root != partRoot_)
            parts_->restoreTreeSelection();
        if (!part && root != inputRoot_ && inputRoot_)
            modelTree_->setCurrentItem(inputRoot_);
    }
    addViewAction_->setEnabled(!part);
    linkViewsAction_->setEnabled(!part && views_.size() > 1);
    if (results)
        treeTabs_->setCurrentIndex(1);
    else
        treeTabs_->setCurrentIndex(0);
    setWindowTitle(tr("CAEStudio — %1").arg(part ? parts_->title() : workingDirectory_));
    prompt_->setText(part               ? parts_->prompt()
                     : solving_         ? tr("正在求解，请在消息区查看进度。")
                     : results          ? tr("请选择分析步、输出变量和分量。Ctrl+R 打开云图设置。")
                     : meshOnlyPreview_ ? tr("仅预览网格。选择节点或单元查看详情，Ctrl+J 剖切。")
                                        : tr("选择节点或单元查看详情。Ctrl+I 查看分析步，F5 求解，Ctrl+R 查看结果。"));
    refreshProject();
}

void MainWindow::closeEvent(QCloseEvent *event) {
    if (parts_->confirmClose())
        QMainWindow::closeEvent(event);
    else
        event->ignore();
}
