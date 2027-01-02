#include "MainWindow.h"
#include "MinimalUi.h"
#include "PartModule.h"

#include "PartViewport.h"
#include <QAction>
#include <QCloseEvent>
#include <QComboBox>
#include <QFileInfo>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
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
class ObjectTree final : public QTreeWidget {
    void keyPressEvent(QKeyEvent *event) override {
        if (event->modifiers() == Qt::NoModifier && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
            auto *item = currentItem();
            if (item && !item->isDisabled() && !event->isAutoRepeat())
                emit itemDoubleClicked(item, 0);
            event->accept();
            return;
        }
        QTreeWidget::keyPressEvent(event);
    }
};
QTreeWidget *makeTree(const QString &name) {
    auto *tree = new ObjectTree;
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
        QTreeWidget::item:disabled {color:#909aa6;}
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
    auto module = [&](Module id, QString title, bool enabled = true) {
        moduleCombo_->addItem(title, int(id));
        if (!enabled) {
            auto i = moduleCombo_->findData(int(id));
            enableItem(moduleCombo_, i, false);
            moduleCombo_->setItemData(i, tr("暂未实现"), Qt::ToolTipRole);
        }
    };
    module(Part, tr("部件 · Part"));
    module(Property, tr("属性 · Property"));
    module(Assembly, tr("装配 · Assembly"));
    module(Step, tr("分析步 · Step"));
    module(Interaction, tr("相互作用 · Interaction"), false);
    module(Load, tr("载荷 · Load"));
    module(Mesh, tr("网格 · Mesh"));
    module(Optimization, tr("优化 · Optimization"), false);
    module(Job, tr("作业 · Job"));
    module(Visualization, tr("可视化 · Visualization"));
    module(Sketch, tr("草图 · Sketch"), false);
    moduleCombo_->setPlaceholderText(tr("已导入 · INP"));
    moduleCombo_->setFixedWidth(152);
    modelCombo_ = new QComboBox;
    modelCombo_->setObjectName("ModelSelector");
    modelCombo_->setAccessibleName(tr("模型"));
    modelCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    modelCombo_->setFixedWidth(115);
    modelCombo_->addItem("Model-1", "model.native");
    row->addWidget(new QLabel(tr("模块")));
    row->addWidget(moduleCombo_);
    row->addSpacing(8);
    row->addWidget(new QLabel(tr("模型")));
    row->addWidget(modelCombo_);
    row->addSpacing(8);
    auto *nativeContext = new QLabel;
    nativeContext->setObjectName("NativeContext");
    nativeContext->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    row->addWidget(nativeContext, 1);
    partContext_ = new QWidget;
    parts_ = new PartModule(centralWidget());
    parts_->setupContext(partContext_);
    row->addWidget(partContext_, 1);
    row->addWidget(stepPanel_, 1);
    context->setFixedHeight(36);

    auto *split = vertical_ = new QSplitter(Qt::Vertical);
    auto *middle = horizontal_ = new QSplitter(Qt::Horizontal);
    for (auto *s : {split, middle}) {
        s->setChildrenCollapsible(false);
        s->setHandleWidth(4);
    }
    treeTabs_ = new QTabWidget;
    treeTabs_->setMinimumWidth(145);
    treeTabs_->setDocumentMode(true);
    modelTree_ = makeTree("ModelTree");
    resultsTree_ = makeTree("ResultsTree");
    treeTabs_->setObjectName("DatabaseTabs");
    auto *database = new QWidget;
    auto *dbLayout = new QVBoxLayout(database);
    dbLayout->setContentsMargins(0, 0, 0, 0);
    dbLayout->setSpacing(0);
    auto *scope = new QLabel(tr("  模型数据库"));
    scope->setStyleSheet("background:#f4f6f8;padding:4px;border-bottom:1px solid #bcc8d4");
    dbLayout->addWidget(scope);
    dbLayout->addWidget(modelTree_);
    treeTabs_->addTab(database, tr("模型"));
    treeTabs_->addTab(resultsTree_, tr("结果"));
    auto *db = branch(modelTree_->invisibleRootItem(), tr("模型数据库"), "model");
    objectsRoot_ = branch(db, tr("模型 (1)"), "model");
    objectsRoot_->setExpanded(true);
    partRoot_ = branch(objectsRoot_, "Model-1", "model");
    auto font = partRoot_->font(0);
    font.setUnderline(true);
    partRoot_->setFont(0, font);
    modelTree_->setExpandsOnDoubleClick(false);
    db->setExpanded(true);
    partRoot_->setExpanded(true);
    nodes_["parts"] = branch(partRoot_, tr("部件"));
    nodes_["parts"]->setData(0, Qt::UserRole + 4, "parts");
    parts_->setupTree(nodes_["parts"]);
    modelTree_->setContextMenuPolicy(Qt::CustomContextMenu);
    middle->addWidget(treeTabs_);
    pages_ = new QStackedWidget;
    pages_->addWidget(parts_);
    auto *meshPage = new QWidget;
    auto *meshLayout = new QHBoxLayout(meshPage);
    meshLayout->setSpacing(0);
    meshLayout->setContentsMargins(0, 0, 0, 0);
    meshLayout->addWidget(meshCanvas_, 1);
    pages_->addWidget(meshPage);
    auto *upper = new QWidget;
    auto *body = new QVBoxLayout(upper);
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(0);
    body->addWidget(context);
    auto *graphics = new QHBoxLayout;
    tools_ = new QStackedWidget;
    tools_->setObjectName("Toolbox");
    tools_->setFixedWidth(76);
    graphics->addWidget(tools_);
    graphics->addWidget(pages_, 1);
    body->addLayout(graphics, 1);
    prompt_ = new QLabel;
    prompt_->setObjectName("Prompt");
    prompt_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    prompt_->setWordWrap(true);
    auto *promptRow = new QHBoxLayout;
    promptRow->addWidget(prompt_, 1);
    setupPick(promptRow);
    body->addLayout(promptRow);
    middle->addWidget(upper);
    middle->setStretchFactor(1, 1);
    middle->setObjectName("TreeSplitter");
    split->setObjectName("LogSplitter");
    split->addWidget(middle);
    auto *messages = new QWidget;
    messages->setObjectName("Messages");
    auto *logs = new QVBoxLayout(messages);
    logs->setContentsMargins(0, 0, 0, 0);
    logs->setSpacing(1);
    auto *head = new QHBoxLayout;
    auto *title = new QLabel(tr("消息区"));
    title->setObjectName("MessageHeader");
    head->addWidget(title);
    auto *terminal = new QToolButton;
    terminal->setText(">>>");
    terminal->setToolTip(tr("命令行 · 暂未实现"));
    terminal->setAccessibleName(tr("命令行"));
    terminal->setEnabled(false);
    head->addWidget(terminal);
    head->addStretch();
    auto *clear = new QToolButton;
    clear->setObjectName("ClearMessages");
    clear->setText(tr("清空消息"));
    connect(clear, &QToolButton::clicked, logWidget_, &QPlainTextEdit::clear);
    head->addWidget(clear);
    head->addSpacing(5);
    logs->addLayout(head);
    logs->addWidget(logWidget_, 1);
    split->addWidget(messages);
    split->setStretchFactor(0, 1);
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, "CAEStudio", "Workbench");
    auto ratio = [&](QString key, double fallback) {
        double r = settings.value(key).toDouble();
        return r >= 0.09 && r <= .55 ? r : fallback;
    };
    treeRatio_ = ratio("tree", .16);
    logRatio_ = ratio("log", .25);
    auto persist = [this] {
        treeRatio_ = double(horizontal_->sizes().front()) / qMax(1, horizontal_->width());
        logRatio_ = double(vertical_->sizes().last()) / qMax(1, height());
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, "CAEStudio", "Workbench");
        settings.setValue("tree", treeRatio_);
        settings.setValue("log", logRatio_);
    };
    connect(middle, &QSplitter::splitterMoved, this, persist);
    connect(split, &QSplitter::splitterMoved, this, persist);
    outer->addWidget(split, 1);

    auto *file = menuBar()->addMenu(tr("文件(&F)"));
    auto *modelMenu = menuBar()->addMenu(tr("模型(&M)"));
    modelMenu->setObjectName("ModelMenu");
    auto *viewport = menuBar()->addMenu(tr("视口(&W)"));
    auto *view = menuBar()->addMenu(tr("视图(&V)"));
    auto *part = menuBar()->addMenu(tr("部件(&P)"));
    auto *shape = menuBar()->addMenu(tr("形状(&S)"));
    auto *edit = menuBar()->addMenu(tr("特征(&E)"));
    menus_[Part] = {part, shape, edit};
    auto *analysis = new QMenu(tr("分析(&A)"), menuBar());
    auto *result = new QMenu(tr("结果(&R)"), menuBar());
    menus_[Input] = {analysis, result};
    menuBar()->addMenu(analysis);
    menuBar()->addMenu(result);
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
    file->addAction(tr("退出"), QKeySequence("Alt+F4"), this, &QWidget::close)->setObjectName("app.exit");
    view->addSeparator();
    view->addActions({fit, sectionAction_, edgeWaveAction_});
    view->addAction(tr("恢复默认布局"), this,
                    [this] {
                        QSettings settings(QSettings::IniFormat, QSettings::UserScope, "CAEStudio", "Workbench");
                        settings.remove("tree");
                        settings.remove("log");
                        treeRatio_ = .16;
                        logRatio_ = .25;
                        sizePanels();
                    })
        ->setObjectName("layout.reset");
    viewport->addActions({addView, linkViewsAction_});
    analysis->addActions({stepsAction_, showLoadsAction_, showBoundariesAction_, solveAction_});
    result->addAction(viewResultsAction_);
    menuBar()->addMenu(tr("工具(&T)"))->setObjectName("ToolsMenu");
    menuBar()->addMenu(tr("插件"))->addAction(placeholder("plugins", tr("插件管理")));
    auto *help = menuBar()->addMenu(tr("帮助(&H)"));
    help->addAction(tr("操作说明"), this,
                    [this] {
                        QMessageBox::information(this, tr("CAEStudio 操作说明"),
                                                 tr("部件    Ctrl+P 创建实体。双击模型树中的基体或通孔修改尺寸，单击面查看面积。\n"
                                                    "Ctrl+S 保存参数和特征，Ctrl+Shift+O 打开部件文件。\n\n"
                                                    "网格与分析    Ctrl+O 打开含一个 INP 的工作目录，Ctrl+I 查看分析步，F5 求解。\n"
                                                    "可视化    Ctrl+R 查看结果，Ctrl+J 剖切。Ctrl+0 适应窗口。\n\n"
                                                    "部件和 INP 独立保存，通过模块和模型树设置分析条件。"));
                    })
        ->setObjectName("help.usage");

    connect(parts_, &PartModule::message, this, &MainWindow::appendLog);
    connect(parts_, &PartModule::openInp, this, &MainWindow::onOpenFile);
    connect(parts_, &PartModule::changed, this, [this] {
        if (workspace_ == Workspace::Part)
            syncWorkbench();
    });
    connect(moduleCombo_, &QComboBox::activated, this, [this](int i) { selectModule(moduleCombo_->itemData(i).toInt()); });
    connect(modelCombo_, &QComboBox::activated, this, [this](int index) {
        selectModule(modelCombo_->itemData(index) == "model.native" ? Part : native_ ? Mesh : Input);
    });
    const auto activate = [this](QTreeWidgetItem *item, bool edit) {
        if (!item || item->isDisabled() || solving_)
            return;
        if (item->data(0, Qt::UserRole + 2).isValid()) {
            const int target = item->data(0, Qt::UserRole + 2).toInt();
            const auto key = item->data(0, Qt::UserRole + 3).toString();
            auto object = item->data(0, Qt::UserRole + 6).toString();
            if (auto c = project_.study.byId(object)) {
                if (edit) {
                    selectModule(Load);
                    conditionDraft(key, {}, {}, object);
                } else if (workspace_ == Workspace::Part)
                    previewRegion(c->region);
                return;
            }
            if (!object.isEmpty() && (key == "set" || key == "surface")) {
                if (edit) {
                    selectModule(Load);
                    regionDraft(key == "surface", object);
                } else if (workspace_ == Workspace::Part)
                    previewRegion(object);
                return;
            }
            auto *a = commands_.value(key);
            if (edit) {
                selectModule(target);
                if (a && a->isEnabled())
                    a->trigger();
            } else {
                prompt_->setText(item->text(0) + tr(" · 双击或 Enter 定位到模块并操作"));
            }
            return;
        }
        auto *parent = item;
        while (parent && parent != partRoot_ && parent != inputRoot_)
            parent = parent->parent();
        if (parent == partRoot_) {
            if (edit && module_ != Part)
                selectModule(Part);
            if (workspace_ != Workspace::Part)
                return;
            if (item != partRoot_) {
                parts_->activateTreeItem(item, edit);
                if (!edit && module_ == Part)
                    prompt_->setText(parts_->prompt());
            }
        } else if (parent && parent == inputRoot_) {
            if (!edit)
                return;
            selectModule(native_ ? Mesh : Input);
            if (item->data(0, Qt::UserRole).isValid()) {
                modelStepCombo_->setCurrentIndex(item->data(0, Qt::UserRole).toInt());
                if (edit)
                    stepsAction_->trigger();
            }
        }
    };
    connect(modelTree_, &QTreeWidget::currentItemChanged, this, [this, activate](auto *item, auto *prior) {
        if (!pick_ && prior && !prior->data(0, Qt::UserRole + 6).toString().isEmpty())
            previewRegion({});
        if (item)
            activate(item, false);
    });
    connect(modelTree_, &QTreeWidget::itemDoubleClicked, this, [activate](auto *item, int) { activate(item, true); });
    connect(modelTree_, &QTreeWidget::customContextMenuRequested, this, [this, activate](const QPoint &point) {
        auto *item = modelTree_->itemAt(point);
        if (!item || solving_ || item->isDisabled())
            return;
        if (item->data(0, Qt::UserRole + 2).isValid()) {
            const auto id = item->data(0, Qt::UserRole + 2).toInt();
            const auto key = item->data(0, Qt::UserRole + 3).toString();
            QMenu menu;
            const auto target = item->data(0, Qt::UserRole + 6).toString();
            if (!target.isEmpty()) {
                modelTree_->setCurrentItem(item);
                auto edit = menu.addAction(tr("编辑…"), this, [activate, item] { activate(item, true); });
                menu.setDefaultAction(edit);
            } else if (auto *a = commands_.value(key)) {
                menu.addAction(a);
                menu.setDefaultAction(a);
            }
            if (auto *manager = commands_.value(key == "displacement" ? "fixed.manager"
                                                : key == "createJob"  ? "jobs"
                                                                      : key + ".manager"))
                menu.addAction(manager);
            if (key == "jobs")
                for (auto name : {"backend", "dataCheck", "writeInput", "submit", "monitor", "results"})
                    menu.addAction(commands_[name]);
            if (native_ && hasResults()) {
                auto object = item->data(0, Qt::UserRole + 6).toString();
                if (auto c = project_.study.byId(object))
                    object = c->region;
                if (project_.study.find(object))
                    menu.addAction(tr("查询区域结果"), this, [this, object] {
                        selectModule(Visualization);
                        queryRegion(object);
                    });
            }
            auto *locate = menu.addAction(tr("定位到模块"), this, [this, id] { selectModule(id); });
            if (!menu.defaultAction())
                menu.setDefaultAction(locate);
            menu.exec(modelTree_->viewport()->mapToGlobal(point));
            return;
        }
        auto *parent = item;
        while (parent && parent != partRoot_)
            parent = parent->parent();
        if (!parent || item == partRoot_)
            return;
        if (module_ != Part)
            selectModule(Part);
        parts_->treeMenu(item, modelTree_->viewport()->mapToGlobal(point));
    });
    resultsTree_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(resultsTree_, &QTreeWidget::customContextMenuRequested, this, [this](QPoint point) {
        if (!hasResults() || solving_)
            return;
        QMenu menu;
        menu.addAction(commands_["query"]);
        menu.exec(resultsTree_->viewport()->mapToGlobal(point));
    });
    connect(resultsTree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item, int) {
        if (solving_ || !item->data(0, Qt::UserRole).isValid())
            return;
        const int step = item->data(0, Qt::UserRole).toInt();
        const auto frame = item->data(0, Qt::UserRole + 1);
        if (workspace_ == Workspace::Part)
            switchWorkspace(Workspace::Preprocess);
        if (step >= 0)
            modelStepCombo_->setCurrentIndex(step);
        if (viewResultsAction_->isEnabled()) {
            selectModule(Visualization);
            if (frame.isValid())
                frameNumber_->setValue(frame.toInt() + 1);
        }
    });
    rebuildInputTree();
}

