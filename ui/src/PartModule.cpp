#include "PartModule.h"
#include "MinimalUi.h"
#include "PartViewport.h"

#include <QAction>
#include <QActionGroup>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSet>
#include <QSignalBlocker>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <stdexcept>

namespace {
const QStringList bases = {QStringLiteral("长方体"), QStringLiteral("圆柱体"), QStringLiteral("球体")};
const QStringList icons = {"block", "cylinder", "sphere"};
const QString filter = QStringLiteral("CAEStudio 部件文件 (*.cspart)");

QIcon icon(const QString &name) { return loadUiIcon(":/icons/" + name + ".svg"); }
QString number(double value) { return QString::number(value, 'g', 10); }

class Change final : public QUndoCommand {
public:
    Change(const QString &name, std::function<void(bool)> update) : QUndoCommand(name), update_(std::move(update)) {}
    void undo() override { update_(false); }
    void redo() override { update_(true); }

private:
    std::function<void(bool)> update_;
};

QDoubleSpinBox *dimension(QFormLayout *form, const QString &label, double value, bool position = false) {
    auto *field = new CompactDoubleSpinBox;
    field->setDecimals(6);
    field->setRange(position ? -1.e6 : 0.001, 1.e6);
    field->setValue(value);
    field->setMinimumWidth(156);
    field->setAccessibleName(label);
    form->addRow(label, field);
    return field;
}
QFormLayout *formFor(QDialog &dialog, const QString &title) {
    dialog.setWindowTitle(title);
    dialog.setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(17, 15, 17, 14);
    layout->setSpacing(16);
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setVerticalSpacing(10);
    layout->addLayout(form);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("确定"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    return form;
}
}  // namespace

PartModule::PartModule(QWidget *parent) : QWidget(parent) {
    auto action = [this](const QString &key, const QString &label, auto callback) {
        auto *a = new QAction(icon(key), label, this);
        a->setObjectName("part." + key);
        connect(a, &QAction::triggered, this, callback);
        return a;
    };
    new_ = action("model", tr("新建部件文件"), [this] {
        if (confirmClose())
            reset({}, {});
    });
    load_ = action("folder", tr("打开部件文件…"), [this] { open(); });
    save_ = action("save", tr("保存部件文件"), [this] { save(false); });
    new_->setShortcut(QKeySequence::New);
    load_->setShortcut(QKeySequence("Ctrl+Shift+O"));
    save_->setShortcut(QKeySequence::Save);
    create_ = action("part", tr("创建部件…"), [this] { editBase(0); });
    create_->setShortcut(QKeySequence("Ctrl+P"));
    block_ = action("block", tr("长方体…"), [this] { editBase(0); });
    cylinder_ = action("cylinder", tr("圆柱体…"), [this] { editBase(1); });
    sphere_ = action("sphere", tr("球体…"), [this] { editBase(2); });
    hole_ = action("hole", tr("切除通孔…"), [this] { editHole(-1); });
    edit_ = action("edit", tr("编辑特征…"), [this] { editFeature(); });
    remove_ = action("remove", tr("删除选中项"), [this] { removeFeature(); });
    properties_ = action("query", tr("几何属性…"), [this] { showProperties(); });
    undo_ = history_.createUndoAction(this, tr("撤销"));
    redo_ = history_.createRedoAction(this, tr("重做"));
    undo_->setObjectName("part.undo");
    redo_->setObjectName("part.redo");
    history_.setUndoLimit(40);
    undo_->setIcon(icon("undo"));
    redo_->setIcon(icon("redo"));
    undo_->setShortcut(QKeySequence::Undo);
    redo_->setShortcut(QKeySequence::Redo);
    connect(&history_, &QUndoStack::cleanChanged, this, &PartModule::changed);

    auto *main = new QHBoxLayout(this);
    main->setContentsMargins(0, 0, 0, 0);
    main->setSpacing(0);
    main->addWidget(makeModuleToolbox(
        {{tr("部件"), {create_, properties_}}, {tr("实体"), {block_, cylinder_, sphere_, hole_}}, {tr("特征"), {edit_, remove_}}}));
    view_ = new PartViewport(this);
    view_->setObjectName("PartViewport");
    view_->setAccessibleName(tr("几何视口"));
    main->addWidget(view_, 1);
    auto *overlay = new QVBoxLayout(view_);
    overlay->setContentsMargins(16, 12, 16, 12);
    caption_ = new QLabel;
    caption_->setTextFormat(Qt::PlainText);
    caption_->setAttribute(Qt::WA_TransparentForMouseEvents);
    caption_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    caption_->setStyleSheet("color: #e1ebf7; background:transparent; font-weight:600;");
    overlay->addWidget(caption_);
    overlay->addStretch();
    welcome_ = new QWidget;
    auto *start = new QVBoxLayout(welcome_);
    start->setSpacing(10);
    auto *symbol = new QLabel;
    symbol->setPixmap(icon("part").pixmap(60, 60));
    symbol->setAlignment(Qt::AlignCenter);
    start->addWidget(symbol);
    auto *heading = new QLabel(tr("创建第一个部件"));
    heading->setStyleSheet("color:white;font-size:18px;font-weight:600;");
    start->addWidget(heading, 0, Qt::AlignCenter);
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    for (auto *a : {block_, cylinder_, sphere_}) {
        auto *button = new QToolButton;
        button->setDefaultAction(a);
        button->setText(bases.at(buttons->count()));
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setIconSize(QSize(23, 23));
        button->setCursor(Qt::PointingHandCursor);
        button->setStyleSheet("QToolButton{background:#e1ebf7;border:1px solid #adbed0;border-radius:3px;padding:6px;color:#183655;}"
                              "QToolButton:hover{background:white;}");
        buttons->addWidget(button);
    }
    start->addLayout(buttons);
    auto *openInput = new QPushButton(tr("或打开 INP 工作目录   Ctrl+O"));
    openInput->setCursor(Qt::PointingHandCursor);
    openInput->setStyleSheet("QPushButton{color:#eef5ff;background:transparent;border:0;padding:4px;}"
                             "QPushButton:hover{text-decoration:underline;}");
    connect(openInput, &QPushButton::clicked, this, &PartModule::openInp);
    start->addWidget(openInput);
    overlay->addWidget(welcome_, 0, Qt::AlignCenter);
    overlay->addStretch();
    metrics_ = new QLabel;
    metrics_->setAttribute(Qt::WA_TransparentForMouseEvents);
    metrics_->setStyleSheet("color:#f5f9ff;background:transparent;");
    metrics_->setAlignment(Qt::AlignRight);
    metrics_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    overlay->addWidget(metrics_);
    connect(view_, &PartViewport::faceSelected, this, [this](int index) {
        updateTitle();
        selectedRegion_ = -1;
        if (current_ < 0 || index < 0)
            return;
        const auto &face = parts_.at(current_).solid->faces.at(index);
        selectedRegion_ = face.region;
        const auto info = tr("面 %1    面积 %2").arg(index + 1).arg(number(face.area));
        metrics_->setText(info);
        emit message(info);
    });
    const QStringList names = {tr("等轴测"), tr("前视"), tr("俯视"), tr("右视")};
    const QStringList keys = {"iso", "front", "top", "right"};
    for (int i = 0; i < 4; ++i)
        directions_ << action(keys[i], names[i], [this, i] { view_->orient(i); });
}

void PartModule::createMenus(QMenu *file, QMenu *edit, QMenu *part, QMenu *shape, QMenu *view, QToolBar *bar) {
    file->addActions({new_, load_, save_});
    auto *saveAs = file->addAction(tr("部件文件另存为…"), QKeySequence::SaveAs, this, [this] { save(true); });
    edit->addActions({undo_, redo_});
    part->addActions({create_, properties_});
    shape->addActions({block_, cylinder_, sphere_, hole_});
    edit->addSeparator();
    edit->addActions({edit_, remove_});
    view->addActions(directions_);
    bar->addActions({new_, load_, save_});
    bar->addSeparator();
    bar->addActions({undo_, redo_});
    bar->addSeparator();
    bar->addActions(directions_);
    commands_ = new QActionGroup(this);
    commands_->setExclusive(false);
    for (auto *a : {new_, load_, save_, saveAs, undo_, redo_, create_, properties_, block_, cylinder_, sphere_, hole_, edit_, remove_})
        commands_->addAction(a);
    for (auto *a : directions_)
        commands_->addAction(a);
}

void PartModule::setActive(bool active) { commands_->setEnabled(active); }

void PartModule::restoreTreeSelection() {
    auto *node = current_ < 0 ? root_ : root_->child(current_);
    if (current_ >= 0 && feature_ != -1)
        node = node->child(feature_ == -2 ? 0 : feature_ + 1);
    root_->treeWidget()->setCurrentItem(node);
}

void PartModule::setupContext(QWidget *row) {
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(new QLabel(tr("部件")));
    selector_ = new QComboBox;
    selector_->setObjectName("PartSelector");
    selector_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    selector_->setMinimumWidth(108);
    selector_->setMaximumWidth(220);
    selector_->setPlaceholderText(tr("尚无部件"));
    layout->addWidget(selector_, 1);
    auto *add = new QToolButton;
    add->setDefaultAction(create_);
    add->setIconSize({20, 20});
    layout->addWidget(add);
    layout->addStretch();
    layout->addWidget(new QLabel(tr("显示")));
    auto *style = new QComboBox;
    style->addItems({tr("着色并显示边线"), tr("着色"), tr("三角线框")});
    layout->addWidget(style);
    connect(style, &QComboBox::currentIndexChanged, view_, &PartViewport::setStyle);
    connect(selector_, &QComboBox::activated, this, [this](int index) { display(index); });
}

void PartModule::fit() { view_->fit(); }

QString PartModule::title() const {
    return (path_.isEmpty() ? QString("Model-1") : QFileInfo(path_).fileName()) +
           (history_.isClean() ? QString{} : QStringLiteral(" *"));
}

QString PartModule::prompt() const {
    if (current_ < 0)
        return tr("请选择实体类型，或双击模型树中的“部件”创建三维实体。");
    return tr("单击面查询面积，双击树中特征修改参数。左键旋转 · 中键平移 · 滚轮缩放");
}

void PartModule::setupTree(QTreeWidgetItem *root) {
    root_ = root;
    display(-1);
}

void PartModule::refreshTree() {
    auto *tree = root_->treeWidget();
    const QSignalBlocker block(tree);
    qDeleteAll(root_->takeChildren());
    root_->setText(0, tr("部件 (%1)").arg(parts_.size()));
    root_->setToolTip(0, tr("双击创建部件"));
    for (int i = 0; i < parts_.size(); ++i) {
        const auto &part = parts_.at(i);
        const int base = int(part.params.base);
        auto *node = new QTreeWidgetItem(root_, {part.name});
        node->setIcon(0, icon(icons[base]));
        node->setData(0, Qt::UserRole, i);
        node->setData(0, Qt::UserRole + 1, -1);
        auto *baseItem = new QTreeWidgetItem(node, {tr("基体 · %1").arg(bases[base])});
        baseItem->setIcon(0, icon(icons[base]));
        baseItem->setData(0, Qt::UserRole, i);
        baseItem->setData(0, Qt::UserRole + 1, -2);
        for (int h = 0; h < int(part.params.holes.size()); ++h) {
            auto *hole = new QTreeWidgetItem(node, {tr("切除通孔-%1").arg(h + 1)});
            hole->setIcon(0, icon("hole"));
            hole->setData(0, Qt::UserRole, i);
            hole->setData(0, Qt::UserRole + 1, h);
        }
        node->setExpanded(current_ == i);
    }
    root_->setExpanded(true);
    restoreTreeSelection();
}

void PartModule::activateTreeItem(QTreeWidgetItem *item, bool edit) {
    if (item == root_) {
        if (edit)
            create_->trigger();
        return;
    }
    if (!item->data(0, Qt::UserRole).isValid())
        return;
    const int index = item->data(0, Qt::UserRole).toInt();
    const int feature = item->data(0, Qt::UserRole + 1).toInt();
    if (index != current_)
        view_->showSolid(parts_.at(index).solid.get());
    selectedRegion_ = -1;
    current_ = index;
    feature_ = feature;
    selector_->setCurrentIndex(index);
    updateTitle();
    if (edit)
        editFeature();
}

void PartModule::treeMenu(QTreeWidgetItem *item, const QPoint &global) {
    QMenu menu;
    if (item == root_)
        menu.addAction(create_);
    else {
        activateTreeItem(item, false);
        menu.addActions({edit_, hole_, properties_, remove_});
    }
    menu.exec(global);
}

void PartModule::updateTitle() {
    bool has = current_ >= 0;
    welcome_->setVisible(!has);
    for (auto *action : {hole_, properties_, edit_})
        action->setEnabled(has);
    remove_->setEnabled(has && feature_ != -2);
    remove_->setText(feature_ >= 0 ? tr("删除通孔") : tr("删除部件"));
    edit_->setText(feature_ >= 0 ? tr("编辑通孔…") : tr("编辑基体…"));
    caption_->setText(has ? tr("视口 1    /    %1").arg(parts_.at(current_).name) : tr("视口 1"));
    if (has) {
        auto &s = *parts_.at(current_).solid;
        metrics_->setText(tr("1 个实体    %1 个面    体积 %2").arg(s.faces.size()).arg(number(s.volume)));
    } else
        metrics_->clear();
}

void PartModule::display(int index, int feature) {
    selectedRegion_ = -1;
    current_ = index;
    feature_ = feature;
    selector_->clear();
    for (const auto &part : parts_)
        selector_->addItem(part.name);
    selector_->setCurrentIndex(index);
    selector_->setEnabled(!parts_.empty());
    view_->showSolid(index < 0 ? nullptr : parts_.at(index).solid.get());
    refreshTree();
    updateTitle();
    emit changed();
}

void PartModule::editBase(int base) {
    const bool create = base >= 0;
    if (!create && current_ < 0)
        return;
    Part part = create ? Part{} : parts_.at(current_);
    auto &p = part.params;
    QDialog dialog(this);
    auto *form = formFor(dialog, create ? tr("创建部件") : tr("编辑基体"));
    auto *name = new QLineEdit;
    name->setMaxLength(64);
    name->setObjectName("PartName");
    auto duplicate = [&](const QString &text) {
        for (int i = 0; i < parts_.size(); ++i)
            if ((create || i != current_) && parts_.at(i).name.compare(text, Qt::CaseInsensitive) == 0)
                return true;
        return false;
    };
    if (create) {
        int n = parts_.size();
        do {
            part.name = QString("Part-%1").arg(++n);
        } while (duplicate(part.name));
    }
    name->setText(part.name);
    form->addRow(tr("名称"), name);
    form->addRow(tr("建模空间"), new QLabel(tr("三维 · 实体")));
    auto *kind = new QComboBox;
    for (int i = 0; i < bases.size(); ++i)
        kind->addItem(icon(icons[i]), bases[i]);
    kind->setCurrentIndex(create ? base : int(p.base));
    // 已有通孔的定位基准依赖基体类型。
    kind->setEnabled(create);
    form->addRow(tr("基体特征"), kind);
    auto *length = dimension(form, tr("长度 X"), p.length);
    auto *width = dimension(form, tr("宽度 Y"), p.width);
    auto *radius = dimension(form, tr("半径"), p.radius);
    auto *height = dimension(form, tr("高度 Z"), p.height);
    auto *hint = new QLabel;
    hint->setStyleSheet("color:#415f80;");
    form->addRow(hint);
    auto changeType = [&](int type) {
        form->setRowVisible(length, type == 0);
        form->setRowVisible(width, type == 0);
        form->setRowVisible(radius, type != 0);
        form->setRowVisible(height, type != 2);
        hint->setText(type == 0   ? tr("从原点向 X、Y、Z 正方向延伸。")
                      : type == 1 ? tr("底面圆心位于原点，沿 Z 正方向拉伸。")
                                  : tr("球心位于原点。"));
        dialog.adjustSize();
    };
    connect(kind, &QComboBox::currentIndexChanged, &dialog, changeType);
    changeType(kind->currentIndex());
    name->selectAll();
    while (dialog.exec() == QDialog::Accepted) {
        part.name = name->text().trimmed();
        if (part.name.isEmpty() || duplicate(part.name)) {
            QMessageBox::warning(this, tr("名称无效"), tr("请填写不重复的部件名称。"));
            continue;
        }
        p.base = cad::Base(kind->currentIndex());
        p.length = length->value();
        p.width = width->value();
        p.height = height->value();
        p.radius = radius->value();
        try {
            commit(part, create, -1, create ? tr("创建部件") : tr("编辑基体"));
            return;
        } catch (const std::exception &e) {
            QMessageBox::warning(this, tr("无法生成实体"), QString::fromUtf8(e.what()));
        }
    }
}

void PartModule::editHole(int index) {
    if (current_ < 0)
        return;
    auto part = parts_.at(current_);
    auto &p = part.params;
    const bool box = p.base == cad::Base::Block;
    const double size = box ? std::min(p.length, p.width) : 2 * p.radius;
    const auto hole = index < 0 ? cad::Hole{box ? p.length / 2 : 0, box ? p.width / 2 : 0, size / 5} : p.holes.at(index);
    QDialog dialog(this);
    auto *form = formFor(dialog, index < 0 ? tr("切除通孔") : tr("编辑通孔"));
    form->addRow(tr("切除方向"), new QLabel(tr("沿 Z 轴 · 贯穿全部")));
    auto *x = dimension(form, tr("孔心 X"), hole.x, true);
    auto *y = dimension(form, tr("孔心 Y"), hole.y, true);
    auto *r = dimension(form, tr("半径"), hole.radius);
    form->addRow(new QLabel(box ? tr("基体范围    X  0 – %1    Y  0 – %2").arg(number(p.length), number(p.width))
                                : tr("基体投影    圆心 (0, 0)    半径 %1").arg(number(p.radius))));
    if (index < 0)
        p.holes.emplace_back(hole);
    const int selected = index < 0 ? int(p.holes.size()) - 1 : index;
    while (dialog.exec() == QDialog::Accepted) {
        p.holes[selected] = {x->value(), y->value(), r->value()};
        try {
            commit(part, false, selected, index < 0 ? tr("切除通孔") : tr("编辑通孔"));
            return;
        } catch (const std::exception &e) {
            QMessageBox::warning(this, tr("无法切除"), QString::fromUtf8(e.what()));
        }
    }
}

void PartModule::editFeature() {
    if (feature_ >= 0)
        editHole(feature_);
    else
        editBase(-1);
}

void PartModule::commit(Part part, bool append, int feature, const QString &operation) {
    part.solid = std::make_shared<cad::Solid>(cad::build(part.params));
    auto parts = parts_;
    if (append)
        parts.append(part);
    else
        parts[current_] = part;
    apply(parts, append ? int(parts.size()) - 1 : current_, feature, operation);
}

void PartModule::apply(Parts parts, int index, int feature, const QString &operation) {
    history_.push(new Change(
        operation, [this, old = parts_, oldIndex = current_, previous = feature_, parts, index, feature, operation](bool forward) {
            parts_ = forward ? parts : old;
            display(forward ? index : oldIndex, forward ? feature : previous);
            emit message((forward ? operation : tr("撤销%1").arg(operation)) +
                         (current_ < 0 ? QString{} : "    " + parts_.at(current_).name));
        }));
}

void PartModule::removeFeature() {
    if (current_ < 0 || feature_ == -2)
        return;
    if (feature_ >= 0) {
        auto part = parts_.at(current_);
        part.params.holes.erase(part.params.holes.begin() + feature_);
        try {
            commit(part, false, -1, tr("删除通孔"));
        } catch (const std::exception &e) {
            QMessageBox::warning(this, tr("无法重建"), QString::fromUtf8(e.what()));
        }
    } else {
        if (QMessageBox::question(this, tr("删除部件"), tr("删除部件“%1”及其全部特征？").arg(parts_.at(current_).name),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        auto parts = parts_;
        parts.removeAt(current_);
        apply(parts, std::min(current_, int(parts.size()) - 1), -1, tr("删除部件"));
    }
}

void PartModule::showProperties() {
    if (current_ < 0)
        return;
    const auto &part = parts_.at(current_);
    const auto &s = *part.solid;
    const auto &c = s.center;
    const auto text = tr("部件    %1\n基体    %2\n通孔    %3\n几何面    %4\n\n体积    %5\n表面积    %6\n形心    (%7, %8, %9)")
                          .arg(part.name, bases[int(part.params.base)])
                          .arg(part.params.holes.size())
                          .arg(s.faces.size())
                          .arg(number(s.volume), number(s.area), number(c[0]), number(c[1]), number(c[2]));
    QMessageBox box(QMessageBox::Information, tr("几何属性"), text, QMessageBox::Ok, this);
    box.setTextFormat(Qt::PlainText);
    box.setTextInteractionFlags(Qt::TextSelectableByMouse);
    box.exec();
}

bool PartModule::confirmClose() {
    if (confirmProject && !confirmProject()) return false;
    if (history_.isClean())
        return true;
    auto button = QMessageBox::question(this, tr("保存修改"), tr("部件文件有未保存的修改，是否保存？"),
                                        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    return button == QMessageBox::Discard || (button == QMessageBox::Save && save(false));
}

bool PartModule::save(bool choosePath) {
    QString path = path_;
    if (path.isEmpty() || choosePath) {
        path = QFileDialog::getSaveFileName(this, tr("保存部件文件"), path.isEmpty() ? "Model-1.cspart" : path, filter);
        if (path.isEmpty())
            return false;
        if (!path.endsWith(".cspart", Qt::CaseInsensitive)) {
            path += ".cspart";
            if (QFileInfo::exists(path) &&
                QMessageBox::question(this, tr("确认覆盖"), tr("文件 %1 已存在，是否替换？").arg(path),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return false;
        }
    }
    QJsonArray array;
    for (const auto &part : parts_) {
        const auto &p = part.params;
        QJsonArray holes;
        for (const auto &hole : p.holes)
            holes.append(QJsonArray{hole.x, hole.y, hole.radius});
        array.append(QJsonObject{{"name", part.name},
                                 {"base", icons[int(p.base)]},
                                 {"length", p.length},
                                 {"width", p.width},
                                 {"height", p.height},
                                 {"radius", p.radius},
                                 {"holes", holes}});
    }
    const auto bytes = QJsonDocument(QJsonObject{{"version", 1}, {"parts", array}}).toJson();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        QMessageBox::warning(this, tr("保存失败"), file.errorString());
        return false;
    }
    path_ = path;
    history_.setClean();
    emit changed();
    emit message(tr("已保存部件文件 %1").arg(path));
    return true;
}

void PartModule::open() {
    if (!confirmClose())
        return;
    const auto path = QFileDialog::getOpenFileName(this, tr("打开部件文件"), path_, filter);
    if (path.isEmpty())
        return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("打开失败"), file.errorString());
        return;
    }
    const auto document = QJsonDocument::fromJson(file.readAll()).object();
    try {
        if (document.value("version").toInt() != 1 || !document.value("parts").isArray())
            throw std::runtime_error("部件文件格式或版本无效。");
        Parts parts;
        QSet<QString> names;
        for (const auto &value : document.value("parts").toArray()) {
            const auto data = value.toObject();
            Part part;
            part.name = data.value("name").toString().trimmed();
            const auto key = part.name.toCaseFolded();
            if (key.isEmpty() || key.size() > 64 || names.contains(key) || !data.value("holes").isArray())
                throw std::runtime_error("部件名称或特征列表无效。");
            names.insert(key);
            auto &p = part.params;
            p.base = cad::Base(icons.indexOf(data.value("base").toString()));
            p.length = data.value("length").toDouble();
            p.width = data.value("width").toDouble();
            p.height = data.value("height").toDouble();
            p.radius = data.value("radius").toDouble();
            for (const auto &entry : data.value("holes").toArray()) {
                auto h = entry.toArray();
                if (h.size() != 3 || !h[0].isDouble() || !h[1].isDouble() || !h[2].isDouble())
                    throw std::runtime_error("通孔参数无效。");
                p.holes.push_back({h[0].toDouble(), h[1].toDouble(), h[2].toDouble()});
            }
            part.solid = std::make_shared<cad::Solid>(cad::build(p));
            parts.append(part);
        }
        reset(parts, path);
    } catch (const std::exception &e) {
        QMessageBox::warning(this, tr("无法重建部件文件"), QString::fromUtf8(e.what()));
    }
}

void PartModule::reset(Parts parts, const QString &path) {
    emit documentReplaced();
    path_ = path;
    parts_ = std::move(parts);
    history_.clear();
    display(parts_.isEmpty() ? -1 : 0);
    emit message(path_.isEmpty() ? tr("已新建部件文件") : tr("已打开部件文件 %1").arg(path_));
}

void PartModule::restoreProject(QString name, cad::Parameters p, std::shared_ptr<const cad::Solid> solid) {
    reset({Part{std::move(name), std::move(p), std::move(solid)}}, {});
}
