#include "MainWindow.h"
#include "MeshViewport.h"
#include "PartModule.h"
#include "PartViewport.h"
#include "SectionDialog.h"
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardItemModel>
#include <QTreeWidget>
#include <QtConcurrent>
#include <vtkCamera.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>

#include "StudyEditor.h"
namespace {
using Editor = cae::ui::StudyEditor;
struct Outcome {
    std::vector<StepResult> results;
    QString message;
};
}  // namespace

bool MainWindow::hasResults() const {
    return native_ ? submittedRevision_ == revision_ && !resultSteps_.empty()
                   : QFileInfo(resultFilePath_).isFile() || QFileInfo(legacyResultPath_).isFile();
}

void MainWindow::invalidateNative(bool geometry) {
    ++revision_;
    resultDirty_ = false;
    successful_ = {};
    restoredResult_ = false;
    projectDirty_ = true;
    jobStatus_ = project_.lastReport.isEmpty() ? tr("未提交") : tr("已过期");
    if (!native_)
        return;
    if (workspace_ == Workspace::Postprocess)
        switchWorkspace(Workspace::Preprocess);
    resultSteps_.clear();
    if (geometry) {
        switchWorkspace(Workspace::Part);
        native_.reset();
        meshedSolid_.reset();
        modelGrid_ = nullptr;
        currentModel_ = {};
        appendLog(tr("几何或种子已修改，网格和结果已失效。"));
    } else {
        currentModel_.steps.clear();
        currentModel_.surfaces.clear();
        currentModel_.matDatabase = {};
        stepInfo_.clear();
        appendLog(tr("分析设置已修改，请重新提交作业。"));
    }
    refreshConditionSymbols();
    rebuildInputTree();
    updateActionStates();
}