void MainWindow::rebuildInputTree() {
    const QSignalBlocker block(modelTree_);
    delete inputRoot_;
    inputRoot_ = nullptr;
    resultsTree_->clear();
    if (!modelGrid_) {
        int i = modelCombo_->findData("model.analysis");
        if (i >= 0)
            modelCombo_->removeItem(i);
        branch(resultsTree_->invisibleRootItem(), tr("尚未加载模型"), "contour");
        return;
    }
    const auto name = native_ ? tr("Model-1 · 网格") : QFileInfo(inputFilePath_).fileName();
    inputRoot_ = branch(objectsRoot_->parent(), name, "select-element");
    inputRoot_->setHidden(native_.has_value());
    inputRoot_->setExpanded(true);
    if (modelCombo_->findData("model.analysis") < 0)
        modelCombo_->addItem(name, "model.analysis");
    else
        modelCombo_->setItemText(modelCombo_->findData("model.analysis"), name);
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
        auto *results = branch(resultsTree_->invisibleRootItem(), saved ? resultSource() : tr("尚无分析结果"), "contour");
        if (saved)
            results->setData(0, Qt::UserRole, -1);
        int index = 0;
        for (const auto &step : currentModel_.steps) {
            const auto label = native_ ? project_.stepName : QString::fromStdString(step.name);
            auto *entry = branch(steps, label, "analysis-steps");
            entry->setData(0, Qt::UserRole, index);
            branch(entry, tr("载荷 (%1)").arg(step.loads.size() + step.pressures.size()), "show-loads");
            branch(entry, tr("边界条件 (%1)").arg(step.boundaries.size()), "show-boundaries");
            if (saved) {
                auto *out = branch(results, label, "contour");
                out->setData(0, Qt::UserRole, index);
                for (auto &data : resultSteps_)
                    if (data.name == step.name)
                        for (int k = 0; k < int(data.frames.size()); ++k) {
                            auto *frame = branch(out, tr("帧 %1").arg(k + 1), "contour");
                            frame->setData(0, Qt::UserRole, index);
                            frame->setData(0, Qt::UserRole + 1, k);
                        }
            }
            ++index;
        }
        results->setExpanded(true);
        steps->setExpanded(true);
    } else
        branch(resultsTree_->invisibleRootItem(), tr("仅预览网格"), "select-element");
    if (!native_)
        modelTree_->setCurrentItem(inputRoot_);
}

