#include "MainWindow.h"
#include "MeshViewport.h"
#include "PartModule.h"
#include "PartViewport.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QEventLoop>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <cstdlib>
#include <iostream>

namespace {
void check(bool condition, const char *message) {
    if (!condition) {
        std::cerr << message << std::endl;
        std::exit(1);
    }
}

template <typename T> T *find(QWidget &parent, const QString &name = {}) {
    auto *child = parent.findChild<T *>(name);
    check(child != nullptr, qPrintable("Missing widget " + name));
    return child;
}

void acceptDialog(const QString &file = {}) {
    QTimer::singleShot(80, [file] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        check(dialog && !qobject_cast<QMessageBox *>(dialog), "Unexpected dialog");
        if (!file.isEmpty()) {
            auto *chooser = qobject_cast<QFileDialog *>(dialog);
            check(chooser, "Missing file dialog");
            if (chooser->fileMode() == QFileDialog::Directory)
                chooser->setDirectory(file);
            else {
                chooser->setDirectory(QFileInfo(file).absolutePath());
                find<QLineEdit>(*chooser, "fileNameEdit")->setText(QFileInfo(file).fileName());
            }
            check(QFileInfo(chooser->selectedFiles().value(0)).absoluteFilePath() == QFileInfo(file).absoluteFilePath(),
                  "File selection mismatch");
        }
        dialog->accept();
    });
}

class HiddenDialogs : public QObject {
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (event->type() == QEvent::Polish && qobject_cast<QDialog *>(obj))
            static_cast<QDialog *>(obj)->setAttribute(Qt::WA_DontShowOnScreen);
        return false;
    }
};
}  // namespace