void MainWindow::editStudy(const QString &command) {
    if (solving_)
        return;
    if (!parts_->parameters() || parts_->parameters()->base != cad::Base::Block || parts_->parameters()->holes.size() > 1) {
        appendLog(tr("原生分析需要单个长方体或单孔板。"));
        return;
    }
    if (command == "fixed" || command == "pressure" || command == "displacement") {
        conditionDraft(command);
        return;
    }
    if (module_ == Mesh) {
        const auto &part = *parts_->parameters();
        const bool plate = !part.holes.empty();
        if (part.base != cad::Base::Block || part.holes.size() > 1) {
            appendLog(tr("仅支持长方体或单个 Z 向通孔板。"));
            return;
        }
        const auto method = plate ? tr("约束三角剖分 → 沿厚度挤出 → C3D4 拆分") : tr("结构化六面体 · C3D8");
        if (command == "controls" || command == "element") {
            QMessageBox::information(this, commands_[command]->text(),
                                     parts_->partName() + " · " + method + tr("\n当前部件仅支持此方案，参数锁定。"));
        } else if (command == "mesh") {
            Editor dlg(this, tr("全局种子 · ") + parts_->partName());
            auto *seed = dlg.number(tr("尺寸 (mm)"), project_.study.seed, .000001);
            auto *chord = dlg.number(tr("孔轮廓弦高上限 (mm)"), project_.study.chord, .000001);
            seed->setObjectName("SeedSize");
            chord->setObjectName("SeedChord");
            chord->setEnabled(plate);
            auto *preview = new QLabel;
            dlg.form->addRow(preview);
            bool valid = false;
            auto update = [&] {
                try {
                    auto plan =
                        plate ? cae::previewPlate(part, seed->value(), chord->value()) : cae::previewBlock(part, seed->value());
                    preview->setText(tr("离散预览  X %1 × Y %2 × Z %3  ·  孔边 %4\n预计 %5 单元")
                                         .arg(plan.nx)
                                         .arg(plan.ny)
                                         .arg(plan.nz)
                                         .arg(plan.holeEdges)
                                         .arg(plan.elements));
                    valid = true;
                } catch (const std::exception &e) {
                    valid = false;
                    preview->setText(QString::fromUtf8(e.what()));
                }
            };
            for (auto *box : {seed, chord})
                connect(box, &QDoubleSpinBox::valueChanged, &dlg, update);
            update();
            if (native_)
                dlg.form->addRow(new QLabel(tr("更改种子将使当前网格和结果失效。")));
            if (!dlg.apply())
                return;
            if (!valid) {
                appendLog(tr("种子无效 · ") + preview->text());
                return;
            }
            if (project_.study.seed != seed->value() || project_.study.chord != chord->value()) {
                auto draft = project_;
                draft.study.seed = seed->value();
                draft.study.chord = chord->value();
                commitEdit(draft, tr("全局种子"));
                selectModule(Mesh);
            }
            appendLog(preview->text() + tr(" · 请选择生成网格。"));
        } else if (command == "generate") {
            if (native_ && QMessageBox::question(this, tr("重新划分"), tr("替换当前网格并清除结果？")) != QMessageBox::Yes)
                return;
            try {
                meshPart();
            } catch (const std::exception &e) {
                appendLog(tr("生成失败 · ") + QString::fromUtf8(e.what()));
            }
        } else if (!native_)
            appendLog(tr("请先生成网格。"));
        else if (command == "verify") {
            const auto &g = *native_;
            auto text = method + tr("\n%1 节点 · %2 单元 · 总体积 %3 mm³ · 最小体积 %4 mm³ · 最大边长比 %5")
                                     .arg(g.mesh.nodes.size())
                                     .arg(g.mesh.elements.size())
                                     .arg(g.volume, 0, 'f', 6)
                                     .arg(g.minVolume)
                                     .arg(g.maxAspect);
            for (auto &[key, surface] : g.surfaces)
                text += "  " + QString::fromStdString(key) + " " + QString::number(surface.size());
            appendLog(text);
        } else if (command == "deleteMesh" &&
                   QMessageBox::question(this, tr("删除网格"), tr("删除网格及其结果，保留几何区域和种子？")) == QMessageBox::Yes) {
            invalidateNative(true);
            selectModule(Mesh);
        }
        return;
    }
    if (command == "assign") {
        if (!project_.section)
            appendLog(tr("请先创建均质实体截面。"));
        else
            startPick(command);
        return;
    }
    if (command == "assembly" || command == "step" || command == "section" || command == "property") {
        auto pr = project_;
        bool material = command == "property", section = command == "section", instance = command == "assembly";
        if (section && !pr.material) {
            appendLog(tr("请先创建材料。"));
            return;
        }
        auto &label = material ? pr.materialName : section ? pr.sectionName : instance ? pr.instanceName : pr.stepName;
        auto &exists = material ? pr.material : section ? pr.section : instance ? pr.instance : pr.step;
        auto kind = material ? tr("材料") : section ? tr("均质实体截面") : instance ? tr("实例") : tr("静力步");
        Editor dlg(this, (exists ? tr("编辑") : tr("创建")) + kind);
        auto *name = new QLineEdit(label);
        name->setObjectName("ObjectName");
        name->setMaxLength(64);
        dlg.form->addRow(tr("名称"), name);
        QDoubleSpinBox *e = nullptr, *nu = nullptr;
        if (material) {
            dlg.form->addRow(new QLabel(tr("力学 · 弹性 · 各向同性")));
            e = dlg.number(tr("杨氏模量 (MPa)"), pr.study.elastic.youngModulus, .000001);
            nu = dlg.number(tr("泊松比"), pr.study.elastic.poissonRatio, -.999999, .499999);
            nu->setObjectName("PoissonRatio");
        } else if (section) {
            auto *choices = new QComboBox;
            choices->addItem(pr.materialName, "materials.1");
            dlg.form->addRow(tr("引用材料"), choices);
        } else if (instance)
            dlg.form->addRow(tr("源部件"), new QLabel(parts_->partName() + tr(" · 恒等变换")));
        else
            dlg.form->addRow(new QLabel(tr("Initial 之后 · Static, General · 小变形\n时间 1 · 末帧输出 U、RF、E、S")));
        if (!dlg.apply())
            return;
        auto value = name->text().trimmed();
        if (value.isEmpty() || (command == "step" && value.compare("Initial", Qt::CaseInsensitive) == 0)) {
            appendLog(tr("名称无效，已放弃修改。"));
            return;
        }
        if (material)
            pr.study.elastic = {e->value(), nu->value()};
        exists = true;
        label = value;
        commitEdit(pr, kind);
        if (command == "step" && native_) {
            modelStepCombo_->setItemText(0, pr.stepName);
            rebuildInputTree();
        }
        appendLog(kind + " · " + label);
        return;
    }
    if (command == "backend" || command == "createJob") {
        Editor dlg(this, tr("作业 · Model-1 · 约化法"));
        auto *name = new QLineEdit(project_.jobName.isEmpty() ? "Job-1" : project_.jobName);
        name->setMaxLength(64);
        name->setObjectName("JobName");
        dlg.form->addRow(tr("名称"), name);
        auto *solver = new QComboBox;
        solver->addItems({"Native CSR PCG", "Eigen Cholesky", "PARDISO"});
        solver->setCurrentText(project_.backend);
        dlg.form->addRow(tr("求解器"), solver);
        if (!dlg.apply())
            return;
        if (name->text().trimmed().isEmpty()) {
            appendLog(tr("请输入作业名称。"));
            return;
        }
        auto draft = project_;
        draft.jobName = name->text().trimmed();
        draft.backend = solver->currentText();
        commitEdit(draft, tr("作业配置"));
    }
}