void MainWindow::syncWorkbench() {
    const bool part = workspace_ == Workspace::Part;
    const bool results = workspace_ == Workspace::Postprocess;
    pages_->setCurrentIndex(part ? 0 : 1);
    parts_->setActive(part && module_ == Part && !pick_ && !solving_);
    parts_->enableHistory(module_ != Input && !pick_ && !solving_);
    syncCommands();
    auto *context = findChild<QLabel *>("NativeContext");
    const bool showContext = module_ == Load || module_ == Mesh || module_ == Assembly || module_ == Step;
    context->setVisible(showContext);
    if (showContext) {
        const auto instance = project_.instance ? project_.instanceName : tr("尚无实例");
        const auto step = project_.step ? project_.stepName : QString("Initial");
        const auto label =
            module_ == Mesh       ? tr("对象   部件    %1").arg(parts_->partName().isEmpty() ? tr("尚无单一部件") : parts_->partName())
            : module_ == Load     ? tr("实例   %1     分析步   %2").arg(instance, pick_ && pick_->initial ? "Initial" : step)
            : module_ == Assembly ? tr("实例   %1").arg(instance)
                                  : tr("分析步   %1").arg(step);
        context->setText(label);
        context->setToolTip(label);
    }
    partContext_->setVisible(part && !showContext);
    stepPanel_->setVisible(!part && !showContext);
    moduleCombo_->setEnabled(!solving_);
    modelCombo_->setEnabled(!solving_);
    moduleCombo_->setCurrentIndex(moduleCombo_->findData(module_));
    modelCombo_->setCurrentIndex(modelCombo_->findData(part ? "model.native" : "model.analysis"));
    modelCombo_->setToolTip(modelCombo_->currentText());
    {
        const QSignalBlocker block(modelTree_);
        auto *root = modelTree_->currentItem();
        while (root && root != partRoot_ && root != inputRoot_)
            root = root->parent();
        if (part && root == inputRoot_ && root)
            parts_->restoreTreeSelection();
        if (!part && !native_ && root != inputRoot_ && inputRoot_)
            modelTree_->setCurrentItem(inputRoot_);
    }
    addViewAction_->setEnabled(!part);
    linkViewsAction_->setEnabled(!part && views_.size() > 1);
    if (treeTabs_->property("resultMode").toBool() != results) {
        treeTabs_->setProperty("resultMode", results);
        treeTabs_->setCurrentIndex(results ? 1 : 0);
    }
    setWindowTitle(tr("CAEStudio — %1").arg(part ? parts_->title() : workingDirectory_));
    prompt_->setText(part               ? parts_->prompt()
                     : solving_         ? tr("正在求解，请在消息区查看进度。")
                     : results          ? tr("请选择分析步、输出变量和分量。Ctrl+R 打开云图设置。")
                     : meshOnlyPreview_ ? tr("仅预览网格。选择节点或单元查看详情，Ctrl+J 剖切。")
                                        : tr("选择节点或单元查看详情。Ctrl+I 查看分析步，F5 求解，Ctrl+R 查看结果。"));
    refreshProject();
    syncResultBar();
}