int main(int argc, char **argv) {
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    QTimer::singleShot(90000, [] { check(false, "Workbench smoke timeout"); });
    HiddenDialogs hidden;
    app.installEventFilter(&hidden);
    QTemporaryDir tmp;
    check(tmp.isValid(), "Missing temporary directory");
    const auto partFile = tmp.filePath("plate.cspart");
    MainWindow window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.showMaximized();
    app.processEvents();
    check(window.isMaximized(), "Expected maximized state");
    auto *viewport = find<PartViewport>(window);
    auto *model = find<QComboBox>(window, "ModelSelector");
    auto *selector = find<QComboBox>(window, "PartSelector");
    auto *tree = find<QTreeWidget>(window, "ModelTree");
    auto *log = find<QPlainTextEdit>(window);
    auto run = [&](const QString &name) {
        auto *a = find<QAction>(window, name);
        check(a->isEnabled(), qPrintable("Disabled " + name));
        std::cout << qPrintable(name) << std::endl;
        a->trigger();
        app.processEvents();
    };
    auto snapshot = [&](const QString &name) {
        app.processEvents();
        if (argc > 1) {
            const auto file = QDir(QString::fromLocal8Bit(argv[1])).filePath(name + ".png");
            check(window.grab().save(file), "Saving screenshot failed");
        }
    };
    window.showNormal();
    window.resize(1440, 900);
    snapshot("empty");
    acceptDialog();
    run("part.block");
    check(selector->currentText() == "Part-1", "Create part failed");
    acceptDialog();
    run("part.hole");
    check(tree->currentItem()->data(0, Qt::UserRole + 1).toInt() == 0, "Expected selected hole");
    snapshot("plate");
    run("part.undo");
    check(tree->currentItem()->childCount() == 1, "Undo failed");
    run("part.redo");
    QTimer::singleShot(20, [] {
        auto *dialog = QApplication::activeModalWidget();
        check(dialog, "Missing edit dialog");
        dialog->findChildren<QDoubleSpinBox *>().last()->setValue(7.5);
    });
    acceptDialog();
    run("part.edit");
    acceptDialog(partFile);
    run("part.save");
    check(QFileInfo::exists(partFile), "Saving part failed");
    run("part.model");
    check(selector->count() == 0, "New document failed");
    acceptDialog(partFile);
    run("part.folder");
    check(selector->count() == 1 && tree->currentItem()->childCount() == 2, "Reloading features failed");
    const QPointF hit(viewport->width() * 0.39, viewport->height() * 0.48);
    for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent mouse(type, hit, viewport->mapToGlobal(hit), Qt::LeftButton,
                          type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(viewport, &mouse);
    }
    check(log->toPlainText().contains(QStringLiteral("面积")), "Face properties missing");
    window.resize(920, 600);
    snapshot("compact");
    acceptDialog();
    run("part.cylinder");
    acceptDialog();
    run("part.sphere");
    check(selector->count() == 3, "Missing primitives");
    run("part.undo");
    run("part.undo");
    check(selector->count() == 1, "Part list after undo");
    if (argc > 2) {
        // 仅在临时目录求解，避免覆盖原有计算结果。
        const auto fixture = QDir(QString::fromLocal8Bit(argv[2])).filePath("job1.inp");
        check(QFile::copy(fixture, tmp.filePath("job1.inp")), "Missing static fixture");
        acceptDialog();
        QTimer::singleShot(120, [&] { acceptDialog(tmp.path()); });
        run("openInput");
        check(model->currentIndex() == 1 && !viewport->isVisible(), "INP import failed");
        window.resize(1280, 760);
        QEventLoop reveal;
        QTimer::singleShot(1950, &reveal, &QEventLoop::quit);
        reveal.exec();
        snapshot("mesh");
        acceptDialog();
        run("solveInput");
        auto *results = find<QAction>(window, "showResults");
        if (!results->isEnabled()) {
            QEventLoop wait;
            QObject::connect(results, &QAction::enabledChanged, &wait, &QEventLoop::quit);
            QTimer::singleShot(10000, &wait, &QEventLoop::quit);
            wait.exec();
        }
        check(QFileInfo::exists(tmp.filePath("job1.results")), "No new results");
        QProcess cli;
        cli.start(QCoreApplication::applicationDirPath() + "/cae-solve.exe",
                  {tmp.filePath("job1.inp"), tmp.filePath("cli.results"), "eigen", "reduction"});
        check(cli.waitForFinished() && cli.exitCode() == 0, "CLI failed");
        QFile gui(tmp.filePath("job1.results")), batch(tmp.filePath("cli.results"));
        check(gui.open(QIODevice::ReadOnly) && batch.open(QIODevice::ReadOnly) && gui.size() > 100 && gui.readAll() == batch.readAll(),
              "Desktop/CLI result mismatch");
        std::cout << cli.readAllStandardOutput().constData() << "identical bytes=" << gui.size() << std::endl;
        run("showResults");
        check(find<QComboBox>(window, "ModuleSelector")->currentIndex() == 7, "Result module inactive");
        run("addViewport");
        snapshot("results");
        model->setCurrentIndex(0);
        emit model->activated(0);
        check(selector->count() == 1 && viewport->isVisible(), "Part lost after INP import");
        check(tree->currentItem()->text(0) == "Part-1", "Lost part selection");
        check(find<QAction>(window, "part.hole")->isEnabled(), "Tool not enabled on return to Part");
        check(!find<QAction>(window, "part.undo")->isEnabled(), "History should be at the start");
    }
    if (argc > 3) {
        acceptDialog(QFileInfo(QString::fromLocal8Bit(argv[3])).absoluteFilePath());
        run("part.folder");
        check(selector->currentText() == "Plate-1" && tree->currentItem()->childCount() == 2, "Example failed to load");
    }
    run("part.model");
    acceptDialog();
    run("part.block");
    auto selectModule = [&](int i) {
        auto *modules = find<QComboBox>(window, "ModuleSelector");
        modules->setCurrentIndex(i);
        emit modules->activated(i);
        app.processEvents();
        check(modules->currentIndex() == i, "Module change failed");
    };
    auto *resultsAction = find<QAction>(window, "showResults");
    auto configure = [&](bool plate) {
        int index = 1;
        for (auto command : {"property", "assembly", "step", "fixed", plate ? "pressure" : "displacement"}) {
            if (index <= 4)
                selectModule(index++);
            if (plate && QString(command) == "pressure") {
                // Pick a non-default face, verify that the editor binds the OCCT role,
                // then switch explicitly to the reference case's loaded end.
                const QPointF pick(viewport->width() * .39, viewport->height() * .48);
                for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                    QMouseEvent mouse(type, pick, viewport->mapToGlobal(pick), Qt::LeftButton,
                                      type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
                    QApplication::sendEvent(viewport, &mouse);
                }
                const auto picked = find<PartModule>(window)->selectedRegion();
                check(picked >= 0 && picked != 1, "Expected picked geometry region");
                QTimer::singleShot(20, [picked] {
                    auto *faces = find<QComboBox>(*QApplication::activeModalWidget());
                    check(faces->currentIndex() == picked, "Pressure editor lost geometry selection");
                    faces->setCurrentText("XMax");
                });
            }
            if (plate && QString(command) == "property")
                QTimer::singleShot(20,
                                   [] { QApplication::activeModalWidget()->findChildren<QDoubleSpinBox *>().last()->setValue(.3); });
            acceptDialog();
            run("native." + QString(command));
        }
    };
    configure(false);
    auto solveNative = [&](QString label) {
        selectModule(6);
        run("native.submit");
        auto *action = find<QAction>(window, "showResults");
        if (!action->isEnabled()) {
            QEventLoop loop;
            QObject::connect(action, &QAction::enabledChanged, &loop, &QEventLoop::quit);
            QTimer::singleShot(15000, &loop, &QEventLoop::quit);
            loop.exec();
        }
        app.processEvents();
        check(action->isEnabled() && find<QComboBox>(window, "ModuleSelector")->currentIndex() == 7, qPrintable(log->toPlainText()));
        auto *fields = find<QComboBox>(window, "FieldSelector");
        auto *component = find<QComboBox>(window, "ComponentSelector");
        for (QString group : {"U", "RF", "S"}) {
            fields->setCurrentIndex(fields->findData(group));
            check(fields->currentData() == group && component->count() > 0, "Missing native result field");
            if (group != "S")
                component->setCurrentIndex(1);
            app.processEvents();
            if (group != "RF")
                snapshot(label + group);
        }
        check(log->toPlainText().contains("Native CSR PCG iterations="), "Missing backend log");
        std::cout << label.toStdString() << " "
                  << log->toPlainText().section("Native CSR PCG iterations=", -1).section('\n', 0, 0).toStdString() << std::endl;
    };
    auto mesh = [&](double h) {
        selectModule(5);
        QTimer::singleShot(20, [h] { find<QDoubleSpinBox>(*QApplication::activeModalWidget())->setValue(h); });
        acceptDialog();
        run("native.mesh");
        check(!find<QAction>(window, "showResults")->isEnabled(), "stale native results");
    };
    mesh(20);
    solveNative("A20");
    mesh(10);
    solveNative("A10");
    auto *meshView = find<MeshViewport>(window);
    const QPointF center(meshView->width() * .47, meshView->height() * .47);
    for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent event(type, center, meshView->mapToGlobal(center), Qt::LeftButton,
                          type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(meshView, &event);
    }
    check(log->toPlainText().contains(QStringLiteral("· 节点 [")), "Native mesh picking failed");
    auto saveStudy = [&](QString label) {
        const auto path = tmp.filePath(label + ".caeproj");
        acceptDialog(path);
        run("project.as");
        check(QFileInfo::exists(path), "Project save");
        if (argc > 1) {
            QFile source(path);
            check(source.open(QIODevice::ReadOnly), "Reading example");
            QFile out(QDir(QString::fromLocal8Bit(argv[1])).filePath(label + ".caeproj"));
            check(out.open(QIODevice::WriteOnly) && out.write(source.readAll()) == source.size(), "Saving example");
        }
        return path;
    };
    auto reopen = [&](QString path) {
        acceptDialog(path);
        run("project.open");
        check(!resultsAction->isEnabled() && find<QAction>(window, "solveInput")->isEnabled(),
              "Opening must rebuild mesh without stale results");
    };
    const auto a = saveStudy("A");
    reopen(a);
    solveNative("AReopen");
    selectModule(4);
    acceptDialog();
    run("native.pressure");
    check(!find<QAction>(window, "showResults")->isEnabled(), "Pressure must invalidate result");
    solveNative("hexPressure");
    model->setCurrentIndex(0);
    emit model->activated(0);
    acceptDialog(tmp.filePath("block.cspart"));
    run("part.save");
    saveStudy("pressureBlock");
    run("part.model");
    acceptDialog();
    run("part.block");
    acceptDialog();
    run("part.hole");
    configure(true);
    snapshot("BLoad");
    mesh(8);
    snapshot("BMesh");
    solveNative("B");
    const auto b = saveStudy("B");
    auto document = NativeProject::load(b);
    check(document.study.pressure && document.study.magnitude == 1 && document.study.elastic.poissonRatio == .3 &&
              document.study.fixed == "XMin" && document.study.driven == "XMax" && document.study.seed == 8 &&
              document.study.chord == .2 && document.instance && document.step && document.section &&
              document.part.holes.size() == 1 && document.lastReport.contains("Native CSR PCG iterations="),
          "B settings not saved");
    reopen(b);
    solveNative("BReopen");
    auto change = [&](int module, QString command, double value) {
        selectModule(module);
        QTimer::singleShot(20, [value] { find<QDoubleSpinBox>(*QApplication::activeModalWidget())->setValue(value); });
        acceptDialog();
        run(command);
        check(!resultsAction->isEnabled(), "old result should be invalid");
    };
    change(1, "native.property", 200000);
    selectModule(6);
    check(find<QAction>(window, "solveInput")->isEnabled(), "material invalidated mesh");
    solveNative("BMaterial");
    change(4, "native.pressure", 2);
    solveNative("BPressure");
    mesh(10);
    solveNative("BSeed");
    change(0, "part.edit", 105);
    selectModule(6);
    check(!find<QAction>(window, "solveInput")->isEnabled(), "geometry did not invalidate mesh");
    mesh(8);
    solveNative("BGeometry");
    saveStudy("modified");
    const auto bad = tmp.filePath("bad.caeproj");
    {
        QFile f(bad);
        check(f.open(QIODevice::WriteOnly), "bad project");
        f.write("{broken");
    }
    acceptDialog(bad);
    run("project.open");
    check(log->toPlainText().contains(QStringLiteral("工程打开失败")) && resultsAction->isEnabled(),
          "Bad project damaged current model");
    document.study.fixed = "UnknownFace";
    document.save(bad);
    reopen(bad);
    run("native.submit");
    check(log->toPlainText().contains(QStringLiteral("无法提交")) && !resultsAction->isEnabled(), "Missing region diagnostic");
    document.study.fixed = "XMin";
    document.study.driven = "YMax";
    document.study.pressure = false;
    document.save(bad);
    reopen(bad);
    run("native.submit");
    auto *submit = find<QAction>(window, "solveInput");
    if (!submit->isEnabled()) {
        QEventLoop loop;
        QObject::connect(submit, &QAction::enabledChanged, &loop, &QEventLoop::quit);
        QTimer::singleShot(5000, &loop, &QEventLoop::quit);
        loop.exec();
    }
    check(log->toPlainText().contains("Conflicting prescribed displacement") && !resultsAction->isEnabled(), "Job failure diagnostic");
    window.close();
    std::cout << "Workbench smoke test passed" << std::endl;
    return 0;
}