void MainWindow::meshPart() {
    auto &s = project_.study;
    auto grid = parts_->parameters()->holes.empty() ? cae::blockMesh(*parts_->parameters(), s.seed)
                                                    : cae::plateMesh(*parts_->solid(), s.seed, s.chord);
    displayMesh(std::move(grid));
    projectDirty_ = true;
}

void MainWindow::displayMesh(cae::PartMesh grid) {
    jobStatus_ = project_.lastReport.isEmpty() ? tr("未提交") : tr("已过期");
    const auto built = vtkBuilder{}.build(grid.mesh, {});
    if (!built.success())
        throw std::runtime_error(built.error.toStdString());
    sectionAction_->setChecked(false);
    delete sectionDialog_;
    sectionDialog_ = nullptr;
    switchWorkspace(Workspace::Part);
    ++revision_;
    resultDirty_ = false;
    successful_ = {};
    restoredResult_ = false;
    resultSteps_.clear();
    native_ = std::move(grid);
    meshedSolid_ = parts_->solid();
    inputFilePath_.clear();
    resultFilePath_.clear();
    legacyResultPath_.clear();
    workingDirectory_ = tr("原生静力分析");
    meshOnlyPreview_ = false;
    importWarnings_.clear();
    stepInfo_.clear();
    currentModel_ = {};
    currentModel_.mesh = native_->mesh;
    modelGrid_ = built.grid;
    modelStepCombo_->clear();
    modelStepCombo_->addItem(project_.step ? project_.stepName : "Initial");
    contourCheck_->setChecked(true);
    deformationCheck_->setChecked(false);
    rebuildInputTree();
    switchWorkspace(Workspace::Preprocess);
    for (auto &v : views_) {
        v.contour = {};
        v.mesh->setMesh(modelGrid_, false, true);
        auto *source = parts_->findChild<PartViewport *>()->renderWindow()->GetRenderers()->GetFirstRenderer();
        auto *target = v.mesh->renderWindow()->GetRenderers()->GetFirstRenderer();
        auto *camera = target->GetActiveCamera();
        camera->DeepCopy(source->GetActiveCamera());
        target->ResetCamera();
        target->ResetCameraClippingRange();
        v.mesh->renderWindow()->Render();
    }
    drawConditions(project_.study);
    appendLog(tr("网格 · %1 节点，%2 单元，最小体积 %3 mm³，最大边长比 %4")
                  .arg(currentModel_.mesh.nodes.size())
                  .arg(currentModel_.mesh.elements.size())
                  .arg(native_->minVolume)
                  .arg(native_->maxAspect));
}

