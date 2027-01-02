#include "MainWindow.h"
#include "PartModule.h"
#include "PartViewport.h"
#include "StudyEditor.h"
#include <QComboBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QTableWidget>
#include <QTreeWidget>
#include <cmath>
using Editor = cae::ui::StudyEditor;

void MainWindow::editCondition(PickDraft draft) {
    const bool fixed = draft.command == "fixed", pressure = draft.command == "pressure";
    auto &s = project_.study;
    auto preview = s;
    if (draft.roles.isEmpty() ||
        std::any_of(draft.roles.begin(), draft.roles.end(), [&](auto &role) { return !validRole(role.toStdString()); }))
        return;
    auto previousCondition = s.byId(draft.objectId);
    cae::Condition c = previousCondition ? *previousCondition : cae::Condition{cae::newId(), draft.name, {}, draft.command, fixed};
    c.name = draft.name;
    c.initial = draft.initial;
    if (!draft.regionId.isEmpty())
        c.region = draft.regionId;
    auto oldRegion = s.find(c.region);
    if (!oldRegion || oldRegion->roles != draft.roles || !s.bound(*oldRegion)) {
        int i = s.regions.size();
        QString label;
        do {
            label = (pressure ? "Surface-" : "Set-") + QString::number(++i);
        } while (std::any_of(s.regions.cbegin(), s.regions.cend(), [&](auto &r) { return r.name == label; }));
        auto region = s.makeRegion(label, pressure, draft.roles);
        c.region = region.id;
        preview.regions.append(region);
    }
    if (fixed)
        c.u = {0., 0., 0.};
    qsizetype position = previousCondition ? previousCondition - s.conditions.constData() : s.conditions.size();
    if (previousCondition)
        preview.conditions[position] = c;
    else
        preview.conditions.append(c);
    Editor dialog(this, pressure ? tr("编辑载荷 · Pressure") : tr("编辑边界条件"));
    dialog.setObjectName("ConditionParameters");
    auto caption = new QLabel(draft.name + " · " + draft.role + " · " + (c.initial ? "Initial" : project_.stepName));
    caption->setTextFormat(Qt::PlainText);
    caption->setWordWrap(true);
    dialog.form->addRow(caption);
    auto *previous = new QPushButton(tr("上一步 · 重新选择区域"));
    previous->setObjectName("condition.back");
    connect(previous, &QPushButton::clicked, &dialog, [&] { dialog.done(2); });
    std::array<QLineEdit *, 3> components{};
    QDoubleSpinBox *value = nullptr;
    if (pressure) {
        dialog.form->addRow(new QLabel(tr("均布 Uniform · 正压力指向实体内部")));
        value = dialog.number(tr("压力 (MPa)"), previousCondition ? c.pressure : 1.);
        auto *normalLabel = new QLabel;
        dialog.form->addRow(tr("方向预览"), normalLabel);
        auto directionPreview = [&, normalLabel](double x) {
            preview.conditions[position].pressure = x;
            normalLabel->setText(x > 0 ? tr("实体  ◀━━  外侧") : x < 0 ? tr("实体  ━━▶  外侧") : tr("零压力"));
            drawConditions(preview);
        };
        connect(value, &QDoubleSpinBox::valueChanged, &dialog, directionPreview);
        directionPreview(value->value());
    } else if (fixed) {
        dialog.form->addRow(new QLabel("ENCASTRE   U1 = U2 = U3 = 0"));
    } else {
        dialog.form->addRow(new QLabel(tr("空白为自由，输入 0 固定此方向。")));
        for (int i = 0; i < 3; ++i) {
            auto input = components[i] = new QLineEdit;
            input->setObjectName(QString("U%1").arg(i + 1));
            input->setPlaceholderText(tr("自由"));
            if (c.u[i])
                input->setText(QString::number(*c.u[i], 'g', 17));
            dialog.form->addRow(input->objectName() + " (mm)", input);
        }
    }
    dialog.form->addRow(previous);
    drawConditions(preview);
    bool accepted = dialog.apply();
    drawConditions(s);
    if (!accepted) {
        if (dialog.result() == 2)
            startPick(draft.command, draft.name, draft.editing, draft.role, draft.objectId, draft.regionId, draft.initial);
        return;
    }
    if (pressure)
        c.pressure = value->value();
    if (!fixed && !pressure) {
        c.u = {};
        for (int i = 0; i < 3; ++i) {
            auto text = components[i]->text().trimmed();
            if (text.isEmpty())
                continue;
            bool ok = false;
            double v = text.toDouble(&ok);
            if (!ok || !std::isfinite(v)) {
                appendLog(tr("位移数值无效"));
                return;
            }
            c.u[i] = v;
        }
    }
    preview.conditions[position] = c;
    QStringList replace, names;
    for (auto &other : s.conditions) {
        auto overlap = cae::normalOverlap(preview, c, other);
        if (overlap.empty())
            continue;
        auto r = s.find(other.region);
        if (overlap.size() != r->roles.size()) {
            appendLog(tr("%1 的部分区域与 %2 冲突，请先在管理器拆分或修改 %3").arg(c.name, other.name, r->name));
            return;
        }
        replace << other.id;
        names << other.name + " (" + r->name + ")";
    }
    if (!replace.empty()) {
        if (QMessageBox::question(this, tr("驱动区域冲突"),
                                  tr("同一面已指定法向条件。用 %1 替换以下完整对象？\n%2").arg(c.name, names.join(", ")),
                                  QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
            return;
        preview.conditions.removeIf([&](auto &item) { return replace.contains(item.id); });
    }

    try {
        cae::checkPressures(preview, native_ ? &*native_ : nullptr);
        cae::constraints(preview, native_ ? &*native_ : nullptr, false);
    } catch (const std::exception &e) {
        appendLog(QString::fromUtf8(e.what()));
        return;
    }
    auto next = project_;
    next.study = preview;
    if (!commitEdit(next, c.name))
        return;
    appendLog(c.name + " · " + draft.role);
    refreshProject();
}

void MainWindow::conditionDraft(QString command, QString name, QString role, QString object) {
    if (!project_.instance) {
        appendLog(tr("请在装配模块创建实例。"));
        return;
    }
    const bool load = command == "pressure";
    auto &pr = project_;
    Editor dialog(this, load ? tr("创建 / 编辑载荷") : tr("创建 / 编辑边界条件"));
    dialog.setObjectName("ConditionDraft");
    auto c = pr.study.byId(object);
    auto label = [&](QString id) -> QString {
        if (c)
            return c->name;
        QString base = id == "fixed" ? "BC-Fixed" : id == "pressure" ? "Pressure-1" : "BC-U", name = base;
        int n = 1;
        while (std::any_of(pr.study.conditions.cbegin(), pr.study.conditions.cend(),
                           [&](auto &t) { return t.name == name && t.load() == load; }))
            name = base + "-" + QString::number(++n);
        return name;
    };
    dialog.setWindowTitle(c ? (load ? tr("编辑载荷") : tr("编辑边界条件")) : (load ? tr("创建载荷") : tr("创建边界条件")));
    auto *input = new QLineEdit(name.isEmpty() ? label(command) : name);
    input->setMaxLength(64);
    input->setObjectName("ConditionName");
    dialog.form->addRow(tr("名称"), input);
    auto *step = new QComboBox;
    step->setObjectName("ConditionStep");
    step->addItem("Initial", "initial");
    if (pr.step)
        step->addItem(pr.stepName, "static");
    dialog.form->addRow(tr("分析步"), step);
    dialog.form->addRow(tr("类别"), new QLabel(tr("力学 · Mechanical")));
    auto *type = new QComboBox;
    type->setObjectName("ConditionType");
    if (load)
        type->addItem(tr("压力 · Pressure"), "pressure");
    else {
        type->addItem("Symmetry/Antisymmetry/Encastre", "fixed");
        type->addItem("Displacement/Rotation", "displacement");
    }
    type->setCurrentIndex(type->findData(command));
    dialog.form->addRow(tr("类型"), type);
    auto adjust = [&] {
        const bool fixed = type->currentData() == "fixed";
        step->setCurrentIndex(step->findData(fixed || (c && c->initial) || !pr.step ? "initial" : "static"));
        step->setEnabled(!fixed && !load);
        type->setEnabled(!c);
    };
    connect(type, &QComboBox::currentIndexChanged, &dialog, [&] {
        if (!input->isModified())
            input->setText(label(type->currentData().toString()));
        adjust();
    });
    adjust();
    if (load && !pr.step) {
        appendLog(tr("Initial 不能创建压力，请先创建静力步。"));
        return;
    }
    auto regions = new QComboBox;
    for (auto combo : {regions, step}) {
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setMinimumContentsLength(24);
    }
    regions->setObjectName("ConditionRegion");
    regions->addItem(tr("直接拾取几何面"));
    for (auto &r : pr.study.regions)
        if (r.surface == load && pr.study.bound(r))
            regions->addItem(r.name + " · " + r.roles.join(", "), r.id);
    if (c)
        regions->setCurrentIndex(qMax(0, regions->findData(c->region)));
    dialog.form->addRow(tr("复用区域"), regions);
    if (!dialog.apply(true))
        return;
    command = type->currentData().toString();
    const bool fixed = command == "fixed";
    if (load && step->currentData() != "static") {
        appendLog(tr("请先创建静力步。"));
        return;
    }
    name = input->text().trimmed();
    if (name.isEmpty())
        return;

    bool edit = c != nullptr;
    if (edit && role.isEmpty() && pr.study.bound(*pr.study.find(c->region)))
        role = pr.study.find(c->region)->roles.join(", ");
    auto region = regions->currentData().toString();
    if (auto r = pr.study.find(region))
        role = r->roles.join(", ");
    startPick(command, name, edit, role, c ? c->id : QString{}, region, step->currentData() == "initial");
}

bool MainWindow::validRole(const std::string &name) const {
    auto solid = parts_->solid();
    if (!solid || name.empty())
        return false;
    return std::count_if(solid->faces.begin(), solid->faces.end(), [&](auto &f) {
               return f.region >= 0 && f.region <= 6 && name == (f.region == 6 ? "Hole" : cae::sides[f.region]);
           }) == 1;
}
void MainWindow::conditionManager(bool pressure) {
    QDialog dialog(this);
    dialog.setWindowTitle(pressure ? tr("载荷管理器") : tr("边界条件管理器"));
    dialog.resize(qMin(820, width() - 45), qMin(390, height() - 60));
    auto layout = new QVBoxLayout(&dialog);
    auto table = new QTableWidget(0, 4);
    table->setStyleSheet("QAbstractItemView {selection-background-color:#cce3fa;selection-color:#123f6b;}"
                         "QAbstractItemView::item:selected {background:#cce3fa;color:#123f6b;}");
    layout->addWidget(table);
    table->setObjectName("ConditionTable");
    table->setHorizontalHeaderLabels({tr("名称"), tr("区域"), pressure ? tr("压力 (MPa)") : tr("约束 (mm)"), tr("生效步")});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(true);
    table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    table->horizontalHeader()->setStretchLastSection(true);
    table->verticalHeader()->hide();
    for (int i = 0; i < 4; ++i)
        table->setColumnWidth(i, i == 2 ? 200 : 180);
    auto &s = project_.study;
    QString focus = modelTree_->currentItem() ? modelTree_->currentItem()->data(0, Qt::UserRole + 6).toString() : QString{};
    int selected = 0;
    for (auto &c : std::as_const(s.conditions)) {
        if (c.load() != pressure)
            continue;
        int row = table->rowCount();
        table->insertRow(row);
        if (focus == c.id)
            selected = row;
        auto r = s.find(c.region);
        QStringList values;
        if (pressure)
            values << QString::number(c.pressure, 'g', 15);
        else
            for (int i = 0; i < 3; ++i)
                if (c.u[i])
                    values << QString("U%1=%2").arg(i + 1).arg(*c.u[i], 0, 'g', 15);
        bool valid = r && s.bound(*r) && !r->roles.empty() &&
                     std::all_of(r->roles.begin(), r->roles.end(), [&](auto role) { return validRole(role.toStdString()); });
        QString scope = c.initial ? (project_.step ? "Initial → " + project_.stepName : "Initial") : project_.stepName;
        QStringList cells{c.name, (valid ? QString{} : tr("[失效] ")) + (r ? r->name : QString{}), values.join(", "), scope};
        for (int i = 0; i < cells.size(); ++i) {
            auto item = new QTableWidgetItem(cells[i]);
            item->setToolTip(cells[i]);
            item->setData(Qt::UserRole, c.id);
            table->setItem(row, i, item);
        }
    }
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    buttons->button(QDialogButtonBox::Close)->setText(tr("关闭"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto button = [&](QString text, int code) {
        auto action = buttons->addButton(text, QDialogButtonBox::ActionRole);
        action->setEnabled(code == 1 || table->rowCount());
        connect(action, &QPushButton::clicked, &dialog, [&, code] { dialog.done(code); });
    };
    button(tr("创建…"), 1);
    button(tr("编辑区域 / 参数…"), 2);
    button(tr("删除"), 3);
    auto view = parts_->findChild<PartViewport *>();
    auto prior = view->selectedFaces();
    connect(table, &QTableWidget::currentCellChanged, &dialog, [&](int row) {
        if (row >= 0)
            if (auto c = s.byId(table->item(row, 0)->data(Qt::UserRole).toString()))
                previewRegion(c->region);
    });
    connect(table, &QTableWidget::cellActivated, &dialog, [&] { dialog.done(2); });
    if (table->rowCount())
        table->setCurrentCell(selected, 0);
    int code = dialog.exec();
    view->selectFaces(prior);
    if (code == 1) {
        conditionDraft(pressure ? "pressure" : "fixed");
        return;
    }
    if (!table->currentItem())
        return;
    auto id = table->currentItem()->data(Qt::UserRole).toString();
    auto c = s.byId(id);
    if (!c)
        return;
    if (code == 2)
        conditionDraft(c->type, {}, {}, id);
    if (code == 3 && QMessageBox::question(this, tr("删除"), tr("删除 %1 并使结果过期？").arg(c->name),
                                           QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes) {
        auto next = project_;
        next.study.conditions.removeIf([&](auto &item) { return item.id == id; });
        commitEdit(next, tr("删除 ") + c->name);
    }
}
