#include "DisplacementResultIO.h"
#include "MainWindow.h"
#include "MeshViewport.h"
#include "MultiChecks.h"
#include "PartModule.h"
#include "PartViewport.h"
#include "StepResultIO.h"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QEventLoop>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QQueue>
#include <QScreen>
#include <QScrollBar>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVariantAnimation>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <vtkCamera.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>

struct WorkbenchProbe {
    static const auto &frame(MainWindow &w) { return w.resultSteps_.at(0).frames.at(0); }
    static bool failedRetry(MainWindow &w) {
        auto previous = w.successful_.id;
        auto retry = w.successful_;
        retry.id = cae::newId();
        w.finishNative(retry, {}, QStringLiteral("作业失败 · 回调测试"));
        return w.successful_.id == previous && w.hasResults() && w.jobStatus_.contains("本次失败") && !w.resultDirty_;
    }
    static auto starts(MainWindow &w) { return w.solveStarts_; }
    static bool clean(MainWindow &w) { return !w.projectDirty_; }
    static int active(MainWindow &w) { return w.activeView_; }
    static bool scale(MainWindow &w, double value) {
        if (!w.deformationScale_->isEnabled() || w.deformationScale_->value() == value)
            return false;
        w.deformationScale_->setValue(value);
        return !w.autoScaleCheck_->isChecked() && w.deformationScale_->value() == value;
    }
    static void verify(MainWindow &w, bool d) {
        auto &r = w.resultSteps_.at(0);
        ensure(r.report.backend == "Native CSR PCG" && r.report.relative < 1e-9, "GUI backend/residual");
        verifyCD(w.currentModel_, r, d, false);
    }
    static auto meshIdentity(MainWindow &w) { return w.native_->mesh.nodes.data(); }

    static const cae::Study &study(MainWindow &w) { return w.project_.study; }
    static QList<MeshViewport *> ordered(MainWindow &w) {
        QList<MeshViewport *> result;
        for (auto &v : w.views_)
            result << v.mesh;
        return result;
    }
    static void closeActive(MainWindow &w) { w.views_[w.activeView_].close->click(); }
    static void checkPlaceholder(MainWindow &w, QAction *a) {
        auto rev = w.revision_;
        auto last = w.project_.lastReport;
        auto dirty = w.projectDirty_;
        auto part = w.parts_->solid();
        auto module = w.module_;
        auto results = w.resultSteps_.size();
        bool invoked = false;
        auto link = QObject::connect(a, &QAction::triggered, [&] { invoked = true; });
        a->trigger();
        QObject::disconnect(link);
        if (a->isEnabled() || invoked || w.projectDirty_ != dirty || w.revision_ != rev || w.project_.lastReport != last ||
            w.parts_->solid() != part || w.module_ != module || w.resultSteps_.size() != results) {
            std::cerr << "Reserved command changed state " << a->objectName().toStdString() << std::endl;
            std::exit(1);
        }
    }
    static bool history(MainWindow &w) {
        auto before = w.project_;
        auto rev = w.revision_;
        auto p = before;
        auto r = p.study.makeRegion("未使用集合", false, {"ZMin"});
        p.study.regions.append(r);
        if (!w.hasResults() || w.projectDirty_ || !w.commitEdit(p, "new"))
            return false;
        p.study.regions.last().name = "改名";
        if (!w.commitEdit(p, "rename") || w.commitEdit(p, "no change"))
            return false;
        auto undo = w.findChild<QAction *>("part.undo"), redo = w.findChild<QAction *>("part.redo");
        undo->trigger();
        if (!w.projectDirty_ || w.project_.study.regions.last().name != r.name)
            return false;
        undo->trigger();
        if (w.projectDirty_ || w.project_.json() != before.json())
            return false;
        redo->trigger();
        redo->trigger();
        if (w.project_.study.regions.last().id != r.id || w.project_.study.regions.last().name != "改名")
            return false;
        undo->trigger();
        undo->trigger();
        return w.revision_ == rev && w.hasResults() && !w.projectDirty_;
    }
    static void expire(MainWindow &w) { ++w.revision_; }
    static bool running(MainWindow &w) { return w.solving_; }
};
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

template <typename Predicate> void waitUntil(Predicate ready, const char *why) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!ready() && elapsed.elapsed() < 15000) {
        QEventLoop loop;
        QTimer::singleShot(15, &loop, &QEventLoop::quit);
        loop.exec();
    }
    check(ready(), why);
}

using Visit = std::function<void(QDialog *)>;
QQueue<Visit> dialogs;
void acceptDialog(const QString &file = {}, Visit configure = {}) {
    dialogs.enqueue([file, configure](QDialog *dialog) {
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
        if (configure)
            configure(dialog);
        auto *box = dialog->findChild<QDialogButtonBox *>();
        if (box && box->button(QDialogButtonBox::Ok)) {
            check(box->button(QDialogButtonBox::Ok)->isEnabled(), "OK disabled");
            box->button(QDialogButtonBox::Ok)->click();
        } else
            dialog->accept();
    });
}