void MainWindow::submitNative() {
    if (solving_)
        return;
    auto input = nativeInput();
    const auto &missing = input.issues;
    if (!missing.empty()) {
        QStringList reasons;
        for (auto &pair : missing)
            reasons << pair.second;
        runLog_ = tr("无法提交 · ") + reasons.join(" / ");
        appendLog(runLog_);
        showJobs(false);
        return;
    }
    currentModel_ = std::move(input.model.value());
    stepInfo_.assign(1, {});
    stepInfo_[0].localLoads = currentModel_.steps.front().pressures.size();
    stepInfo_[0].localBoundaries = currentModel_.steps.front().boundaries.size();
    const cae::NativeRun run{cae::newId(), cae::inputIdentity(currentModel_, project_.backend), revision_};
    activeRun_ = run.id;
    ++solveStarts_;
    runLog_ = tr("%1 · Model-1 · 版本 %2 · %3\n%4 节点 · %5 单元 · 求解中")
                  .arg(project_.jobName)
                  .arg(revision_)
                  .arg(project_.backend)
                  .arg(currentModel_.mesh.nodes.size())
                  .arg(currentModel_.mesh.elements.size());
    rebuildInputTree();
    solving_ = true;
    switchWorkspace(Workspace::Solve);
    refreshConditionSymbols();
    const auto backend = project_.backend == "Native CSR PCG" ? linalg::SparseSolverMethod::NativePcg
                         : project_.backend == "PARDISO"      ? linalg::SparseSolverMethod::Pardiso
                                                              : linalg::SparseSolverMethod::EigenCholesky;
    appendLog(tr("开始静力求解 · ") + project_.backend);
    auto *watcher = new QFutureWatcher<Outcome>(this);
    connect(watcher, &QFutureWatcher<Outcome>::finished, this, [this, watcher, run, document = documentId_] {
        watcher->deleteLater();
        if (activeRun_ != run.id || document != documentId_)
            return;
        activeRun_.clear();
        solving_ = false;
        auto now = nativeInput();
        if (run.revision != revision_ || !now.model || cae::inputIdentity(*now.model, project_.backend) != run.input) {
            jobStatus_ = tr("已过期");
            runLog_ += tr("\n已丢弃过期作业");
            appendLog(runLog_);
            if (native_)
                switchWorkspace(Workspace::Preprocess);
            updateActionStates();
            return;
        }
        auto outcome = watcher->future().takeResult();
        finishNative(run, std::move(outcome.results), outcome.message);
    });
    watcher->setFuture(QtConcurrent::run([model = currentModel_, backend, modelBackend = project_.backend.toStdString()]() -> Outcome {
        try {
            auto steps = solveSteps(model, LinearStaticConstraintMethod::Reduction, linalg::MatrixStorage::Sparse, backend);
            cae::validateNativeFields(steps, model);
            const auto &r = steps.at(0).report;
            if (r.backend != modelBackend || !std::isfinite(r.freeNorm) || !(r.relative >= 0 && r.relative < 1e-9))
                throw std::runtime_error("作业场量或原系统残差未通过验收");
            auto info = QString::fromStdString(r.summary());
            return {std::move(steps), tr("原生静力作业完成 · U / RF / E / S · ") + info};
        } catch (const std::exception &e) {
            return {{}, tr("作业失败 · ") + QString::fromUtf8(e.what())};
        }
    }));
}

void MainWindow::editPicked(PickDraft draft) {
    if (draft.command == "assign") {
        Editor dialog(this, tr("赋予截面"));
        auto *choices = new QComboBox;
        choices->addItem(project_.sectionName, "sections.1");
        dialog.form->addRow(tr("截面"), choices);
        dialog.form->addRow(tr("范围"), new QLabel(tr("整个实体 · ") + parts_->partName()));
        if (dialog.apply() && !project_.assigned) {
            auto next = project_;
            next.assigned = true;
            commitEdit(next, tr("赋予截面"));
        }
        refreshProject();
        return;
    }
    editCondition(draft);
}

