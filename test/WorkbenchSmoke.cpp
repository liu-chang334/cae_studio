#include "MainWindow.h"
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
    QTimer::singleShot(45000, [] { check(false, "Workbench smoke timeout"); });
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
        run("showResults");
        check(find<QComboBox>(window, "ModuleSelector")->currentIndex() == 2, "Result module inactive");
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
    window.close();
    std::cout << "Workbench smoke test passed" << std::endl;
    return 0;
}