void MainWindow::closeEvent(QCloseEvent *event) {
    if (!solving_ && parts_->confirmClose())
        QMainWindow::closeEvent(event);
    else
        event->ignore();
}

void MainWindow::resizeEvent(QResizeEvent *event) {
    QMainWindow::resizeEvent(event);
    if (vertical_ && horizontal_)
        sizePanels();
}
void MainWindow::sizePanels() {
    const int w = width(), h = height();
    const int tree = qBound(158, qRound(treeRatio_ * w), qMax(158, w - 625));
    const int log = qBound(80, qRound(logRatio_ * h), qMax(80, h - 485));
    horizontal_->setSizes({tree, w - tree - 4});
    vertical_->setSizes({qMax(250, centralWidget()->height() - log - 4), log});
}

void MainWindow::setupObjects() {
    auto add = [this](QTreeWidgetItem *parent, QString id, QString title, int module = 0, QString key = QString{},
                      QString icon = "folder") {
        auto *item = branch(parent, title, icon);
        nodes_[id] = item;
        item->setData(0, Qt::UserRole + 4, id);
        item->setData(0, Qt::UserRole + 5, title);
        if (module) {
            item->setData(0, Qt::UserRole + 2, module);
            item->setData(0, Qt::UserRole + 3, key);
        } else {
            item->setDisabled(true);
            item->setToolTip(0, title + tr(" · 暂未实现"));
        }
        return item;
    };
    auto container = [&](QString id, QString title, int module, QString key, QString icon) {
        auto *item = add(partRoot_, id, title, module, key, icon);
        add(item, id + ".1", {}, module, key, icon);
    };
    container("materials", tr("材料"), Property, "property", "model");
    add(partRoot_, "calibration", tr("校准"));
    container("sections", tr("截面"), Property, "section", "section");
    add(partRoot_, "profiles", tr("型材"));
    auto *assembly = add(partRoot_, "assembly", tr("装配"), Assembly, "assembly", "block");
    auto *instances = add(assembly, "instances", tr("实例"), Assembly, "assembly", "block");
    add(instances, "instances.1", {}, Assembly, "assembly", "block");
    auto *steps = add(partRoot_, "steps", tr("分析步"), Step, "step", "analysis-steps");
    add(steps, "initial", "Initial", Step, {}, "analysis-steps");
    add(steps, "steps.1", {}, Step, "step", "analysis-steps");
    for (auto [key, title] : QList<QPair<QString, QString>>{{"fieldRequests", tr("场输出请求")},
                                                            {"historyRequests", tr("历史输出请求")},
                                                            {"timePoints", tr("时间点")},
                                                            {"ale", tr("ALE 自适应网格约束")},
                                                            {"interactions", tr("相互作用")},
                                                            {"interactionProperties", tr("相互作用属性")},
                                                            {"contactControls", tr("接触控制")},
                                                            {"contactInit", tr("接触初始化")},
                                                            {"contactStabilization", tr("接触稳定")},
                                                            {"constraints", tr("约束")},
                                                            {"connectors", tr("连接器截面")},
                                                            {"fields.base", tr("场")},
                                                            {"amplitudes", tr("幅值")}})
        add(partRoot_, key, title);
    add(assembly, "sets", tr("部件集合"), Load, "set");
    add(assembly, "surfaces", tr("部件表面"), Load, "surface");
    container("loads", tr("载荷"), Load, "pressure", "show-loads");
    container("bcs", tr("边界条件"), Load, "fixed", "show-boundaries");
    add(nodes_["bcs"], "bcs.2", {}, Load, "displacement", "show-boundaries");
    add(partRoot_, "fields", tr("预定义场"));
    add(partRoot_, "remesh", tr("重划网格规则"));
    auto *analysis = branch(modelTree_->invisibleRootItem(), tr("分析"), "solve");
    analysis->setExpanded(true);
    auto *jobs = add(analysis, "jobs", tr("作业"), Job, "createJob", "solve");
    add(jobs, "jobs.1", {}, Job, "jobs", "solve");
}
void MainWindow::syncObjects() {
    if (!nodes_.contains("steps"))
        return;
    QSignalBlocker block(modelTree_);
    auto current = modelTree_->currentItem();
    auto focus = current ? current->data(0, Qt::UserRole + 6).toString() : QString{};
    const auto &s = project_.study;
    auto entry = [this](QString key, bool exists, QString label) {
        auto *item = nodes_[key];
        item->setHidden(!exists);
        item->setText(0, label);
        item->setToolTip(0, label);
    };
    for (bool surface : {false, true}) {
        auto root = nodes_[surface ? "surfaces" : "sets"];
        int i = 0;
        for (auto &r : s.regions)
            if (r.surface == surface) {
                auto child = i < root->childCount() ? root->child(i) : branch(root, "", "folder");
                i++;
                child->setData(0, Qt::UserRole + 2, Load);
                child->setData(0, Qt::UserRole + 3, surface ? "surface" : "set");
                child->setData(0, Qt::UserRole + 6, r.id);
                child->setText(0, r.name + " · " + r.roles.join(", ") + (s.bound(r) ? QString{} : tr(" [失效]")));
                child->setToolTip(0, child->text(0));
            }
        while (root->childCount() > i)
            delete root->takeChild(i);
        root->setText(0, root->data(0, Qt::UserRole + 5).toString() + QString(" (%1)").arg(i));
    }
    entry("materials.1", project_.material, project_.materialName);
    entry("sections.1", project_.section, project_.sectionName);
    entry("instances.1", project_.instance, project_.instanceName);
    entry("steps.1", project_.step, project_.stepName);
    for (bool load : {false, true}) {
        QString root = load ? "loads" : "bcs";
        auto parent = nodes_[root];
        int i = 0;
        for (auto &c : s.conditions)
            if (c.load() == load) {
                auto r = s.find(c.region);
                auto id = root + "." + QString::number(++i);
                if (!nodes_.contains(id))
                    nodes_[id] = branch(parent, "", load ? "show-loads" : "show-boundaries");
                auto item = nodes_[id];
                item->setData(0, Qt::UserRole + 2, Load);
                item->setData(0, Qt::UserRole + 3, c.type);
                item->setData(0, Qt::UserRole + 6, c.id);
                item->setData(0, Qt::UserRole + 4, id);
                QString detail;
                if (load)
                    detail = QString(" · %1 MPa").arg(c.pressure);
                else
                    for (int d = 0; d < 3; ++d)
                        if (c.u[d])
                            detail += QString(" U%1=%2").arg(d + 1).arg(*c.u[d]);
                entry(id, true,
                      c.name + " · " + r->name + " · " + r->roles.join(", ") + detail +
                          (s.bound(*r) && validRole(r->roles.value(0).toStdString()) ? QString{} : tr(" [失效，重选]")));
            }
        for (; i < parent->childCount(); ++i)
            parent->child(i)->setHidden(true);
    }
    if (!focus.isEmpty()) {
        QTreeWidgetItem *match = nullptr;
        for (QTreeWidgetItemIterator it(modelTree_); *it; ++it)
            if (!(*it)->isHidden() && (*it)->data(0, Qt::UserRole + 6) == focus) {
                match = *it;
                break;
            }
        modelTree_->setCurrentItem(match);
        if (!match && !pick_)
            previewRegion({});
    }
    entry("jobs.1", !project_.jobName.isEmpty(), project_.jobName + " · " + (solving_ ? tr("运行中") : jobStatus_));
    for (auto key : {"materials", "sections", "instances", "steps", "bcs", "loads", "jobs"}) {
        auto *node = nodes_[key];
        int count = 0;
        for (int i = 0; i < node->childCount(); ++i)
            if (!node->child(i)->isHidden())
                ++count;
        node->setText(0, node->data(0, Qt::UserRole + 5).toString() + QString(" (%1)").arg(count));
        auto font = node->font(0);
        font.setUnderline(node->data(0, Qt::UserRole + 2).toInt() == module_);
        node->setFont(0, font);
    }
    nodes_["jobs"]->setData(0, Qt::UserRole + 3, project_.jobName.isEmpty() ? "createJob" : "jobs");
    auto *parts = nodes_["parts"];
    if (parts->childCount() != 1)
        return;
    auto *part = parts->child(0);
    auto detail = [&](QString id, QString label, int module, QString key) {
        QTreeWidgetItem *node = nullptr;
        for (int j = 0; j < part->childCount(); ++j)
            if (part->child(j)->data(0, Qt::UserRole + 4) == id)
                node = part->child(j);
        if (!node)
            node = branch(part, label);
        node->setData(0, Qt::UserRole + 4, id);
        node->setData(0, Qt::UserRole + 2, module);
        node->setData(0, Qt::UserRole + 3, key);
        node->setText(0, label);
        node->setToolTip(0, label);
    };
    detail("assignment", tr("截面赋予 (%1)").arg(project_.assigned ? 1 : 0), Property, "assign");
    detail("regions", tr("区域 (%1)").arg(s.regions.size()), Load, "set.manager");
    detail("grid", native_ ? tr("网格 (%1 单元)").arg(native_->mesh.elements.size()) : tr("网格 (0)"), Mesh, "mesh");
}
