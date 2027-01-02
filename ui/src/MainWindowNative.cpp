#include "MainWindow.h"
#include "MeshViewport.h"
#include "PartModule.h"
#include "SectionDialog.h"
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QMenuBar>
#include <QtConcurrent>

namespace {
struct Editor : QDialog {
    QFormLayout *form = new QFormLayout(this);
    Editor(QWidget *parent, QString title) : QDialog(parent) {
        setWindowTitle(title);
        setMinimumWidth(340);
    }
    QDoubleSpinBox *number(QString label, double x, double low = -1e12, double high = 1e12) {
        auto *box = new QDoubleSpinBox;
        box->setDecimals(6);
        box->setRange(low, high);
        box->setValue(x);
        form->addRow(label, box);
        return box;
    }
    bool apply() {
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        return exec() == Accepted;
    }
};
struct Outcome {
    std::vector<StepResult> results;
    QString message;
};
}  // namespace

bool MainWindow::hasResults() const {
    return native_ ? !resultSteps_.empty() : QFileInfo(resultFilePath_).isFile() || QFileInfo(legacyResultPath_).isFile();
}

void MainWindow::invalidateNative(bool geometry) {
    ++revision_;
    projectDirty_ = true;
    jobStatus_ = tr("待复算");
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
    if (!parts_->parameters()) {
        appendLog(tr("请先创建单个长方体部件。"));
        return;
    }
    if (command == "mesh") {
        Editor dlg(this, tr("网格 · 全局种子"));
        auto *seed = dlg.number(tr("尺寸 (mm)"), project_.study.seed, .000001);
        auto *chord = dlg.number(tr("孔轮廓弦高上限 (mm)"), project_.study.chord, .000001);
        chord->setEnabled(!parts_->parameters()->holes.empty());
        if (!dlg.apply())
            return;
        if (project_.study.seed != seed->value() || project_.study.chord != chord->value())
            invalidateNative(true);
        project_.study.seed = seed->value();
        project_.study.chord = chord->value();
        try {
            meshPart();
        } catch (const std::exception &e) {
            appendLog(tr("网格失败 · ") + QString::fromUtf8(e.what()));
        }
        return;
    }
    if (command == "assembly" || command == "step") {
        bool assembly = command == "assembly";
        Editor dlg(this, assembly ? tr("装配 · 单一实例") : tr("分析步 · 静力"));
        auto *active = new QCheckBox(assembly ? tr("启用 Instance-1") : tr("启用 Static-1"));
        active->setChecked(true);
        dlg.form->addRow(active);
        dlg.form->addRow(new QLabel(assembly ? tr("部件 %1 · 无平移、无旋转").arg(parts_->partName())
                                             : tr("小变形 · 线弹性 · 步时间 1 · 输出 U、RF、E、S")));
        if (!dlg.apply())
            return;
        (assembly ? project_.instance : project_.step) = active->isChecked();
        appendLog(dlg.windowTitle() + (active->isChecked() ? tr(" · 已创建") : tr(" · 已停用")));
    } else if (command == "backend") {
        Editor dlg(this, tr("作业 · 约化法"));
        auto *solver = new QComboBox;
        solver->addItems({"Native CSR PCG", "Eigen Cholesky", "PARDISO"});
        solver->setCurrentText(project_.backend);
        dlg.form->addRow(tr("求解器"), solver);
        if (!dlg.apply() || project_.backend == solver->currentText())
            return;
        project_.backend = solver->currentText();
    } else if (command == "property") {
        Editor dlg(this, tr("属性 · 各向同性线弹性"));
        dlg.form->addRow(tr("实体截面"), new QLabel(tr("Section-1 · 整个部件")));
        auto *e = dlg.number(tr("杨氏模量 (MPa)"), project_.study.elastic.youngModulus, .000001);
        auto *nu = dlg.number(tr("泊松比"), project_.study.elastic.poissonRatio, -.999999, .499999);
        if (!dlg.apply())
            return;
        project_.section = true;
        project_.study.elastic = {e->value(), nu->value()};
        appendLog(tr("Material-1 · E = %1 MPa，ν = %2").arg(e->value()).arg(nu->value()));
    } else {
        bool fixed = command == "fixed";
        const bool pressure = command == "pressure";
        Editor dlg(this, pressure ? tr("均布面压力 · 正值向内") : fixed ? tr("固定 · U1 = U2 = U3 = 0") : tr("位移边界"));
        auto *region = new QComboBox;
        for (auto side : cae::sides)
            region->addItem(side);
        if (parts_->parameters()->holes.size() == 1)
            region->addItem("Hole");
        auto &target = fixed ? project_.study.fixed : project_.study.driven;
        const int picked = workspace_ == Workspace::Part ? parts_->selectedRegion() : -1;
        region->setCurrentIndex(picked >= 0 && picked < region->count() ? picked
                                : target.empty()                        ? int(!fixed)
                                                                        : region->findText(QString::fromStdString(target)));
        dlg.form->addRow(tr("几何面"), region);
        QComboBox *direction = nullptr;
        QDoubleSpinBox *value = nullptr;
        if (pressure) {
            value = dlg.number(tr("压力 (MPa)"), project_.study.magnitude);
        } else if (!fixed) {
            direction = new QComboBox;
            direction->addItems({"U1", "U2", "U3"});
            direction->setCurrentIndex(project_.study.direction - 1);
            dlg.form->addRow(tr("方向"), direction);
            value = dlg.number(tr("位移 (mm)"), project_.study.displacement);
        }
        if (!dlg.apply())
            return;
        target = region->currentText().toStdString();
        if (!fixed)
            project_.study.pressure = pressure;
        if (pressure) {
            project_.study.magnitude = value->value();
        } else if (!fixed) {
            project_.study.direction = direction->currentIndex() + 1;
            project_.study.displacement = value->value();
        }
        appendLog(dlg.windowTitle() + " · " + region->currentText());
    }
    invalidateNative(false);
}

