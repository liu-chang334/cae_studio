#include "SolveSettingsDialog.h"
#include "SectionDialog.h"
#include "StepManagerDialog.h"

#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSlider>
#include <QTableWidget>
#include <QTabWidget>
#include <QTemporaryDir>

#include <iostream>
#include <stdexcept>

namespace {
void expect(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

void capture(QWidget &dialog, const QString &page) {
    const QString folder = qEnvironmentVariable("CAE_STEP_PREVIEW");
    if (!folder.isEmpty()) {
        QApplication::processEvents();
        expect(dialog.grab().save(folder + "/" + page + ".png"), "Unable to capture preview");
    }
}

void checkSectionControls() {
    MeshData mesh;
    mesh.nodes = {{1, {-2, -3, 1}}, {2, {4, 3, 5}}};
    SectionDialog dialog(mesh);
    dialog.setAttribute(Qt::WA_DontShowOnScreen);
    dialog.show();
    auto *position = dialog.findChild<QDoubleSpinBox *>("sectionPosition");
    auto *slider = dialog.findChild<QSlider *>();
    const auto press = [&](const QString &name) {
        for (auto *button : dialog.findChildren<QPushButton *>())
            if (button->text() == name) {
                button->click();
                return;
            }
        throw std::runtime_error("Missing section control");
    };
    expect(position->value() == 3 && dialog.plane().normal[2] == -1, "Section is not centered on XY");
    capture(dialog, "section-controls");
    slider->setValue(250);
    expect(position->value() == 2 && dialog.plane().origin[2] == 2, "Slider did not move plane");
    press("反向保留");
    expect(dialog.plane().normal[2] == 1 && dialog.plane().origin[2] == 2, "Reversal moved the section");
    press("YZ");
    expect(dialog.plane().normal[0] == 1 && position->value() == 1, "YZ plane has wrong normal");
    position->setValue(4);
    expect(slider->value() == 1000, "Section coordinate did not move slider");
    press("XZ");
    expect(dialog.plane().normal[1] == 1 && position->value() == 0, "XZ plane has wrong normal");
    press("自定义");
    capture(dialog, "section-oblique");
    const auto plane = dialog.plane();
    expect(plane.normal[0] == plane.normal[2] && plane.normal[0] > 0.7, "Custom normal not applied");
    auto lastValid = plane;
    for (auto *box : dialog.findChildren<QDoubleSpinBox *>()) {
        if (box != position && box->value() != 0) {
            lastValid = dialog.plane();
            box->setValue(0);
        }
    }
    expect(!slider->isEnabled() && dialog.plane().normal == lastValid.normal && dialog.plane().origin == lastValid.origin,
           "Invalid normal replaced last section");
    press("恢复完整");
    expect(!dialog.isVisible(), "Restore did not close section controls");
}

void checkBeam(const std::filesystem::path &root) {
    auto read = AbaqusInpReader{}.read(root / "beam/beam.inp");
    expect(read.success() && read.stepInfo.size() == 6, "Missing beam input steps");
    StepManagerDialog dialog(read.model, read.stepInfo, 1);
    dialog.setAttribute(Qt::WA_DontShowOnScreen);
    auto *details = dialog.findChild<QDialog *>("stepDetails");
    details->setAttribute(Qt::WA_DontShowOnScreen);
    auto *list = dialog.findChild<QTableWidget *>("stepList");
    auto *tabs = dialog.findChild<QTabWidget *>();
    auto *loads = dialog.findChild<QTableView *>("loadTable")->model();

    int selected = -1;
    QObject::connect(&dialog, &StepManagerDialog::stepSelected, [&](int index) { selected = index; });
    dialog.show();
    expect(list->currentRow() == 1 && list->rowCount() == 6 && list->item(1, 1)->text() == "LOAD_CENTER" &&
           list->selectionModel()->isRowSelected(1, {}),
           "Current step was not preserved");
    expect(read.stepInfo[1].replaceLoads && loads->rowCount() == read.model.steps[1].loads.size() &&
           loads->index(0, 3).data().toString() == "-1.9910349681", "CLOAD values or replacement information missing");
    expect(!details->isVisible() && !dialog.findChild<QPushButton *>() && !dialog.findChild<QComboBox *>(),
           "Step list must open without details or solver controls");
    capture(dialog, "steps");
    QApplication::processEvents();
    const QPoint pos = list->visualItemRect(list->item(1, 1)).center();
    for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent click(type, pos, list->viewport()->mapToGlobal(pos), Qt::LeftButton,
                          type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(list->viewport(), &click);
    }
    expect(details->isVisible() && details->windowTitle() == "LOAD_CENTER", "Single click did not open step details");
    capture(*details, "settings");
    tabs->setCurrentIndex(2);
    capture(*details, "loads");
    details->reject();
    list->setCurrentCell(0, 2);
    expect(selected == 0 && loads->rowCount() == 0 && list->item(0, 3)->text() == "5 阶" &&
           list->item(0, 6)->text() == "U" && tabs->currentIndex() == 2, "Modal selection retained stale loads or outputs");
    list->cellClicked(0, 2);
    expect(details->isVisible() && details->windowTitle() == "MODES", "Reopening step details failed");
    tabs->setCurrentIndex(1);
    capture(*details, "output");
    tabs->setCurrentIndex(3);
    capture(*details, "boundaries");
    details->reject();
    dialog.reject();

    SolveSettingsDialog settings(read.warnings);
    settings.setAttribute(Qt::WA_DontShowOnScreen);
    settings.addStaticOptions(false, false, false);
    settings.show();
    auto *submit = settings.findChild<QPushButton *>("submit");
    expect(!settings.findChild<QTableWidget *>() && !settings.usePenalty() &&
           settings.solverChoice() == SolveSettingsDialog::SolverChoice::EigenSparse, "Wrong default solver or mixed dialogs");
    capture(settings, "solver");
    for (auto *combo : settings.findChildren<QComboBox *>())
        combo->setCurrentIndex(combo->count() - 1);
    expect(settings.usePenalty() && settings.solverChoice() == SolveSettingsDialog::SolverChoice::Dense,
           "Static solver selections were lost");
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(&settings, &enter);
    expect(settings.isVisible() && !submit->autoDefault(), "Enter submitted the job");
    submit->click();
    expect(settings.result() == QDialog::Accepted, "Submit did not confirm the job");
}

void checkPropagation() {
    QTemporaryDir dir;
    QFile file(dir.filePath("propagation.inp"));
    expect(file.open(QIODevice::WriteOnly), "Could not create input");
    file.write(R"(*Node
1,0,0,0
2,1,0,0
3,0,1,0
4,0,0,1
*Element,type=C3D4,elset=BODY
1,1,2,3,4
*Solid Section,elset=BODY,material=M
*Material,name=M
*Elastic
1200,0
*Boundary
1,1,3
*Step,name=First
*Static
*Cload
2,1,100
*Output,field
*Node Output
RF
*End Step
*Step,name=Second
*Static
*Cload
3,2,-2
*End Step
*Step,name=Probe-A,perturbation
*Static
*Output,field
*Node Output
U
*End Step
*Step,name=Probe-B,perturbation
*Static
*End Step
*Step,name=Hold
*Static
*End Step
*Step,name=Third,nlgeom=YES
*Static
*Cload,op=NEW
*Boundary,op=NEW
*Output,field,frequency=0
*Node Output
U
*Output,history
*End Step
)");
    file.close();
    auto read = AbaqusInpReader{}.read(file.filesystemFileName());
    expect(read.success() && read.stepInfo.size() == 6, "Missing propagation data");
    StepManagerDialog dialog(read.model, read.stepInfo, 1);
    dialog.setAttribute(Qt::WA_DontShowOnScreen);
    dialog.show();
    capture(dialog, "propagation");
    auto *loads = dialog.findChild<QTableView *>("loadTable")->model();
    auto *boundaries = dialog.findChild<QTableView *>("boundaryTable")->model();
    auto *list = dialog.findChild<QTableWidget *>("stepList");
    expect(loads->rowCount() == 2 && loads->index(1, 5).data().toString().isEmpty() &&
           loads->index(1, 5).data(Qt::ToolTipRole).toString() == "First" &&
           read.stepInfo[1].inheritedOutputFrom == "First" && list->item(1, 6)->text() == "RF" &&
           boundaries->rowCount() == 3, "Inherited conditions or fields were lost");
    const auto source = [list](int row, int column) {
        const auto value = list->item(row, column)->data(StepManagerDialog::SourceRowRole);
        return value.isValid() ? value.toInt() : -1;
    };
    expect(source(0, 5) == -1 && source(1, 4) == 0 && source(1, 5) == 0 && source(1, 6) == 0,
           "Initial conditions or mixed load propagation shown incorrectly");
    expect(source(2, 4) == -1 && source(2, 5) == 1 && source(3, 5) == 1 && source(3, 6) == 2,
           "Perturbation steps must use the general base and a separate output chain");
    for (int column : {4, 5, 6})
        expect(source(4, column) == 1 && source(5, column) == -1, "Skipped steps or OP=NEW displayed incorrectly");
    list->setCurrentCell(5, 0);
    SolveSettingsDialog settings(read.warnings);
    expect(!loads->rowCount() && !boundaries->rowCount() && read.stepInfo.back().historyRequested &&
           list->item(5, 6)->text() == "关闭" && settings.findChild<QPlainTextEdit *>() != nullptr,
           "OP=NEW, suppressed output or warnings not displayed");
    dialog.reject();
    expect(dialog.result() == QDialog::Rejected, "Closing the dialog confirmed the job");
}
}  // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    if (argc != 2)
        return 2;
    app.setFont(QFont("Microsoft YaHei UI", 9));
    try {
        const auto root = std::filesystem::path(argv[1]);
        checkSectionControls();
        checkBeam(root);
        checkPropagation();
        for (const auto *path : {"job1-explicit/job1.inp", "plastic-cube/cube.inp"}) {
            const auto read = AbaqusInpReader{}.read(root / path);
            expect(read.success() && read.stepInfo.size() == 1, "Missing single step");
            StepManagerDialog dialog(read.model, read.stepInfo, 0);
            dialog.setAttribute(Qt::WA_DontShowOnScreen);
            dialog.show();
            if (read.model.steps.front().type() == AnalysisType::ExplicitDynamics) {
                capture(dialog, "single");
                auto *details = dialog.findChild<QDialog *>("stepDetails");
                details->setAttribute(Qt::WA_DontShowOnScreen);
                dialog.findChild<QTableWidget *>("stepList")->cellClicked(0, 1);
                auto *loads = dialog.findChild<QTableView *>("loadTable")->model();
                expect(loads->index(0, 3).data().toString() == "-500" &&
                       loads->index(0, 4).data(Qt::ToolTipRole).toString().contains("2 / 1"), "Missing amplitude");
                capture(*details, "explicit");
            } else {
                SolveSettingsDialog settings(read.warnings);
                settings.addStaticOptions(true, true, true);
                expect(!settings.usePenalty() && settings.solverChoice() == SolveSettingsDialog::SolverChoice::EigenSparse,
                       "Plasticity exposed incompatible solver choices");
                expect(dialog.findChild<QTableWidget *>("stepList")->item(0, 2)->text().contains("非线性"),
                       "Plasticity was not identified");
            }
        }
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
