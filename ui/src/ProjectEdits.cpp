#include "MainWindow.h"
#include "PartModule.h"
#include <QComboBox>
#include <QJsonArray>
namespace {
// The edit stack carries definitions only. Geometry is owned by the interleaved part commands.
QJsonObject physics(const NativeProject &p) {
    auto json = p.json();
    QJsonObject result;
    for (QString k : {"E", "nu", "material", "solidSection", "assigned", "identityInstance", "staticStep", "backend"})
        result[k] = json[k];
    QJsonObject inputs;
    for (auto v : json["conditions"].toArray()) {
        auto c = v.toObject();
        c.remove("name");
        auto &r = *p.study.find(c["region"].toString());
        auto roles = r.roles;
        roles.sort();
        c["members"] = QJsonArray::fromStringList(roles);
        c["bound"] = p.study.bound(r);
        inputs[c["id"].toString()] = c;
    }
    result["conditions"] = inputs;
    return result;
}
}  // namespace
QJsonObject MainWindow::modelState() const {
    auto p = project_;
    if (parts_->parameters()) {
        p.name = parts_->partName();
        p.part = *parts_->parameters();
    } else
        p.name.clear();
    p.meshed = native_.has_value();
    p.lastReport.clear();
    return p.json();
}
void MainWindow::refreshDirty() { projectDirty_ = resultDirty_ || savedModel_.isEmpty() || savedModel_ != modelState(); }
bool MainWindow::commitEdit(NativeProject draft, QString operation) {
    if (solving_ || pick_)
        return false;
    try {
        draft.study.validate();
    } catch (const std::exception &e) {
        appendLog(QString::fromUtf8(e.what()));
        return false;
    }
    if (project_.json() == draft.json())
        return false;
    const bool mesh = draft.study.seed != project_.study.seed || draft.study.chord != project_.study.chord;
    const bool invalidate = mesh || physics(draft) != physics(project_);
    parts_->pushEdit(operation, [this, before = project_, after = std::move(draft), mesh, invalidate, operation](bool forward) {
        auto next = forward ? after : before;
        next.lastReport = project_.lastReport;
        next.name = project_.name;
        next.part = project_.part;
        next.meshed = project_.meshed;
        project_ = std::move(next);
        if (invalidate)
            invalidateNative(mesh);
        if (native_) {
            modelStepCombo_->setItemText(0, project_.step ? project_.stepName : "Initial");
            if (!currentModel_.steps.empty())
                currentModel_.steps[0].name = project_.stepName.toStdString();
            if (!resultSteps_.empty())
                resultSteps_[0].name = project_.stepName.toStdString();
            rebuildInputTree();
        }
        refreshDirty();
        refreshProject();
        syncWorkbench();
        appendLog((forward ? tr("应用 ") : tr("撤销 ")) + operation);
    });
    return true;
}
