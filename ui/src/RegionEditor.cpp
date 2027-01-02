#include "MainWindow.h"
#include "PartModule.h"
#include "PartViewport.h"
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

void MainWindow::previewRegion(QString id) {
    auto &s = project_.study;
    auto r = s.find(id);
    QSet<int> indices;
    if (parts_->solid() && r && s.bound(*r)) {
        int i = 0;
        for (auto &f : parts_->solid()->faces) {
            if (f.region >= 0 && f.region <= 6 && r->roles.contains(f.region == 6 ? "Hole" : cae::sides[f.region]))
                indices.insert(i);
            ++i;
        }
    }
    parts_->findChild<PartViewport *>()->selectFaces(indices);
}
void MainWindow::regionDraft(bool surface, QString id, QString name, QStringList roles) {
    if (!parts_->parameters() || parts_->parameters()->base != cad::Base::Block || parts_->parameters()->holes.size() > 1) {
        appendLog(tr("请先建立单个长方体或单孔板。"));
        return;
    }
    auto &s = project_.study;
    auto r = s.find(id);
    if (r && name.isEmpty()) {
        name = r->name;
        if (s.bound(*r))
            roles = r->roles;
    }
    if (name.isEmpty()) {
        int n = 0;
        do {
            name = (surface ? "Surface-" : "Set-") + QString::number(++n);
        } while (std::any_of(s.regions.cbegin(), s.regions.cend(), [&](auto &t) { return t.name == name && t.surface == surface; }));
    }
    QDialog dlg(this);
    dlg.setObjectName("RegionDraft");
    dlg.setWindowTitle(surface ? tr("命名表面") : tr("面集合"));
    auto layout = new QVBoxLayout(&dlg);
    layout->addWidget(new QLabel(tr("来源部件 · ") + parts_->partName() + tr("  /  几何面")));
    auto input = new QLineEdit(name);
    input->setObjectName("RegionName");
    input->setMaxLength(64);
    layout->addWidget(input);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("继续…"));
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (!dlg.exec())
        return;
    name = input->text().trimmed();
    if (name.isEmpty() || std::any_of(s.regions.cbegin(), s.regions.cend(),
                                      [&](auto &t) { return t.name == name && t.surface == surface && t.id != id; })) {
        appendLog(tr("名称为空或已被同类区域使用"));
        return;
    }
    startPick(surface ? "surface" : "set", name, r != nullptr, roles.join(", "), id);
}
void MainWindow::finishRegion(PickDraft draft) {
    auto p = project_;
    auto &s = p.study;
    auto r = s.makeRegion(draft.name, draft.command == "surface", draft.roles);
    if (draft.editing) {
        for (auto &old : s.regions)
            if (old.id == draft.objectId) {
                r.id = old.id;
                old = r;
                break;
            }
    } else
        s.regions.append(r);
    if (commitEdit(p, draft.name)) {
        previewRegion(r.id);
        appendLog(draft.name + " · " + draft.role);
    }
}
void MainWindow::regionManager(bool surface) {
    QDialog dlg(this);
    dlg.setWindowTitle(surface ? tr("表面管理器") : tr("集合管理器"));
    dlg.resize(560, 300);
    auto layout = new QVBoxLayout(&dlg);
    layout->addWidget(new QLabel(tr("来源部件 · ") + parts_->partName() + tr("   恒等实例 · ") +
                                 (project_.instance ? project_.instanceName : tr("待建"))));
    auto list = new QListWidget;
    list->setStyleSheet("QAbstractItemView {selection-background-color:#cce3fa;selection-color:#123f6b;}"
                        "QAbstractItemView::item:selected {background:#cce3fa;color:#123f6b;}");
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    layout->addWidget(list);
    auto &s = project_.study;
    auto refs = [&](QString id) {
        QStringList names;
        for (auto &c : s.conditions)
            if (c.region == id)
                names << c.name;
        return names;
    };
    for (auto &r : s.regions)
        if (r.surface == surface) {
            QString detail = r.roles.join(", ");
            if (!s.bound(r) || r.roles.isEmpty() ||
                std::any_of(r.roles.begin(), r.roles.end(), [&](auto &role) { return !validRole(role.toStdString()); }))
                detail += tr(" [失效，请重选]");
            else if (native_) {
                try {
                    auto a = cae::resolveRegion(*native_, s, r);
                    detail += tr(" · %1 节点 / %2 单元面").arg(a.nodes.size()).arg(a.faces.size());
                } catch (const std::exception &e) {
                    detail += QString::fromUtf8(e.what());
                }
            }
            auto row = new QListWidgetItem(r.name + "    " + detail + tr("   引用 · ") + refs(r.id).join(", "), list);
            row->setData(Qt::UserRole, r.id);
            row->setToolTip(row->text());
        }
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    buttons->button(QDialogButtonBox::Close)->setText(tr("关闭"));
    layout->addWidget(buttons);
    auto add = [&](QString label, int code) {
        auto b = buttons->addButton(label, QDialogButtonBox::ActionRole);
        connect(b, &QPushButton::clicked, &dlg, [&, code] { dlg.done(code); });
        b->setEnabled(code == 1 || list->count() > 0);
    };
    add(tr("创建"), 1);
    add(tr("编辑 / 重选"), 2);
    add(tr("删除"), 3);
    add(tr("高亮"), 4);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(list, &QListWidget::itemActivated, &dlg, [&] { dlg.done(2); });
    connect(list, &QListWidget::currentItemChanged, &dlg, [&](auto *item) {
        if (item)
            previewRegion(item->data(Qt::UserRole).toString());
    });
    auto view = parts_->findChild<PartViewport *>();
    auto prior = view->selectedFaces();
    auto node = modelTree_->currentItem();
    auto idToShow = node ? node->data(0, Qt::UserRole + 6).toString() : QString{};
    int initial = 0;
    for (int i = 0; i < list->count(); ++i)
        if (list->item(i)->data(Qt::UserRole) == idToShow)
            initial = i;
    list->setCurrentRow(initial);
    int code = dlg.exec();
    if (code != 4)
        view->selectFaces(prior);
    if (code == 1) {
        regionDraft(surface);
        return;
    }
    if (!list->currentItem())
        return;
    auto id = list->currentItem()->data(Qt::UserRole).toString();
    if (code == 2)
        regionDraft(surface, id);
    if (code == 3) {
        if (!refs(id).empty()) {
            appendLog(tr("不能删除，仍被引用 · ") + refs(id).join(", "));
            return;
        }
        auto p = project_;
        p.study.regions.removeIf([&](auto &r) { return r.id == id; });
        commitEdit(p, tr("删除区域"));
    }
}
