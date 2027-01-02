#pragma once

#include "Part.h"
#include <QUndoStack>
#include <QUuid>
#include <QWidget>
#include <functional>
#include <memory>

class PartViewport;
class QComboBox;
class QTreeWidgetItem;
class QLabel;
class QMenu;
class QToolBar;
class QActionGroup;

class PartModule : public QWidget {
    Q_OBJECT
public:
    explicit PartModule(QWidget *parent);
    void createMenus(QMenu *file, QMenu *edit, QMenu *part, QMenu *shape, QMenu *view, QToolBar *bar);
    void setupTree(QTreeWidgetItem *root);
    void setActive(bool active);
    void restoreTreeSelection();
    void setupContext(QWidget *row);
    bool confirmClose();
    void newDocument() {
        if (confirmClose())
            reset({}, {});
    }
    bool dirty() const { return partState_ != savedPart_; }
    std::function<QString()> directory;
    std::function<bool()> projectOwnsChanges;
    std::function<bool()> confirmProject;
    void restoreProject(QString name, cad::Parameters p, std::shared_ptr<const cad::Solid> solid, QString owner, QString hole);
    QString ownerId() const { return parts_.front().owner; }
    QString holeId() const { return parts_.front().hole; }
    std::function<bool(QString)> allowRemoval;
    QString partName() const { return parts_.size() == 1 ? parts_.front().name : QString{}; }
    void markSaved() {
        savedPart_ = partState_;
        history_.setClean();
    }
    void pushEdit(QString label, std::function<void(bool)> apply);
    void enableHistory(bool enabled);
    const cad::Parameters *parameters() const { return parts_.size() == 1 ? &parts_.front().params : nullptr; }
    std::shared_ptr<const cad::Solid> solid() const { return parts_.size() == 1 ? parts_.front().solid : nullptr; }
    int selectedRegion() const { return selectedRegion_; }
    void fit();
    void activateTreeItem(QTreeWidgetItem *item, bool edit);
    void treeMenu(QTreeWidgetItem *item, const QPoint &global);
    QString title() const;
    QString prompt() const;

signals:
    void message(const QString &text);
    void changed();
    void openInp();
    void orientRequested(int direction);
    void documentReplaced();

private:
    struct Part {
        QString name;
        cad::Parameters params;
        std::shared_ptr<const cad::Solid> solid;
        QString owner = QUuid::createUuid().toString(QUuid::Id128), hole = QUuid::createUuid().toString(QUuid::Id128);
    };
    using Parts = QList<Part>;
    void editBase(int base);
    void editHole(int index);
    void editFeature();
    void removeFeature();
    void commit(Part part, bool append, int feature, const QString &operation);
    void apply(Parts parts, int index, int feature, const QString &operation);
    void display(int index, int feature = -1);
    void refreshTree();
    void updateTitle();
    void showProperties();
    bool save(bool choosePath);
    void open();
    void reset(Parts parts, const QString &path);

    int selectedRegion_ = -1;
    Parts parts_;
    int current_ = -1;
    int feature_ = -1;
    QString path_;
    quint64 partState_ = 0, savedPart_ = 0, serial_ = 0;
    QUndoStack history_;
    QTreeWidgetItem *root_ = nullptr;
    QActionGroup *commands_ = nullptr;
    QComboBox *selector_ = nullptr;
    PartViewport *view_;
    QLabel *caption_;
    QLabel *metrics_;
    QAction *create_;
    QAction *block_;
    QAction *cylinder_;
    QAction *sphere_;
    QAction *hole_;
    QAction *edit_;
    QAction *remove_;
    QAction *properties_;
    QAction *save_;
    QAction *load_;
    QAction *new_;
    QAction *undo_;
    QAction *redo_;
    QList<QAction *> directions_;
};