class HiddenDialogs : public QObject {
    bool eventFilter(QObject *obj, QEvent *event) override {
        auto *dialog = qobject_cast<QDialog *>(obj);
        if (event->type() == QEvent::Polish && (dialog || qobject_cast<QMenu *>(obj)))
            static_cast<QWidget *>(obj)->setAttribute(Qt::WA_DontShowOnScreen);
        if (event->type() == QEvent::Show && dialog && dialog->isModal()) {
            check(!dialogs.isEmpty(),
                  qPrintable("Unexpected modal: " + dialog->windowTitle() + " " +
                             (qobject_cast<QMessageBox *>(dialog) ? static_cast<QMessageBox *>(dialog)->text() : "")));
            auto action = dialogs.dequeue();
            QTimer::singleShot(0, dialog, [dialog, action] {
                check(dialog->isVisible(), "Dialog disappeared before interaction");
                action(dialog);
            });
        }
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
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tmp.path());
    const auto out = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString{};
    const QDir output(out.isEmpty() || out == "--ctest" ? tmp.filePath("captures") : out);
    check(QDir().mkpath(output.absolutePath()), "Missing output directory");
    MainWindow window;
    // Mask the local working path in captures without changing file chooser behavior.
    find<QToolButton>(window, "WorkingDirectory")->setText(QStringLiteral("工作目录   …\\CAEStudio"));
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
    QMap<QString, int> invoked;
    for (auto *a : window.findChildren<QAction *>()) {
        const auto id = a->objectName();
        if (!id.isEmpty())
            QObject::connect(a, &QAction::triggered, &window, [&, id] { ++invoked[id]; });
    }
    QSet<QString> listed;
    QFile inventory(output.filePath("commands.tsv"));
    check(inventory.open(QIODevice::WriteOnly | QIODevice::Text), "Inventory");
    QTextStream record(&inventory);
    record << "context\tlocation\tid\tcommand\tshortcut\tenabled\thint\n";
    auto audit = [&](const QString &stage) {
        auto entry = [&](QString where, QAction *a) {
            if (!a || a->isSeparator() || a->text().isEmpty())
                return;
            if (!a->objectName().isEmpty())
                listed.insert(a->objectName());
            record << stage << '\t' << where << '\t' << a->objectName() << '\t' << a->text() << '\t' << a->shortcut().toString()
                   << '\t' << a->isEnabled() << '\t' << a->toolTip().replace('\n', ' ') << '\n';
        };
        for (auto *top : window.menuBar()->actions())
            if (top->isVisible() && top->menu())
                for (auto *a : top->menu()->actions())
                    entry(top->text(), a);
        for (auto *bar : window.findChildren<QToolBar *>())
            if (bar->isVisible())
                for (auto *a : bar->actions())
                    entry(bar->objectName(), a);
        for (auto *btn : find<QStackedWidget>(window, "Toolbox")->currentWidget()->findChildren<QToolButton *>()) {
            check(!btn->accessibleName().isEmpty(), "Unnamed tool");
            entry("Toolbox", btn->defaultAction());
            if (btn->menu())
                for (auto *a : btn->menu()->actions())
                    entry("Tool group", a);
        }
        int reserved = 0;
        for (auto *a : window.findChildren<QAction *>())
            if (a->objectName().startsWith("reserved.")) {
                check(a->toolTip().contains(QStringLiteral("暂未实现")), "Missing placeholder reason");
                WorkbenchProbe::checkPlaceholder(window, a);
                ++reserved;
            }
        check(reserved >= 12, "Missing placeholders");
        for (QTreeWidgetItemIterator it(tree); *it; ++it) {
            auto *item = *it;
            if (item->isDisabled())
                check(item->toolTip(0).contains(QStringLiteral("暂未实现")), "Unexplained disabled tree item");
            if (!item->isHidden())
                record << stage << "\tTree\t" << item->data(0, Qt::UserRole + 4).toString() << '\t' << item->text(0) << "\t\t"
                       << !item->isDisabled() << "\t" << item->toolTip(0) << '\n';
        }
        record.flush();
        std::cout << "audit " << stage.toStdString() << " placeholders=" << reserved << std::endl;
    };
    auto snapshot = [&](const QString &name) {
        app.processEvents();
        if (argc > 1) {
            const auto file = output.filePath(name + ".png");
            check(window.grab().save(file), "Saving screenshot failed");
        }
    };
    auto featureCount = [&] {
        auto *item = tree->currentItem();
        int count = 0;
        for (int i = 0; i < item->childCount(); ++i)
            if (item->child(i)->data(0, Qt::UserRole + 1).isValid())
                ++count;
        return count;
    };
    auto node = [&](QString id) -> QTreeWidgetItem * {
        for (QTreeWidgetItemIterator it(tree); *it; ++it)
            if ((*it)->data(0, Qt::UserRole + 4) == id)
                return *it;
        check(false, "Missing tree object");
        return nullptr;
    };
    check(node("steps")->child(0)->text(0) == "Initial" && node("profiles")->isDisabled(), "Object tree");
    tree->setCurrentItem(node("loads"));
    check(find<QComboBox>(window, "ModuleSelector")->currentData() == int(MainWindow::Part), "Single click changed module");
    tree->setCurrentItem(node("parts"));
    tree->scrollToTop();
    std::cout << "DPR=" << window.devicePixelRatioF() << " logicalDpi=" << window.screen()->logicalDotsPerInch()
              << " QT_SCALE_FACTOR=" << qgetenv("QT_SCALE_FACTOR").constData() << std::endl;
    window.showNormal();
    window.resize(1440, 900);
    app.processEvents();
    tree->scrollToTop();
    snapshot("empty");
    audit("empty");
    for (auto size : {QSize(2548, 1519), QSize(1920, 1080), QSize(920, 600), QSize(1440, 900)}) {
        window.resize(size);
        snapshot(QString("layout%1").arg(size.width()));
        const auto at = [&](QWidget *w) { return w->mapTo(&window, QPoint{}); };
        auto *prompt = find<QLabel>(window, "Prompt");
        auto *messages = find<QWidget>(window, "Messages");
        auto *context = find<QWidget>(window, "Context");
        auto *tabs = find<QWidget>(window, "DatabaseTabs");
        std::cout << "layout " << window.width() << "x" << window.height() << " top " << at(tabs).y() << " tree " << tabs->width()
                  << " viewport " << at(viewport).x() << "," << at(viewport).y() << " viewportSize " << viewport->width() << ","
                  << viewport->height() << " promptY " << at(prompt).y() << " logY " << at(messages).y() << " log "
                  << messages->height() << std::endl;
        check(window.size() == size && at(tabs).y() == at(context).y() && at(prompt).x() >= tabs->width() &&
                  messages->width() == size.width(),
              "Layout mismatch");
    }
    auto *splitter = find<QSplitter>(window, "TreeSplitter");
    {
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, "CAEStudio", "Workbench");
        settings.setValue("tree", -1);
        settings.setValue("log", "invalid");
        settings.sync();
        MainWindow fallback;
        fallback.setAttribute(Qt::WA_DontShowOnScreen);
        fallback.resize(window.size());
        fallback.show();
        app.processEvents();
        check(qAbs(find<QSplitter>(fallback, "TreeSplitter")->sizes()[0] - 230) < 6 &&
                  qAbs(find<QWidget>(fallback, "Messages")->height() - 225) < 6,
              "Invalid layout fallback");
    }
    splitter->setSizes({330, 1106});
    emit splitter->splitterMoved(330, 1);
    {
        MainWindow other;
        other.setAttribute(Qt::WA_DontShowOnScreen);
        other.resize(window.size());
        other.show();
        app.processEvents();
        check(qAbs(find<QSplitter>(other, "TreeSplitter")->sizes()[0] - 330) < 6, "Restore layout failed");
    }
    run("layout.reset");
    check(qAbs(splitter->sizes()[0] - 230) < 5, "Layout reset");
    auto mouse = [](QWidget *target, QEvent::Type type, QPointF point, Qt::MouseButton button = Qt::LeftButton) {
        QMouseEvent event(type, point, target->mapToGlobal(point), button, type == QEvent::MouseButtonRelease ? Qt::NoButton : button,
                          Qt::NoModifier);
        QApplication::sendEvent(target, &event);
    };
    auto menuClick = [&](QMenu *menu, QAction *action) {
        check(action->isEnabled() && menu->actions().contains(action), "Unavailable menu action");
        menu->popup(window.mapToGlobal(QPoint(80, 80)));
        waitUntil([&] { return menu->isVisible(); }, "Menu not visible");
        auto center = menu->actionGeometry(action).center();
        mouse(menu, QEvent::MouseButtonPress, center);
        mouse(menu, QEvent::MouseButtonRelease, center);
        check(!menu->isVisible(), "Menu remained open");
        std::cout << "menu click " << action->objectName().toStdString() << std::endl;
    };
    auto menuRun = [&](QString id) {
        auto *a = find<QAction>(window, id);
        for (auto *entry : window.menuBar()->actions()) {
            if (entry->isVisible() && entry->menu() && entry->menu()->actions().contains(a)) {
                menuClick(entry->menu(), a);
                app.processEvents();
                return;
            }
        }
        check(false, qPrintable("Missing visible menu " + id));
    };
    auto toolbox = [&](QString id) {
        auto *button = find<QToolButton>(*find<QStackedWidget>(window, "Toolbox")->currentWidget(), "tool." + id);
        check(button->isVisible() && button->isEnabled(), qPrintable("Inactive tool " + id));
        const auto center = button->rect().center();
        mouse(button, QEvent::MouseButtonPress, center);
        mouse(button, QEvent::MouseButtonRelease, center);
        app.processEvents();
        std::cout << "tool click " << id.toStdString() << std::endl;
    };
    auto treeRun = [&](QString id) {
        auto *item = node(id);
        tree->scrollToItem(item);
        app.processEvents();
        auto center = tree->visualItemRect(item).intersected(tree->viewport()->rect()).center();
        check(tree->itemAt(center) == item, "Tree item not visible");
        for (auto type :
             {QEvent::MouseButtonPress, QEvent::MouseButtonRelease, QEvent::MouseButtonDblClick, QEvent::MouseButtonRelease})
            mouse(tree->viewport(), type, center);
        app.processEvents();
        std::cout << "tree double click " << id.toStdString() << std::endl;
    };
    const auto cancelDialog = [](QDialog *d) { d->reject(); };
    const auto dismissWarning = [](QDialog *d) {
        auto *box = qobject_cast<QMessageBox *>(d);
        check(box && box->icon() == QMessageBox::Warning, "Expected validation warning");
        box->done(QMessageBox::Ok);
    };
    dialogs.enqueue(cancelDialog);
    menuRun("part.part");
    check(selector->count() == 0, "Cancelled part created");

    acceptDialog();
    run("part.block");
    check(selector->currentText() == "Part-1", "Create part failed");
    acceptDialog();
    run("part.hole");
    check(tree->currentItem()->data(0, Qt::UserRole + 1).toInt() == 0, "Expected selected hole");
    dialogs.enqueue([](QDialog *d) {
        check(qobject_cast<QMessageBox *>(d), "Properties dialog");
        d->accept();
    });
    run("part.query");
    run("part.top");
    run("part.iso");

    auto volume = find<PartModule>(window)->solid()->volume;
    check(std::abs(volume - 140575.222039) < .0001, "Plate volume");
    std::cout << "OCCT volume=" << QString::number(volume, 'f', 6).toStdString() << std::endl;
    snapshot("plate");
    acceptDialog({}, [](QDialog *d) { find<QDoubleSpinBox>(*d, "HoleX")->setValue(150); });
    dialogs.enqueue(dismissWarning);
    dialogs.enqueue(cancelDialog);
    run("part.edit");
    check(find<PartModule>(window)->solid()->volume == volume, "Invalid hole changed volume");
    acceptDialog({}, [](QDialog *d) { find<QLineEdit>(*d, "PartName")->setText("Part-1"); });
    dialogs.enqueue(dismissWarning);
    dialogs.enqueue(cancelDialog);
    run("part.part");
    check(selector->count() == 1, "Duplicate part accepted");
    std::cout << "hole bounds and duplicate name rejected" << std::endl;
    dialogs.enqueue(cancelDialog);
    run("part.edit");
    check(find<PartModule>(window)->solid()->volume == volume, "Cancelled edit changed geometry");
    run("part.undo");
    check(featureCount() == 1, "Undo failed");
    run("part.redo");
    run("part.remove");
    check(featureCount() == 1, "Delete hole");
    run("part.undo");
    check(tree->currentItem()->data(0, Qt::UserRole + 1).toInt() == 0, "Restore hole");
    acceptDialog({}, [](QDialog *d) { find<QDoubleSpinBox>(*d, "HoleRadius")->setValue(7.5); });
    run("part.edit");
    acceptDialog(partFile);
    run("part.save");
    check(QFileInfo::exists(partFile), "Saving part failed");
    acceptDialog(tmp.filePath("copy.cspart"));
    menuRun("part.saveAs");
    check(QFileInfo::exists(tmp.filePath("copy.cspart")), "Part save as");
    dialogs.enqueue([](QDialog *d) {
        check(qobject_cast<QMessageBox *>(d), "Help dialog");
        d->accept();
    });
    menuRun("help.usage");
    run("part.model");
    check(selector->count() == 0, "New document failed");
    acceptDialog(partFile);
    run("part.folder");
    check(selector->count() == 1 && featureCount() == 2, "Reloading features failed");
    const QPointF hit(viewport->width() * 0.39, viewport->height() * 0.48);
    for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent mouse(type, hit, viewport->mapToGlobal(hit), Qt::LeftButton,
                          type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(viewport, &mouse);
    }
    check(log->toPlainText().contains(QStringLiteral("面积")), "Face properties missing");
    window.resize(920, 600);
    snapshot("compact");
    auto *fly = find<QToolButton>(window, "tool.part.block");
    check(fly->menu() && fly->defaultAction()->objectName() == "part.block", "Missing solid group");
    bool shown = false;
    auto hook = QObject::connect(fly->menu(), &QMenu::aboutToShow, fly, [&] {
        shown = true;
        QTimer::singleShot(0, fly->menu(), &QMenu::close);
    });
    mouse(fly, QEvent::MouseButtonPress, QPointF(6, 15));
    waitUntil([&] { return shown; }, "Long press did not open tool group");
    mouse(fly, QEvent::MouseButtonRelease, QPointF(6, 15));
    QObject::disconnect(hook);
    check(selector->count() == 1, "Long press committed a solid");
    std::cout << "tool group hold and cancel passed" << std::endl;
    acceptDialog();
    menuClick(fly->menu(), find<QAction>(window, "part.cylinder"));
    check(fly->defaultAction()->objectName() == "part.cylinder", "Tool memory");
    dialogs.enqueue(cancelDialog);
    fly->click();
    check(selector->count() == 2 && fly->defaultAction()->objectName() == "part.cylinder", "Repeat tool changed selection on cancel");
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
        acceptDialog(tmp.path());
        run("openInput");
        check(model->currentData() == "model.analysis" && !viewport->isVisible(), "INP import failed");
        window.resize(1280, 760);
        audit("INP");
        waitUntil(
            [&] {
                for (auto *a : window.findChildren<QVariantAnimation *>())
                    if (a->loopCount() == 1 && a->state() == QAbstractAnimation::Running)
                        return false;
                return true;
            },
            "Import did not finish");
        snapshot("mesh");
        dialogs.enqueue(cancelDialog);
        menuRun("input.steps");
        for (auto id : {"view.loads", "view.loads", "view.loads", "view.boundaries", "view.boundaries"})
            run(id);
        menuRun("model.native");
        menuRun("model.input");
        check(model->currentData() == "model.analysis" && !viewport->isVisible(), "Return to imported model");
        acceptDialog(tmp.path());
        find<QToolButton>(window, "WorkingDirectory")->click();
        check(model->currentData() == "model.analysis" &&
                  find<QToolButton>(window, "WorkingDirectory")->toolTip().startsWith(tmp.path()),
              "Working directory switched input");
        find<QToolButton>(window, "WorkingDirectory")->setText(QStringLiteral("工作目录   …\\CAEStudio"));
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
        check(find<QLabel>(window, "ResultSource")->toolTip().startsWith("INP"), "INP source label");
        check(find<QComboBox>(window, "ModuleSelector")->currentData().toInt() == MainWindow::Visualization, "Result module inactive");
        run("addViewport");
        snapshot("results");
        // 在小型副本中组合静力/频率步，另做一个多帧显式算例。
        QFile modalFile(QDir(QString::fromLocal8Bit(argv[2])).filePath("../modal/modal.inp"));
        check(modalFile.open(QIODevice::ReadOnly), "Missing modal fixture");
        const auto example = modalFile.readAll();
        for (bool modal : {true, false}) {
            const QString path = tmp.filePath(modal ? "modes" : "dynamic");
            check(QDir().mkpath(path), "Cannot create INP workspace");
            QFile input(path + "/test.inp");
            check(input.open(QIODevice::WriteOnly), "Missing INP");
            auto contents = example.left(example.indexOf("*Step"));
            if (modal)
                contents += "*Step, name=PRE\n*Static\n*Cload\n4,3,1\n*Output, field\n*Node Output\nU,RF\n*End Step\n" +
                            example.mid(example.indexOf("*Step"));
            else
                contents += "*Step, name=TIME\n*Dynamic, Explicit, Direct User Control\n0.0001,0.002\n*Cload\n4,3,1\n*Output, "
                            "field\n*Node Output\nU\n*End Step\n";
            input.write(contents);
            input.close();
            acceptDialog();
            acceptDialog(path);
            run("openInput");
            acceptDialog();
            run("solveInput");
            waitUntil([&] { return !WorkbenchProbe::running(window); }, "INP solve timeout");
            check(results->isEnabled(), qPrintable(log->toPlainText()));
            run("showResults");
            auto *frame = find<QSpinBox>(window, "ResultFrame");
            auto *steps = find<QComboBox>(window, "ContextStep");
            auto *fields = find<QComboBox>(window, "ResultVariable");
            auto *play = find<QToolButton>(window, "ResultPlayback");
            if (modal) {
                check(steps->count() == 2, "Multi-step INP");
                steps->setCurrentIndex(steps->findText("MODES"));
                check(frame->maximum() == 5 && frame->value() == 1 && !play->isVisible(), "Mode selection");
                frame->setValue(3);
                check(frame->toolTip().contains("Hz") &&
                          !static_cast<QStandardItemModel *>(fields->model())->item(fields->findData("RF"))->isEnabled(),
                      "Modal output filter");
                snapshot("Modes");
            } else {
                check(frame->maximum() > 1, "No explicit frames");
                frame->setValue(1);
                play->click();
                waitUntil([&] { return frame->value() > 1; }, "Playback timeout");
                play->click();
                snapshot("Playback");
            }
            std::cout << (modal ? "modes" : "playback") << " frames=" << frame->maximum() << std::endl;
        }
        model->setCurrentIndex(model->findData("model.native"));
        emit model->activated(model->currentIndex());
        check(selector->count() == 1 && viewport->isVisible(), "Part lost after INP import");
        check(tree->currentItem()->text(0) == "Part-1", "Lost part selection");
        check(find<QAction>(window, "part.hole")->isEnabled(), "Tool not enabled on return to Part");
        check(!find<QAction>(window, "part.undo")->isEnabled(), "History should be at the start");
    }
    if (argc > 3) {
        acceptDialog(QFileInfo(QString::fromLocal8Bit(argv[3])).absoluteFilePath());
        run("part.folder");
        check(selector->currentText() == "Plate-1" && featureCount() == 2, "Example failed to load");
    }
    run("part.model");
    acceptDialog();
    run("part.block");
    bool useSelector = false;
    auto selectModule = [&](int i) {
        auto *modules = find<QComboBox>(window, "ModuleSelector");
        if (useSelector && modules->currentData() != i) {
            modules->showPopup();
            auto list = modules->view();
            auto idx = modules->model()->index(modules->findData(i), 0);
            list->scrollTo(idx);
            app.processEvents();
            auto at = list->visualRect(idx).intersected(list->viewport()->rect()).center();
            check(list->indexAt(at) == idx, "module list missing");
            mouse(list->viewport(), QEvent::MouseButtonPress, at);
            mouse(list->viewport(), QEvent::MouseButtonRelease, at);
        } else if (!useSelector) {
            modules->setCurrentIndex(modules->findData(i));
            emit modules->activated(modules->currentIndex());
        }
        app.processEvents();
        check(modules->currentData().toInt() == i, "Module change failed");
    };
    auto *resultsAction = find<QAction>(window, "showResults");
    auto click = [&](Qt::MouseButton b, QPointF point, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, point, viewport->mapToGlobal(point), b, type == QEvent::MouseButtonPress ? b : Qt::NoButton,
                              modifiers);
            QApplication::sendEvent(viewport, &event);
        }
        app.processEvents();
    };
    auto pickFixed = [&] {
        acceptDialog();
        menuRun("native.fixed");
        run("part.left");
        auto at = QPointF(viewport->rect().center());
        QMouseEvent hover(QEvent::MouseMove, at, viewport->mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(viewport, &hover);
        check(viewport->hoveredFace() >= 0, "Preselection failed");
        click(Qt::LeftButton, at);
        click(Qt::LeftButton, {3, 3});
        auto *done = find<QPushButton>(window, "pick.done");
        check(!done->isEnabled(), "Empty pick allowed");
        click(Qt::LeftButton, at);
        check(done->isEnabled() && find<QComboBox>(window, "PickRoles")->currentText() == "XMin", "XMin pick failed");
        snapshot("pickFixed");
        auto *undo = find<QAction>(window, "part.undo");
        const auto undoText = undo->text();
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(viewport, &esc);
        check(!done->isVisible() && undo->text() == undoText, "Esc lost history or operation still active");
        acceptDialog();
        menuRun("native.fixed");
        dialogs.enqueue(cancelDialog);
        QTimer::singleShot(0, [&] {
            auto *menu = window.findChild<QMenu *>("PickMenu");
            check(menu, "Missing pick context menu");
            auto *action = menu->findChild<QAction *>("pick.back");
            check(action && action->isEnabled(), "Back unavailable");
            auto center = menu->actionGeometry(action).center();
            mouse(menu, QEvent::MouseButtonPress, center);
            mouse(menu, QEvent::MouseButtonRelease, center);
        });
        click(Qt::RightButton, at);
        check(!done->isVisible() && dialogs.isEmpty(), "Context back failed");
        std::cout << "context back and cancel passed" << std::endl;
        acceptDialog();
        menuRun("native.fixed");
        selectModule(MainWindow::Part);
        check(!done->isVisible() && find<QComboBox>(window, "PickFilter")->isEnabled(), "Module change left a selection");
        selectModule(MainWindow::Load);
        acceptDialog();
        menuRun("native.fixed");
        run("view.rotate");
        run("part.left");
        click(Qt::LeftButton, at);
        mouse(viewport, QEvent::MouseButtonPress, at, Qt::MiddleButton);
        mouse(viewport, QEvent::MouseMove, at + QPointF(30, 20), Qt::MiddleButton);
        mouse(viewport, QEvent::MouseButtonRelease, at + QPointF(30, 20), Qt::MiddleButton);
        check(done->isVisible() && done->isEnabled(), "Pan completed selection");
        run("part.left");
        acceptDialog();
        click(Qt::MiddleButton, at);
        run("part.iso");
    };
    auto drive = [&](bool pressure, double value, bool conflict = false) {
        selectModule(MainWindow::Load);
        acceptDialog();
        if (!pressure && WorkbenchProbe::study(window).condition("displacement")) {
            node("bcs")->setExpanded(true);
            treeRun("bcs.2");
        } else if (pressure && WorkbenchProbe::study(window).condition("pressure")) {
            node("loads")->setExpanded(true);
            treeRun("loads.1");
        } else
            menuRun(pressure ? "native.pressure" : "native.displacement");
        check(dialogs.isEmpty() && find<QPushButton>(window, "pick.done")->isVisible(), "missing condition edit selection");
        run("part.right");
        click(Qt::LeftButton, viewport->rect().center());
        check(find<QComboBox>(window, "PickRoles")->currentText() == "XMax", "XMax face");
        if (pressure && value == 1 && !conflict)
            snapshot("LoadPicking");
        acceptDialog({}, [value](QDialog *dlg) {
            check(dlg && dlg->objectName() == "ConditionParameters", "Missing load parameters");
            if (auto u = dlg->findChild<QLineEdit *>("U1"))
                u->setText(QString::number(value));
            else
                find<QDoubleSpinBox>(*dlg)->setValue(value);
        });
        if (conflict)
            dialogs.enqueue([](QDialog *d) {
                auto *box = qobject_cast<QMessageBox *>(d);
                check(box, "No explicit conflict");
                box->button(QMessageBox::Yes)->click();
            });
        find<QPushButton>(window, "pick.done")->click();
        check(dialogs.isEmpty(), "parameters not applied");
        run("part.iso");
    };
    auto configure = [&](bool plate, bool supports = true) {
        for (auto command : {"property", "section", "assign", "assembly", "step", "fixed", plate ? "pressure" : "displacement"}) {
            selectModule(find<QAction>(window, "native." + QString(command))->property("module").toInt());
            if (QString(command) == "assign") {
                toolbox("native.assign");
                click(Qt::LeftButton, QPointF(viewport->width() * .39, viewport->height() * .48));
                acceptDialog();
                find<QPushButton>(window, "pick.done")->click();
                snapshot("Property");
                continue;
            }
            if (QString(command) == "fixed") {
                if (!supports)
                    return;
                pickFixed();
                continue;
            }
            if (QString(command) == "pressure" || QString(command) == "displacement") {
                drive(plate, plate ? 1 : .1);
                continue;
            }
            if (plate && QString(command) == "property")
                acceptDialog({}, [](QDialog *d) { find<QDoubleSpinBox>(*d, "PoissonRatio")->setValue(.3); });
            else
                acceptDialog();
            if (QString(command) == "property")
                menuRun("native.property");
            else
                toolbox("native." + QString(command));
            if (QString(command) == "step" || QString(command) == "assembly")
                snapshot(command);
        }
    };
    auto *modules = find<QComboBox>(window, "ModuleSelector");
    tree->setCurrentItem(node("materials"));
    dialogs.enqueue(cancelDialog);
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    tree->setFocus();
    app.processEvents();
    QApplication::sendEvent(tree, &enter);
    check(dialogs.isEmpty() && node("materials.1")->isHidden(), "Tree Enter opened wrong command");
    std::cout << "tree enter and cancel passed" << std::endl;
    for (int id : {MainWindow::Interaction, MainWindow::Optimization, MainWindow::Sketch}) {
        const int i = modules->findData(id);
        check(i >= 0 && !static_cast<QStandardItemModel *>(modules->model())->item(i)->isEnabled(), "Enabled reserved module");
        int old = modules->currentIndex();
        emit modules->activated(i);
        check(old == modules->currentIndex(), "Invalid module entered");
    }
    for (int id : {MainWindow::Property, MainWindow::Assembly, MainWindow::Step, MainWindow::Load, MainWindow::Mesh, MainWindow::Job,
                   MainWindow::Visualization, MainWindow::Part}) {
        selectModule(id);
        audit(QString::number(id));
    }
    selectModule(MainWindow::Job);
    run("native.submit");
    auto *jobs = find<QDialog>(window, "JobManager");
    auto *missing = find<QListWidget>(*jobs);
    menuRun("native.dataCheck");
    check(jobs->grab().save(output.filePath("DataCheckIssues.png")), "check capture");
    check(jobs->isVisible() && missing->count() >= 7, "Missing prerequisites");
    for (int i = 0; i < missing->count(); ++i) {
        auto *item = missing->item(i);
        if (item->data(Qt::UserRole) == "materials") {
            auto pos = missing->visualItemRect(item).center();
            for (auto type :
                 {QEvent::MouseButtonPress, QEvent::MouseButtonRelease, QEvent::MouseButtonDblClick, QEvent::MouseButtonRelease})
                mouse(missing->viewport(), type, pos);
            break;
        }
    }
    check(modules->currentData() == int(MainWindow::Property) && tree->currentItem() == node("materials"),
          "Missing material location");
    auto makeRegion = [&](QString name, QString view, bool surface = false, bool pair = false) {
        selectModule(MainWindow::Load);
        acceptDialog({}, [&](QDialog *d) { find<QLineEdit>(*d, "RegionName")->setText(name); });
        toolbox(surface ? "native.surface" : "native.set");
        run("part." + view);
        click(Qt::LeftButton, viewport->rect().center());
        if (pair) {
            run("part.top");
            click(Qt::LeftButton, viewport->rect().center(), Qt::ShiftModifier);
            check(viewport->selectedFaces().size() == 2, "Shift append");
            click(Qt::LeftButton, viewport->rect().center(), Qt::ControlModifier);
            check(viewport->selectedFaces().size() == 1, "Ctrl remove");
            click(Qt::LeftButton, viewport->rect().center(), Qt::ShiftModifier);
            run("part.iso");
            snapshot("MultiPick");
        }
        click(Qt::MiddleButton, viewport->rect().center());
        check(WorkbenchProbe::study(window).regions.last().name == name, "region commit");
    };
    auto regionSeries = [&] {
        makeRegion("Set-X0", "left");
        makeRegion("Set-Y0", "front");
        makeRegion("Set-Z0", "bottom");
        makeRegion("End-X", "right", true);
        makeRegion("Side-YZ", "back", true, true);
        auto &s = WorkbenchProbe::study(window);
        for (double h : {20., 10.}) {
            auto grid = cae::blockMesh({}, h);
            auto a = cae::resolveRegion(grid, s, s.regions.last());
            check(a.faces.size() == (h == 20 ? 25 : 80) && a.nodes.size() == (h == 20 ? 36 : 99), "Side-YZ faces or nodes");
            std::cout << "Side-YZ " << h << " faces=" << a.faces.size() << " unique nodes=" << a.nodes.size() << std::endl;
        }
    };
    regionSeries();
    for (auto key : {"native.set.manager", "native.surface.manager"}) {
        dialogs.enqueue(cancelDialog);
        toolbox(key);
    }
    for (int i = 0; i < 5; ++i)
        run("part.undo");
    check(WorkbenchProbe::study(window).regions.empty(), "undo regions");
    run("part.iso");
    configure(false);
    auto componentBC = [&](QString name, QString direction, int dof, bool cancel) {
        selectModule(MainWindow::Load);
        acceptDialog({}, [&](QDialog *d) {
            find<QLineEdit>(*d, "ConditionName")->setText(name);
            find<QComboBox>(*d, "ConditionStep")->setCurrentIndex(0);
        });
        menuRun("native.displacement");
        run("part." + direction);
        click(Qt::LeftButton, viewport->rect().center());
        auto fill = [&](QDialog *d) {
            auto u = find<QLineEdit>(*d, "U" + QString::number(dof));
            check(u->text().isEmpty(), "blank component");
            u->setText("0");
        };
        if (cancel)
            dialogs.enqueue([&](QDialog *d) {
                fill(d);
                d->reject();
            });
        else
            acceptDialog({}, fill);
        click(Qt::MiddleButton, viewport->rect().center());
    };
    componentBC("支承分量取消", "front", 2, true);
    check(WorkbenchProbe::study(window).conditions.size() == 2, "BC cancel");
    componentBC(QString("支承分量 Y") + QString("长中文名称").repeated(10), "front", 2, false);
    componentBC("支承分量 Z", "bottom", 3, false);
    auto &bc = WorkbenchProbe::study(window).conditions;
    check(bc.size() == 4 && bc.last().initial && !bc.last().u[0] && !bc.last().u[1] && bc.last().u[2] == 0., "initial component");
    dialogs.enqueue([&](QDialog *d) {
        auto table = find<QTableWidget>(*d, "ConditionTable");
        check(table->rowCount() == 4 && table->item(2, 0)->toolTip().size() > 45, "manager names");
        check(table->item(2, 3)->text().contains("Initial") && table->item(2, 3)->text().contains("Static-1"), "step inheritance");
        table->selectRow(2);
        check(d->width() < 920 && d->grab().save(output.filePath("BCManager.png")), "BC manager");
        d->reject();
    });
    menuRun("native.fixed.manager");
    run("part.undo");
    run("part.undo");
    run("part.iso");
    std::cout << "Initial blank/zero/cancel and independent BCs passed" << std::endl;
    auto createJob = [&] {
        selectModule(MainWindow::Job);
        acceptDialog();
        menuRun("native.createJob");
        check(!WorkbenchProbe::running(window) && !resultsAction->isEnabled(), "Job creation solved");
    };
    createJob();
    auto queryCsv = [&](QString label, QString region) {
        auto path = output.absoluteFilePath(label + ".csv");
        dialogs.enqueue([&](QDialog *d) {
            check(d->objectName() == "RegionQuery", "expected query dialog");
            if (!region.isEmpty()) {
                auto r = find<QComboBox>(*d, "Region");
                int index = r->findText(region, Qt::MatchStartsWith);
                check(index > 0, "report region");
                r->setCurrentIndex(index);
            }
            check(d->grab().save(output.filePath(label + "Query.png")), "query capture");
            acceptDialog(path);
            find<QPushButton>(*d, "ExportCsv")->click();
            d->reject();
        });
        if (label == "DSwitch")
            toolbox("native.query");
        else
            menuRun("native.query");
        QFile f(path);
        check(f.open(QIODevice::ReadOnly), "CSV creation");
        return f.readAll();
    };
    auto solveNative = [&](QString label) {
        selectModule(MainWindow::Job);
        snapshot(label + "Job");
        if (label == "C" || label == "D") {
            menuRun("native.dataCheck");
            check(!missing->count() && !WorkbenchProbe::running(window) && !resultsAction->isEnabled(), "data check solved");
            check(jobs->grab().save(output.filePath(label + "DataCheck.png")), "check capture");
            jobs->hide();
        }
        menuRun("native.submit");
        auto *action = find<QAction>(window, "showResults");
        if (!WorkbenchProbe::running(window) && !action->isEnabled())
            std::cerr << log->toPlainText().right(700).toStdString() << std::endl;
        if (!action->isEnabled()) {
            QEventLoop loop;
            QObject::connect(action, &QAction::enabledChanged, &loop, &QEventLoop::quit);
            QTimer::singleShot(15000, &loop, &QEventLoop::quit);
            loop.exec();
        }
        app.processEvents();
        check(action->isEnabled() && find<QComboBox>(window, "ModuleSelector")->currentData() == int(MainWindow::Job),
              qPrintable("Job not ready or left module: " + log->toPlainText().right(700)));
        if (label == "B") {
            audit("Job");
            run("native.monitor");
            auto *dlg = find<QDialog>(window, "JobManager");
            check(find<QLabel>(*dlg, "JobTrace")->text().contains("relative="), "No monitor residual");
            if (argc > 1)
                check(dlg->grab().save(output.filePath("JobMonitor.png")), "Monitor capture");
            dlg->hide();
        }
        if (label == "B" || label == "C" || label == "D")
            toolbox("native.results");
        else
            run("native.results");
        check(action->isEnabled() && find<QComboBox>(window, "ModuleSelector")->currentData().toInt() == MainWindow::Visualization,
              qPrintable(log->toPlainText()));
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
        if (label == "BReopen") {
            audit("results");
            auto *tabs = find<QTabWidget>(window, "DatabaseTabs");
            auto *prior = tree->currentItem();
            tabs->setCurrentIndex(0);
            tabs->setCurrentIndex(1);
            check(tree->currentItem() == prior, "Model tree selection lost on tab switch");
            auto *variable = find<QComboBox>(window, "ResultVariable");
            auto *componentPicker = find<QComboBox>(window, "ResultComponent");
            auto views = WorkbenchProbe::ordered(window);
            check(views.size() == 2, "Dual views");
            auto activate = [&](int i) {
                auto *mesh = views[i];
                QPointF at(4, 4);
                for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                    QMouseEvent event(type, at, mesh->mapToGlobal(at), Qt::LeftButton,
                                      type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
                    QApplication::sendEvent(mesh, &event);
                }
                app.processEvents();
            };
            activate(0);
            emit variable->activated(variable->findData("U"));
            emit componentPicker->activated(componentPicker->findText("U1"));
            activate(1);
            emit variable->activated(variable->findData("S"));
            emit componentPicker->activated(componentPicker->findText("S11"));
            run("view.link");
            run("view.rotate");
            auto camera = [&](int i) { return views[i]->renderWindow()->GetRenderers()->GetFirstRenderer()->GetActiveCamera(); };
            for (int axis = 0; axis < 3; ++axis)
                check(std::abs(camera(0)->GetPosition()[axis] - camera(1)->GetPosition()[axis]) < 1e-8, "Camera link");
            run("part.iso");
            activate(0);
            check(componentPicker->currentText() == "U1", "Active left variable lost");
            activate(1);
            check(componentPicker->currentText() == "S11", "Active right variable lost");
            snapshot("Dual");
            run("view.section");
            snapshot("Section");
            run("view.section");
            WorkbenchProbe::closeActive(window);
            QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            check(WorkbenchProbe::ordered(window).size() == 1 && componentPicker->currentText() == "U1" &&
                      !find<QAction>(window, "view.link")->isEnabled(),
                  "Close viewport");
            run("addViewport");
            check(WorkbenchProbe::ordered(window).size() == 2 && componentPicker->currentText() == "U1",
                  "Recreated view lost contour");
            std::cout << "active viewport close and recreate passed" << std::endl;
        }
        check(log->toPlainText().contains("Native CSR PCG iterations="), "Missing backend log");
        std::cout << label.toStdString() << " "
                  << log->toPlainText().section("Native CSR PCG iterations=", -1).section('\n', 0, 0).toStdString() << std::endl;
    };
    auto mesh = [&](double h, double chord = .2) {
        selectModule(MainWindow::Mesh);
        acceptDialog({}, [h, chord](QDialog *d) {
            find<QDoubleSpinBox>(*d, "SeedSize")->setValue(h);
            find<QDoubleSpinBox>(*d, "SeedChord")->setValue(chord);
        });
        menuRun("native.mesh");
        check(viewport->isVisible() && !find<QAction>(window, "solveInput")->isEnabled(), "Seed generated mesh");
        snapshot(h == 8 && QFile::exists(output.filePath("Seed8.png")) ? "Seed8Modified" : "Seed" + QString::number(h));
        toolbox("native.generate");
        check(!viewport->isVisible(), "Mesh not generated");
        run("native.verify");
        check(!find<QAction>(window, "showResults")->isEnabled(), "stale native results");
    };
    mesh(20);
    selectModule(MainWindow::Job);
    auto *submitAction = find<QAction>(window, "native.submit");
    submitAction->trigger();
    check(WorkbenchProbe::running(window) && !submitAction->isEnabled(), "Duplicate submission possible");
    auto countBefore = WorkbenchProbe::starts(window);
    submitAction->trigger();
    find<QAction>(window, "native.monitor")->trigger();
    check(jobs->isVisible(), "running monitor");
    jobs->close();
    check(!window.close() && window.isVisible() && WorkbenchProbe::starts(window) == countBefore,
          "close or double-submit during solve");
    std::cout << "running close rejected, monitor closed, no duplicate worker" << std::endl;
    WorkbenchProbe::expire(window);
    {
        QEventLoop wait;
        QObject::connect(submitAction, &QAction::enabledChanged, &wait, &QEventLoop::quit);
        QTimer::singleShot(10000, &wait, &QEventLoop::quit);
        wait.exec();
    }
    check(!resultsAction->isEnabled() && log->toPlainText().contains(QStringLiteral("已丢弃过期作业")), "Stale job accepted");
    std::cout << "stale callback rejected" << std::endl;
    solveNative("A20");
    mesh(10);
    solveNative("A10");
    run("result.deformed");
    run("result.legend");
    run("result.contour");
    run("result.contour");
    run("result.legend");
    run("result.undeformed");
    auto *meshView = find<MeshViewport>(window);
    const QPointF center(meshView->width() * .47, meshView->height() * .47);
    for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent event(type, center, meshView->mapToGlobal(center), Qt::LeftButton,
                          type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(meshView, &event);
    }
    check(log->toPlainText().contains(QStringLiteral("· 节点 [")), "Native mesh picking failed");
    run("pick.node");
    bool picked = false;
    auto pickedConnection = QObject::connect(meshView, &MeshViewport::nodePicked, [&](MeshId id) { picked = id > 0; });
    for (int x = -40; x <= 40 && !picked; x += 4) {
        auto pt = center + QPointF(x, x * .5);
        mouse(meshView, QEvent::MouseButtonPress, pt);
        mouse(meshView, QEvent::MouseButtonRelease, pt);
    }
    QObject::disconnect(pickedConnection);
    check(picked, "Node pick did not produce model ID");
    run("pick.element");
    std::cout << "model node and cell ID picks passed" << std::endl;
    auto saveStudy = [&](QString label) {
        if (QStringList{"A", "B", "C", "D"}.contains(label)) {
            auto deck = output.filePath(label + ".inp");
            auto before = modules->currentData();
            acceptDialog(deck);
            if (label == "C" || label == "D") {
                selectModule(MainWindow::Job);
                menuRun("native.writeInput");
                check(modules->currentData() == MainWindow::Job, "write changed module");
                toolbox("native.results");
            } else
                run("native.writeInput");
            check(modules->currentData() == before && resultsAction->isEnabled() && QFileInfo::exists(deck),
                  "write input changed current solution");
            auto back = AbaqusInpReader{}.read(QFileInfo(deck).filesystemAbsoluteFilePath());
            check(back.success(), back.error.c_str());
            auto target = output.absoluteFilePath(label + "-export.results");
            QProcess cli;
            cli.start(QCoreApplication::applicationDirPath() + "/cae-solve.exe",
                      {QFileInfo(deck).absoluteFilePath(), target, "native", "reduction"});
            check(cli.waitForFinished(60000) && cli.exitStatus() == QProcess::NormalExit && cli.exitCode() == 0, "GUI export CLI");
            auto console = cli.readAllStandardOutput();
            bool parsed = false;
            auto rho = console.mid(console.indexOf("relative=") + 9).trimmed().toDouble(&parsed);
            check(parsed && rho >= 0 && rho < 1e-9 && console.contains("Native CSR PCG"), "GUI export backend/residual");
            QString error;
            auto hash = DisplacementResultIO::fingerprint(deck, error);
            auto result = StepResultIO::load(target, back.model.mesh, hash, error);
            check(result.size() == 1 && result.front().frames.size() == 1, qPrintable(error));
            std::cout << "GUI export " << label.toStdString() << " " << console.toStdString() << std::flush;
            compareFrames(back.model, WorkbenchProbe::frame(window), result.front().frames.front());
            if (label == "C" || label == "D")
                verifyCD(back.model, result.front(), label == "D", false);
        }
        const auto path = tmp.filePath(label + ".caeproj");
        acceptDialog(path);
        menuRun("project.as");
        check(QFileInfo::exists(path), "Project save");
        if (argc > 1) {
            auto saved = NativeProject::load(path);
            auto result = saved.result["file"].toString();
            if (!result.isEmpty())
                check(QFile::copy(tmp.filePath(result), output.filePath(result)), "copy companion result");
            QFile source(path);
            check(source.open(QIODevice::ReadOnly), "Reading example");
            QFile out(output.filePath(label + ".caeproj"));
            check(out.open(QIODevice::WriteOnly) && out.write(source.readAll()) == source.size(), "Saving example");
        }
        return path;
    };
    auto reopen = [&](QString path) {
        acceptDialog(path);
        menuRun("project.open");
        bool valid = !NativeProject::load(path).result.isEmpty();
        check(resultsAction->isEnabled() == valid && find<QAction>(window, "solveInput")->isEnabled(), "result availability mismatch");
        if (valid) {
            selectModule(MainWindow::Job);
            toolbox("native.results");
            check(find<QLabel>(window, "ResultSource")->toolTip().contains("已恢复"), "restored source label");
            check(modules->currentData() == MainWindow::Visualization, "direct results");
            snapshot(QFileInfo(path).baseName() + "Restored");
        }
    };
    const auto a = saveStudy("A");
    menuRun("project.save");
    reopen(a);
    solveNative("AReopen");
    selectModule(MainWindow::Load);
    drive(true, 1, true);
    selectModule(MainWindow::Job);
    check(!resultsAction->isEnabled() && !node("loads.1")->isHidden() && node("bcs.2")->isHidden(),
          "Pressure must replace displacement and invalidate result");
    solveNative("hexPressure");
    model->setCurrentIndex(model->findData("model.native"));
    emit model->activated(model->currentIndex());
    acceptDialog(tmp.filePath("block.cspart"));
    run("part.save");
    check(window.windowTitle().endsWith("*"), "Part save cleared project dirty flag");
    check(NativeProject::load(saveStudy("pressureBlock")).study.condition("pressure"),
          "Pressure conflict did not replace displacement");
    std::cout << "explicit replacement and separate dirty flags passed" << std::endl;
    menuRun("project.new");
    find<QToolButton>(window, "ClearMessages")->click();
    acceptDialog();
    acceptDialog();
    treeRun("parts");
    check(selector->count() == 1, "Duplicate part creation");
    acceptDialog();
    toolbox("part.hole");
    snapshot("BPart");
    selectModule(MainWindow::Load);
    acceptDialog();
    toolbox("native.surface");
    run("part.iso");
    auto wallPick = [&] {
        auto *combo = find<QComboBox>(window, "PickRoles");
        auto solid = find<PartModule>(window)->solid();
        auto center = viewport->rect().center();
        bool found = false;
        for (int y = -10; y <= 10 && !found; ++y)
            for (int x = -8; x <= 8 && !found; ++x) {
                QPointF at = center + QPoint(x * viewport->height() / 100, y * viewport->height() / 100);
                QMouseEvent event(QEvent::MouseMove, at, viewport->mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(viewport, &event);
                if (viewport->hoveredFace() >= 0 && solid->faces.at(viewport->hoveredFace()).region == 6) {
                    click(Qt::LeftButton, at);
                    found = true;
                }
            }
        check(found && combo->currentText() == "Hole", "OCCT hole pick");
        snapshot("HolePick");
        click(Qt::MiddleButton, center);
    };
    wallPick();
    selectModule(MainWindow::Part);
    auto &hs = WorkbenchProbe::study(window);
    auto holeId = hs.regions.last().id;
    dialogs.enqueue([](QDialog *d) { qobject_cast<QMessageBox *>(d)->button(QMessageBox::Yes)->click(); });
    run("part.remove");
    check(!hs.bound(hs.regions.last()), "deleted hole reference");
    run("part.undo");
    check(hs.bound(hs.regions.last()), "restored hole reference");
    run("part.redo");
    acceptDialog();
    toolbox("part.hole");
    check(!hs.bound(hs.regions.last()), "silently rebound hole");
    selectModule(MainWindow::Load);
    dialogs.enqueue([](QDialog *d) { d->done(2); });
    acceptDialog();
    toolbox("native.surface.manager");
    run("part.iso");
    wallPick();
    check(hs.bound(hs.regions.last()) && hs.regions.last().id == holeId, "manual region repair");
    std::cout << "Hole delete undo redo recreate reselect passed" << std::endl;
    for (int i = 0; i < 4; ++i)
        run("part.undo");
    tree->setCurrentItem(node("parts")->child(0));
    check(hs.regions.empty() && find<PartModule>(window)->parameters()->holes.size() == 1 && featureCount() == 2,
          "restore B features");
    run("part.iso");

    configure(true);
    check(!node("loads.1")->isHidden() && !node("bcs.1")->isHidden() && node("bcs.2")->isHidden(), "Load tree");
    for (auto id : {"native.fixed.manager", "native.pressure.manager"}) {
        dialogs.enqueue(cancelDialog);
        menuRun(id);
    }
    node("loads")->setExpanded(true);
    node("bcs")->setExpanded(true);
    tree->scrollToItem(node("bcs.1"));
    snapshot("BLoad");
    audit("Load");
    mesh(8);
    snapshot("BMesh");
    audit("Mesh");
    run("part.left");
    run("view.rotate");
    run("view.rotate");
    run("view.rotate");
    snapshot("FixedSymbols");
    run("part.iso");
    run("view.wave");
    run("view.wave");
    run("view.zoomOut");
    run("view.zoomIn");
    run("view.fit");
    for (auto id : {"native.controls", "native.element"}) {
        dialogs.enqueue([](QDialog *d) {
            check(qobject_cast<QMessageBox *>(d), "Expected locked mesh scheme");
            d->accept();
        });
        menuRun(id);
    }
    dialogs.enqueue([](QDialog *d) {
        auto *box = qobject_cast<QMessageBox *>(d);
        check(box, "Mesh deletion confirmation");
        box->button(QMessageBox::No)->click();
    });
    menuRun("native.deleteMesh");
    createJob();
    dialogs.enqueue(cancelDialog);
    menuRun("native.backend");
    menuRun("native.jobs");
    check(jobs->isVisible(), "Missing job manager");
    jobs->hide();
    solveNative("B");
    std::cout << "B UI tree/menu/toolbox/viewport/prompt/results passed" << std::endl;
    auto bCsv = queryCsv("B", "Surface-");
    const auto b = saveStudy("B");
    check(WorkbenchProbe::history(window), "rename/undo/redo savepoint");
    std::cout << "unused region rename undo twice redo twice retained result" << std::endl;
    auto document = NativeProject::load(b);
    for (int k = 0; k < 4; ++k) {
        auto intermediate = document;
        intermediate.section = k > 0;
        intermediate.assigned = k > 1;
        intermediate.instance = k > 2;
        intermediate.step = false;
        auto file = tmp.filePath("stage.caeproj");
        intermediate.study.regions.clear();
        intermediate.study.conditions.clear();
        intermediate.lastReport.clear();
        intermediate.meshed = false;
        intermediate.save(file);
        auto checkStage = NativeProject::load(file);
        acceptDialog(file);
        menuRun("project.open");
        selectModule(MainWindow::Job);
        run("native.submit");
        auto isMissing = [&](QString key) {
            for (int j = 0; j < missing->count(); ++j)
                if (missing->item(j)->data(Qt::UserRole) == key)
                    return true;
            return false;
        };
        check(!isMissing("materials") && isMissing("sections") == (k < 2) && isMissing("instances") == (k < 3) && isMissing("steps") &&
                  isMissing("grid") && !resultsAction->isEnabled(),
              "Partial project prerequisites");
        jobs->hide();
        if (k == 0) {
            selectModule(MainWindow::Property);
            dialogs.enqueue(cancelDialog);
            toolbox("native.section");
        }
        check(checkStage.material && checkStage.section == (k > 0) && checkStage.assigned == (k > 1) &&
                  checkStage.instance == (k > 2) && !checkStage.step,
              "Lost partial study");
    }
    if (argc > 3)
        for (QString name : {"A", "B"}) {
            auto old = NativeProject::load(QFileInfo(QString::fromLocal8Bit(argv[3])).dir().filePath(name + ".caeproj"));
            check(old.material && old.assigned && old.section && old.instance && old.step, "v1 migration failed");
        }
    std::cout << "4 partial projects and v1 migration passed" << std::endl;
    check(document.study.condition("pressure") && document.study.condition("pressure")->pressure == 1 &&
              document.study.elastic.poissonRatio == .3 && document.study.regions[0].roles[0] == "XMin" &&
              document.study.regions[1].roles[0] == "XMax" && document.study.seed == 8 && document.study.chord == .2 &&
              document.instance && document.step && document.section && document.part.holes.size() == 1 &&
              document.lastReport.contains("Native CSR PCG iterations="),
          "B settings not saved");
    reopen(b);
    check(queryCsv("BReload", "Surface-") == bCsv, "B query changed on restore");
    solveNative("BReopen");
    auto change = [&](int module, QString command, double value) {
        selectModule(module);
        acceptDialog({}, [value](QDialog *d) { find<QDoubleSpinBox>(*d)->setValue(value); });
        run(command);
        check(!find<QAction>(window, "native.results")->isEnabled(), "old result should be invalid");
    };
    for (auto id : {"native.property.manager", "native.section.manager", "native.assembly.manager", "native.step.manager"}) {
        auto *a = find<QAction>(window, id);
        selectModule(a->property("module").toInt());
        dialogs.enqueue(cancelDialog);
        menuRun(id);
    }
    selectModule(MainWindow::Property);
    acceptDialog({}, [](QDialog *d) { find<QLineEdit>(*d, "ObjectName")->setText(QStringLiteral("材料-一-长名称验证")); });
    menuRun("native.property");
    selectModule(MainWindow::Job);
    check(resultsAction->isEnabled(), "Rename invalidated result");
    std::cout << "managers and rename retained results" << std::endl;
    change(MainWindow::Property, "native.property", 200000);
    selectModule(MainWindow::Job);
    check(find<QAction>(window, "solveInput")->isEnabled(), "material invalidated mesh");
    solveNative("BMaterial");
    selectModule(MainWindow::Load);
    acceptDialog();
    node("loads")->setExpanded(true);
    treeRun("loads.1");
    dialogs.enqueue([](QDialog *d) { find<QPushButton>(*d, "condition.back")->click(); });
    find<QPushButton>(window, "pick.done")->click();
    run("part.front");
    click(Qt::LeftButton, viewport->rect().center());
    find<QPushButton>(window, "pick.cancel")->click();
    selectModule(MainWindow::Job);
    check(resultsAction->isEnabled(), "Cancelled edit lost results");
    drive(true, 2);
    solveNative("BPressure");
    check(log->toPlainText().contains("RF1 = 3000 N"), "Wrong pressure reaction");
    drive(true, -2);
    solveNative("BReverse");
    check(log->toPlainText().contains("RF1 = -3000 N"), "Wrong reverse pressure reaction");
    std::cout << "pressure +2 / -2 MPa -> RF1 +3000 / -3000 N" << std::endl;
    drive(true, 2);
    mesh(5, .08);
    check(log->toPlainText().contains("9576") && log->toPlainText().contains("140535.47"), "Fine plate mesh");
    snapshot("BFine");
    solveNative("BSeed");
    change(MainWindow::Part, "part.edit", 105);
    selectModule(MainWindow::Job);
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
    document.study.regions[0].roles[0] = "UnknownFace";
    document.save(bad);
    reopen(bad);
    run("native.submit");
    jobs->hide();
    check(log->toPlainText().contains(QStringLiteral("无法提交")) && !resultsAction->isEnabled(), "Missing region diagnostic");
    document.study.regions[0].roles[0] = "XMin";
    document.study.regions[1].roles[0] = "YMax";
    document.study.regions[1].surface = false;
    document.study.conditions[1].type = "displacement";
    document.study.conditions[1].u[0] = .1;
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
    check(!WorkbenchProbe::running(window) && missing->count() > 0, "conflict precheck");
    jobs->hide();
    drive(false, .1);
    solveNative("Repaired");
    saveStudy("Repaired");
    selectModule(MainWindow::Mesh);
    dialogs.enqueue([](QDialog *d) {
        auto *box = qobject_cast<QMessageBox *>(d);
        check(box, "Delete mesh confirmation");
        box->button(QMessageBox::Yes)->click();
    });
    menuRun("native.deleteMesh");
    check(viewport->isVisible() && !resultsAction->isEnabled() && !find<QAction>(window, "solveInput")->isEnabled(),
          "Mesh deletion retained stale results");
    toolbox("native.generate");
    check(!viewport->isVisible(), "Mesh regeneration failed");
    dialogs.enqueue([](QDialog *d) {
        auto *box = qobject_cast<QMessageBox *>(d);
        check(box, "Save prompt");
        box->button(QMessageBox::Discard)->click();
    });
    menuRun("project.new");
    useSelector = true;
    acceptDialog();
    acceptDialog();
    treeRun("parts");
    configure(true, false);
    regionSeries();
    auto applyCondition = [&](QString name, QString region, int component, double value, bool replace = false) {
        bool load = component == 0;
        selectModule(MainWindow::Load);
        acceptDialog({}, [&](QDialog *d) {
            find<QLineEdit>(*d, "ConditionName")->setText(name);
            auto r = find<QComboBox>(*d, "ConditionRegion");
            int index = r->findText(region + " · ", Qt::MatchStartsWith);
            check(index > 0, "named region not found");
            r->setCurrentIndex(index);
            if (!load)
                find<QComboBox>(*d, "ConditionStep")->setCurrentIndex(value == 0 ? 0 : 1);
        });
        menuRun(load ? "native.pressure" : "native.displacement");
        check(find<QPushButton>(window, "pick.done")->isEnabled(), "region not selected");
        acceptDialog({}, [&](QDialog *d) {
            if (load)
                find<QDoubleSpinBox>(*d)->setValue(value);
            else
                find<QLineEdit>(*d, "U" + QString::number(component))->setText(QString::number(value));
        });
        if (replace)
            dialogs.enqueue([](QDialog *d) {
                auto box = qobject_cast<QMessageBox *>(d);
                check(box && box->text().contains("P-X") && !box->text().contains("P-YZ"), "incorrect replacement scope");
                box->button(QMessageBox::Yes)->click();
            });
        QKeyEvent done(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(viewport, &done);
        check(dialogs.isEmpty(), "condition editor not accepted");
    };
    applyCondition("BC-X", "Set-X0", 1, 0);
    applyCondition("BC-Y", "Set-Y0", 2, 0);
    applyCondition("BC-Z", "Set-Z0", 3, 0);
    applyCondition("P-X", "End-X", 0, 1);
    applyCondition("P-YZ", "Side-YZ", 0, 2);
    run("part.iso");
    snapshot("CPressure");
    check(WorkbenchProbe::study(window).conditions.size() == 5, "C conditions");
    mesh(20);
    snapshot("CPressureDual");
    createJob();
    solveNative("C");
    WorkbenchProbe::verify(window, false);
    auto cCsv = queryCsv("C", "Side-YZ");
    queryCsv("CFull", {});
    const auto cPath = saveStudy("C");
    auto readOnlyCheck = [&](QString path) {
        QProcess proc;
        proc.start(QCoreApplication::applicationDirPath() + "/CAEStudio.exe", {"--check-recovery", path});
        check(proc.waitForFinished(60000) && proc.exitCode() == 0, "read-only process recovery failed");
    };
    readOnlyCheck(cPath);
    check(find<QLabel>(window, "ResultSource")->toolTip().contains("本次"), "current run label");
    selectModule(MainWindow::Load);
    node("bcs")->setExpanded(true);
    auto current = node("bcs.1");
    tree->setCurrentItem(current);
    tree->scrollToItem(current);
    app.processEvents();
    auto pos = tree->visualItemRect(current).intersected(tree->viewport()->rect()).center();
    check(tree->itemAt(pos) == current, "context target");
    acceptDialog({}, [](QDialog *d) { check(find<QLineEdit>(*d, "ConditionName")->text() == "BC-X", "wrong context edit"); });
    QTimer::singleShot(0, [&] {
        auto menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        if (!menu)
            for (auto widget : QApplication::topLevelWidgets())
                if (auto m = qobject_cast<QMenu *>(widget); m && m->isVisible())
                    menu = m;
        check(menu && menu->defaultAction() && menu->defaultAction()->text().contains("编辑"), "tree context edit");
        auto pt = menu->actionGeometry(menu->defaultAction()).center();
        mouse(menu, QEvent::MouseButtonPress, pt);
        mouse(menu, QEvent::MouseButtonRelease, pt);
    });
    QContextMenuEvent context(QContextMenuEvent::Mouse, pos, tree->viewport()->mapToGlobal(pos));
    QApplication::sendEvent(tree->viewport(), &context);
    check(dialogs.isEmpty() && find<QPushButton>(window, "pick.done")->isEnabled(), "tree context start pick");
    acceptDialog();
    find<QPushButton>(window, "pick.done")->click();
    check(WorkbenchProbe::clean(window) && WorkbenchProbe::study(window).conditions.first().name == "BC-X",
          "no-op changed condition order");
    tree->setCurrentItem(node("materials"));
    check(viewport->selectedFaces().empty(), "stale region highlight");
    std::cout << "tree context edit retained identity, order and savepoint" << std::endl;
    auto identity = WorkbenchProbe::meshIdentity(window);
    auto sideId = WorkbenchProbe::study(window).conditions.last().id;
    makeRegion("Set-X1", "right");
    selectModule(MainWindow::Job);
    check(resultsAction->isEnabled() && find<QAction>(window, "native.results")->isEnabled(), "unused region invalidated C");
    applyCondition("BC-Drive", "Set-X1", 1, .01, true);
    selectModule(MainWindow::Job);
    check(!resultsAction->isEnabled() && !find<QAction>(window, "native.results")->isEnabled() &&
              identity == WorkbenchProbe::meshIdentity(window) && WorkbenchProbe::study(window).byId(sideId),
          "D replacement / mesh");
    solveNative("D");
    WorkbenchProbe::verify(window, true);
    auto dCsv = queryCsv("D", "Set-X1");
    queryCsv("DFull", {});
    const auto dPath = saveStudy("D");
    readOnlyCheck(dPath);
    reopen(cPath);
    WorkbenchProbe::verify(window, false);
    check(queryCsv("CRestored", "Side-YZ") == cCsv, "C restore query");
    reopen(dPath);
    WorkbenchProbe::verify(window, true);
    check(queryCsv("DRead", "Set-X1") == dCsv, "D query on restore");
    auto other = 1 - WorkbenchProbe::active(window);
    auto view = WorkbenchProbe::ordered(window).at(other);
    QPointF point(4, 4);
    for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent e(type, point, view->mapToGlobal(point), Qt::LeftButton,
                      type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(view, &e);
    }
    app.processEvents();
    check(WorkbenchProbe::active(window) == other && queryCsv("DSwitch", "Set-X1") == dCsv, "D query switched view");
    run("result.deformed");
    check(WorkbenchProbe::scale(window, 42.5), "D change deformation scale");
    check(queryCsv("DRestored", "Set-X1") == dCsv, "D query after display change");
    const auto missingDir = tmp.filePath("丢失副本");
    check(QDir().mkpath(missingDir), "create isolated folder");
    const auto copy = missingDir + "/D.caeproj";
    check(QFile::copy(dPath, copy), "copy failed");
    auto starts = WorkbenchProbe::starts(window);
    for (bool broken : {false, true}) {
        if (broken) {
            QFile f(missingDir + "/" + NativeProject::load(dPath).result["file"].toString());
            check(f.open(QIODevice::NewOnly | QIODevice::WriteOnly) && f.write("damaged") == 7, "bad file fixture");
        }
        acceptDialog(copy);
        menuRun("project.open");
        selectModule(MainWindow::Job);
        menuRun("native.monitor");
        check(!resultsAction->isEnabled() && !find<QAction>(window, "native.results")->isEnabled() && submitAction->isEnabled() &&
                  WorkbenchProbe::starts(window) == starts &&
                  find<QLabel>(*jobs, "JobSummary")->text().contains(broken ? "损坏" : "缺失"),
              "damaged result not isolated");
        check(jobs->grab().save(output.filePath(broken ? "DamagedResult.png" : "MissingResult.png")), "recovery capture");
        jobs->hide();
    }
    solveNative("DRecomputed");
    WorkbenchProbe::verify(window, true);
    check(WorkbenchProbe::starts(window) == starts + 1, "recompute count");
    dialogs.enqueue([](QDialog *d) {
        auto m = qobject_cast<QMessageBox *>(d);
        check(m && m->text().contains("结果"), "save results protection");
        m->button(QMessageBox::Cancel)->click();
    });
    check(!window.close() && window.isVisible() && !WorkbenchProbe::clean(window), "cancel close discarded result");
    // The test directory has one INP and a result from the earlier independent GUI solve.
    if (argc > 2) {
        acceptDialog();
        acceptDialog(tmp.path());
        dialogs.enqueue([](QDialog *d) {
            auto msg = qobject_cast<QMessageBox *>(d);
            check(msg && msg->text().contains("结果"), "switch source lacked result confirmation");
            msg->button(QMessageBox::Cancel)->click();
        });
        run("openInput");
        check(!WorkbenchProbe::clean(window) && find<QLabel>(window, "ResultSource")->toolTip().contains("本次"),
              "source switch cancel");
        WorkbenchProbe::verify(window, true);
    }
    saveStudy("Recomputed");
    selectModule(MainWindow::Job);
    check(WorkbenchProbe::failedRetry(window), "failed retry discarded last success");
    menuRun("native.monitor");
    check(jobs->grab().save(output.filePath("FailedRetryProbe.png")), "failure capture");
    jobs->hide();
    toolbox("native.results");
    WorkbenchProbe::verify(window, true);
    std::cout << "controlled failure outcome retained successful run" << std::endl;
    if (argc > 2) {
        acceptDialog();
        acceptDialog(tmp.path());
        run("openInput");
        run("showResults");
        check(find<QLabel>(window, "ResultSource")->toolTip() == "INP · job1.results" &&
                  !find<QAction>(window, "native.results")->isEnabled(),
              "mixed source");
        snapshot("SwitchedINP");
        reopen(dPath);
        WorkbenchProbe::verify(window, true);
        std::cout << "source switch cancel and native to INP to restored D passed" << std::endl;
    }
    std::cout << "damaged / missing result downgraded, recompute and cancel close passed" << std::endl;
    std::cout << "C to D native GUI same mesh validated" << std::endl;
    run("app.exit");
    check(!window.isVisible() && dialogs.isEmpty(), "Incomplete exit");
    QFile coverage(output.filePath("coverage.tsv"));
    check(coverage.open(QIODevice::WriteOnly | QIODevice::Text), "Coverage report");
    QTextStream tab(&coverage);
    tab << "action\tstatus\ttriggered\n";
    auto keys = listed.values();
    keys.sort();
    int tested = 0, blocked = 0;
    for (auto id : keys) {
        bool reserved = id.startsWith("reserved.");
        const auto count = invoked.value(id);
        tab << id << "\t" << (reserved ? "reserved" : count ? "executed" : "not run") << "\t" << count << '\n';
        if (reserved)
            ++blocked;
        else if (count)
            ++tested;
        else
            std::cerr << "untested " << id.toStdString() << std::endl;
    }
    tab.flush();
    std::cout << "command coverage " << tested << " active / " << blocked << " reserved" << std::endl;
    if (argc > 2)
        check(tested > 0 && tested + blocked == listed.size(), "Uncovered actions");
    std::cout << "Workbench smoke test passed" << std::endl;
    return 0;
}