void MainWindow::manageObject(QString key) {
    auto pr = project_;
    bool mat = key == "property", sec = key == "section", ins = key == "assembly";
    auto &exists = mat ? pr.material : sec ? pr.section : ins ? pr.instance : pr.step;
    auto id = mat ? "materials" : sec ? "sections" : ins ? "instances" : "steps";
    QString name = mat ? pr.materialName : sec ? pr.sectionName : ins ? pr.instanceName : pr.stepName;
    QString reference =
        mat && pr.section                     ? pr.sectionName
        : sec && pr.assigned                  ? parts_->partName()
        : ins && !pr.study.conditions.empty() ? tr("边界条件或载荷")
        : key == "step" && std::any_of(pr.study.conditions.begin(), pr.study.conditions.end(), [](auto &c) { return !c.initial; })
            ? tr("位移或压力")
            : QString{};
    Editor dialog(this, commands_[key + ".manager"]->text());
    if (key == "step")
        dialog.form->addRow("0  Initial", new QLabel(tr("初始状态 · 只读")));
    if (exists) {
        dialog.form->addRow(
            name, new QLabel(mat   ? tr("E %1 MPa · ν %2").arg(pr.study.elastic.youngModulus).arg(pr.study.elastic.poissonRatio)
                             : sec ? tr("均质实体 · ") + pr.materialName
                             : ins ? parts_->partName() + tr(" · 恒等")
                                   : tr("1 · Static, General · U/RF/E/S")));
        dialog.form->addRow(tr("被引用于"), new QLabel(reference.isEmpty() ? tr("无") : reference));
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto add = [&](QString text, int code) {
        auto *b = buttons->addButton(text, QDialogButtonBox::ActionRole);
        connect(b, &QPushButton::clicked, &dialog, [&, code] { dialog.done(code); });
        return b;
    };
    add(exists ? tr("编辑 / 重命名") : tr("创建"), 1);
    add(tr("定位"), 2)->setEnabled(exists);
    add(tr("删除"), 3)->setEnabled(exists);
    if (sec && pr.assigned)
        add(tr("解除赋予"), 4);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.form->addRow(buttons);
    int code = dialog.exec();
    if (code == 1)
        editStudy(key);
    if (code == 2) {
        auto *item = nodes_[QString(id) + ".1"];
        modelTree_->setCurrentItem(item);
        modelTree_->scrollToItem(item);
    }
    if (code == 3 || code == 4) {
        if (code == 3 && !reference.isEmpty()) {
            appendLog(tr("不能删除 %1，仍被 %2 引用。").arg(name, reference));
            return;
        }
        if (QMessageBox::question(this, tr("确认修改"), tr("移除 %1 并使结果过期？").arg(code == 4 ? tr("截面赋予") : name)) ==
            QMessageBox::Yes) {
            (code == 4 ? pr.assigned : exists) = false;
            if (key == "step" && native_)
                modelStepCombo_->setItemText(0, "Initial");
            commitEdit(pr, tr("移除 ") + name);
        }
    }
}

void MainWindow::finishNative(cae::NativeRun run, std::vector<StepResult> results, QString message) {
    bool ok = !results.empty();
    if (ok) {
        successful_ = run;
        restoredResult_ = false;
        submittedRevision_ = run.revision;
        resultSteps_ = std::move(results);
        resultDirty_ = projectDirty_ = true;
        project_.lastReport = message;
        jobStatus_ = tr("完成 · 结果未保存");
    } else
        jobStatus_ = hasResults() ? tr("本次失败 · 可查看上次成功结果") : tr("失败");
    runLog_ += "\n" + message;
    appendLog(message);
    if (ok && project_.study.condition("pressure") && !resultSteps_[0].frames.empty()) {
        double rf = 0;
        auto &frame = resultSteps_[0].frames.back().nodal;
        for (size_t j = 0; j < currentModel_.mesh.nodes.size(); ++j)
            rf += frame.reactions.at(3 * j);
        appendLog(QString("RF1 = %1 N").arg(rf, 0, 'g', 10));
    }
    rebuildInputTree();
    switchWorkspace(Workspace::Preprocess);
    syncJobs();
}