void MainWindow::meshPart() {
    auto &s = project_.study;
    auto grid = parts_->parameters()->holes.empty() ? cae::blockMesh(*parts_->parameters(), s.seed)
                                                    : cae::plateMesh(*parts_->solid(), s.seed, s.chord);
    displayMesh(std::move(grid));
    projectDirty_ = true;
}

void MainWindow::displayMesh(cae::PartMesh grid) {
    jobStatus_ = tr("待提交");
    const auto built = vtkBuilder{}.build(grid.mesh, {});
    if (!built.success())
        throw std::runtime_error(built.error.toStdString());
    sectionAction_->setChecked(false);
    delete sectionDialog_;
    sectionDialog_ = nullptr;
    switchWorkspace(Workspace::Part);
    ++revision_;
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
    modelStepCombo_->addItem("Static-1");
    contourCheck_->setChecked(true);
    deformationCheck_->setChecked(false);
    rebuildInputTree();
    switchWorkspace(Workspace::Preprocess);
    for (auto &v : views_) {
        v.contour = {};
        v.mesh->setMesh(modelGrid_, true, true);
    }
    appendLog(tr("网格 · %1 节点，%2 单元，最小体积 %3 mm³，最大边长比 %4")
                  .arg(currentModel_.mesh.nodes.size())
                  .arg(currentModel_.mesh.elements.size())
                  .arg(native_->minVolume)
                  .arg(native_->maxAspect));
}

void MainWindow::submitNative() {
    if (solving_ || !native_)
        return;
    try {
        if (!project_.section)
            throw std::invalid_argument("请先定义材料和实体截面");
        if (!project_.instance)
            throw std::invalid_argument("请先创建恒等实例");
        if (!project_.step)
            throw std::invalid_argument("请先创建静力步");
        for (auto &name : {project_.study.fixed, project_.study.driven}) {
            int count = 0;
            for (auto &f : meshedSolid_->faces)
                if (f.region >= 0 && (f.region == 6 ? "Hole" : cae::sides[f.region]) == name)
                    ++count;
            if (count != 1)
                throw std::invalid_argument("缺少区域或几何面不唯一，请重新选择 " + name);
        }
        currentModel_ = cae::staticModel(*native_, project_.study);
        stepInfo_.assign(1, {});
        stepInfo_[0].localLoads = currentModel_.steps.front().pressures.size();
        stepInfo_[0].localBoundaries = currentModel_.steps.front().boundaries.size();
    } catch (const std::exception &e) {
        appendLog(tr("无法提交 · ") + QString::fromUtf8(e.what()));
        return;
    }
    solving_ = true;
    switchWorkspace(Workspace::Solve);
    resultSteps_.clear();
    refreshConditionSymbols();
    const auto backend = project_.backend == "Native CSR PCG" ? linalg::SparseSolverMethod::NativePcg
                         : project_.backend == "PARDISO"      ? linalg::SparseSolverMethod::Pardiso
                                                              : linalg::SparseSolverMethod::EigenCholesky;
    appendLog(tr("开始静力求解 · ") + project_.backend);
    auto *watcher = new QFutureWatcher<Outcome>(this);
    connect(watcher, &QFutureWatcher<Outcome>::finished, this, [this, watcher, revision = revision_] {
        watcher->deleteLater();
        solving_ = false;
        if (revision != revision_ || !native_) {
            appendLog(tr("已丢弃过期作业"));
            updateActionStates();
            return;
        }
        auto outcome = watcher->future().takeResult();
        resultSteps_ = std::move(outcome.results);
        jobStatus_ = resultSteps_.empty() ? tr("失败") : tr("完成");
        project_.lastReport = outcome.message;
        appendLog(outcome.message);
        rebuildInputTree();
        switchWorkspace(Workspace::Preprocess);
        if (!resultSteps_.empty())
            showResultOptions();
    });
    watcher->setFuture(QtConcurrent::run([model = currentModel_, backend]() -> Outcome {
        try {
            auto steps = solveSteps(model, LinearStaticConstraintMethod::Reduction, linalg::MatrixStorage::Sparse, backend);
            auto info = QString::fromStdString(steps.at(0).report.summary());
            return {std::move(steps), tr("原生静力作业完成 · U / RF / E / S · ") + info};
        } catch (const std::exception &e) {
            return {{}, tr("作业失败 · ") + QString::fromUtf8(e.what())};
        }
    }));
}
