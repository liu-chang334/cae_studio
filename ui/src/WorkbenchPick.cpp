#include "MainWindow.h"
#include "PartModule.h"
#include "PartViewport.h"
#include <QBoxLayout>
#include <QComboBox>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QShortcut>
#include <QStackedWidget>
#include <QTreeWidget>

void MainWindow::setupPick(QBoxLayout *row) {
    pickButtons_ = new QWidget;
    auto *layout = new QHBoxLayout(pickButtons_);
    layout->setContentsMargins(0, 2, 6, 2);
    roles_ = new QComboBox;
    roles_->setObjectName("PickRoles");
    layout->addWidget(roles_);
    auto button = [&](QString key, QString text) {
        auto *b = new QPushButton(text);
        b->setObjectName("pick." + key);
        layout->addWidget(b);
        return b;
    };
    back_ = button("back", tr("上一步"));
    done_ = button("done", tr("完成"));
    done_->setStyleSheet("QPushButton:enabled{background:#18629e;color:white;padding:5px 12px}");
    auto *cancel = button("cancel", tr("取消"));
    row->addWidget(pickButtons_);
    pickButtons_->hide();
    auto *view = parts_->findChild<PartViewport *>();
    auto finish = [this] {
        if (pick_ && done_->isEnabled())
            finishPick(true);
    };
    connect(done_, &QPushButton::clicked, this, finish);
    connect(back_, &QPushButton::clicked, this, [this] { finishPick(false, true); });
    connect(cancel, &QPushButton::clicked, this, [this] { finishPick(false); });
    connect(view, &PartViewport::cancelPick, this, [this] { finishPick(false); });
    connect(view, &PartViewport::confirmPick, this, finish);
    connect(view, &PartViewport::contextPick, this, [this](QPoint pt) {
        QMenu menu(this);
        menu.setObjectName("PickMenu");
        for (auto *b : {done_, back_, pickButtons_->findChild<QPushButton *>("pick.cancel")}) {
            auto *a = menu.addAction(b->text(), b, &QPushButton::click);
            a->setObjectName(b->objectName());
            a->setEnabled(b->isEnabled());
        }
        menu.exec(pt);
    });
    connect(roles_, &QComboBox::activated, view, [this, view](int i) {
        int index = roles_->itemData(i).toInt();
        if (index < 0)
            view->selectFace(-1);
        else {
            auto set = view->selectedFaces();
            set.insert(index);
            view->selectFaces(set);
        }
    });
    connect(view, &PartViewport::faceSelected, this, [this] {
        if (pick_)
            updatePick();
    });
    for (auto key : {Qt::Key_Escape, Qt::Key_Return, Qt::Key_Enter}) {
        auto *shortcut = new QShortcut(QKeySequence(key), this);
        shortcut->setEnabled(false);
        shortcut->setObjectName("pick.shortcut");
        connect(shortcut, &QShortcut::activated, this, [this, key, finish] {
            if (key == Qt::Key_Escape)
                finishPick(false);
            else
                finish();
        });
    }
}
void MainWindow::startPick(QString command, QString name, bool editing, QString role, QString object, QString region, bool initial) {
    if (pick_ || !parts_->solid())
        return;
    auto *view = parts_->findChild<PartViewport *>();
    pick_ = PickDraft{command, name, view->selectedFace(), role, editing};
    pick_->objectId = object;
    pick_->regionId = region;
    pick_->prior = view->selectedFaces();
    pick_->initial = initial;
    const bool body = command == "assign";
    roles_->clear();
    roles_->addItem(tr("请选择"), -1);
    int i = 0;
    for (auto &face : parts_->solid()->faces) {
        const auto region = face.region;
        if (region >= 0 && region <= 6 && (region != 6 || parts_->parameters()->holes.size() == 1))
            roles_->addItem(region == 6 ? "Hole" : cae::sides[region], i);
        ++i;
    }
    if (body)
        roles_->addItem(parts_->partName(), 0);
    view->setSelecting(true, body);
    QSet<int> selection;
    for (auto k : role.split(", ", Qt::SkipEmptyParts)) {
        int j = roles_->findText(k);
        if (j > 0)
            selection.insert(roles_->itemData(j).toInt());
    }
    if (!role.isEmpty() || command == "set" || command == "surface")
        view->selectFaces(selection);
    roles_->setVisible(!body);
    for (auto *s : findChildren<QShortcut *>("pick.shortcut"))
        s->setEnabled(true);
    pickButtons_->show();
    back_->setEnabled(!body);
    filter_->setCurrentIndex(filter_->findData(body ? "body" : "face"));
    filter_->setEnabled(false);
    modelTree_->setEnabled(false);
    tools_->setEnabled(false);
    syncWorkbench();
    view->setFocus();
    updatePick();
}
void MainWindow::updatePick() {
    int face = parts_->findChild<PartViewport *>()->selectedFace();
    int index = roles_->findData(face);
    roles_->setCurrentIndex(qMax(index, 0));
    bool body = pick_->command == "assign";
    auto faces = parts_->findChild<PartViewport *>()->selectedFaces();
    pick_->roles.clear();
    for (int j = 1; j < roles_->count(); ++j)
        if (faces.contains(roles_->itemData(j).toInt()))
            pick_->roles << roles_->itemText(j);
    pick_->roles.removeDuplicates();
    pick_->role = body && face >= 0 ? parts_->partName() : pick_->roles.join(", ");
    done_->setEnabled(!pick_->role.isEmpty());
    prompt_->setText(body ? tr("请选择整个实体")
                          : tr("已选 %1 面 · %2   Shift 追加 / Ctrl 移除").arg(pick_->roles.size()).arg(pick_->role));
    prompt_->setToolTip(pick_->name + " · " + pick_->role);
}
void MainWindow::finishPick(bool accepted, bool back) {
    if (!pick_)
        return;
    const auto draft = *pick_;
    pick_.reset();
    auto *view = parts_->findChild<PartViewport *>();
    view->setSelecting(false);
    view->selectFaces(draft.prior);
    for (auto *s : findChildren<QShortcut *>("pick.shortcut"))
        s->setEnabled(false);
    pickButtons_->hide();
    filter_->setEnabled(true);
    modelTree_->setEnabled(true);
    syncWorkbench();
    if (draft.command == "set" || draft.command == "surface") {
        if (accepted)
            finishRegion(draft);
        else if (back)
            regionDraft(draft.command == "surface", draft.objectId, draft.name, draft.roles);
        return;
    }
    if (accepted)
        editPicked(draft);
    else if (back)
        conditionDraft(draft.command, draft.name, draft.role,draft.objectId);
}
