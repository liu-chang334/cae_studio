#include "MainWindow.h"
#include "PartModule.h"
#include <QDialog>
#include <QLabel>
#include <QListWidget>
#include <QProgressBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

cae::NativeInput MainWindow::nativeInput() const {
    return cae::prepareInput(project_, parts_->parameters(), native_ ? &*native_ : nullptr);
}
void MainWindow::showJobs(bool monitor) {
    if (!jobs_) {
        jobs_ = new QDialog(this);
        jobs_->setObjectName("JobManager");
        jobs_->setMinimumWidth(555);
        auto *layout = new QVBoxLayout(jobs_);
        auto *summary = new QLabel;
        summary->setObjectName("JobSummary");
        summary->setTextFormat(Qt::PlainText);
        summary->setWordWrap(true);
        summary->setStyleSheet("font-weight:bold;color:#174466;padding:8px;background:#ebf2f8");
        layout->addWidget(summary);
        auto *progress = new QProgressBar;
        progress->setRange(0, 0);
        layout->addWidget(progress);
        auto *list = new QListWidget;
        list->setStyleSheet("QAbstractItemView {selection-background-color:#cce3fa;selection-color:#123f6b;}"
                            "QAbstractItemView::item:selected {background:#cce3fa;color:#123f6b;}");
        list->setToolTip(tr("双击定位到对应模块和对象"));
        layout->addWidget(list);
        connect(list, &QListWidget::itemActivated, this, [this](auto *item) {
            auto key = item->data(Qt::UserRole).toString();
            auto *node = nodes_.value(key);
            if (!node)
                for (QTreeWidgetItemIterator it(modelTree_); *it; ++it)
                    if (!(*it)->isHidden() && (*it)->data(0, Qt::UserRole + 6) == key) {
                        node = *it;
                        break;
                    }
            if (key == "grid" && nodes_["parts"]->childCount() == 1) {
                auto *part = nodes_["parts"]->child(0);
                for (int i = 0; i < part->childCount(); ++i)
                    if (part->child(i)->data(0, Qt::UserRole + 4) == "grid")
                        node = part->child(i);
            }
            int id = key == "grid" ? Mesh : key == "parts" || !node ? Part : node->data(0, Qt::UserRole + 2).toInt();
            jobs_->hide();
            selectModule(id);
            if (node) {
                modelTree_->setCurrentItem(node);
                modelTree_->scrollToItem(node);
            }
        });
        auto *trace = new QLabel;
        trace->setObjectName("JobTrace");
        trace->setWordWrap(true);
        trace->setTextFormat(Qt::PlainText);
        trace->setTextInteractionFlags(Qt::TextSelectableByMouse);
        trace->setStyleSheet("background:white;border:1px solid #c4cfd8;padding:12px;");
        layout->addWidget(trace, 1);
        auto *row = new QHBoxLayout;
        for (auto key : {"createJob", "backend", "dataCheck", "writeInput", "submit", "monitor", "results"}) {
            auto *b = new QToolButton;
            b->setToolButtonStyle(Qt::ToolButtonTextOnly);
            b->setDefaultAction(commands_[key]);
            row->addWidget(b);
        }
        layout->addLayout(row);
    }
    jobs_->setWindowTitle(monitor ? tr("作业监视器") : tr("作业管理器"));
    jobs_->show();
    syncJobs();
    jobs_->adjustSize();
    jobs_->show();
    jobs_->raise();
}
void MainWindow::syncJobs() {
    if (!jobs_ || !jobs_->isVisible())
        return;
    auto *list = jobs_->findChild<QListWidget *>();
    list->clear();
    auto input = nativeInput();
    for (auto &issue : input.issues) {
        auto *line = new QListWidgetItem(issue.second, list);
        line->setData(Qt::UserRole, issue.first);
        line->setToolTip(issue.second);
    }
    list->setVisible(list->count() > 0);

    jobs_->findChild<QLabel *>("JobSummary")
        ->setText((project_.jobName.isEmpty() ? tr("尚未创建") : project_.jobName) + "   /   Model-1   /   " + project_.backend +
                  "   /   " + (solving_ ? tr("运行中") : jobStatus_) + (solving_ ? QString{} : "\n" + input.description()));
    jobs_->findChild<QProgressBar *>()->setVisible(solving_);
    jobs_->findChild<QLabel *>("JobTrace")->setText(runLog_.isEmpty() ? tr("尚无提交记录。双击缺失项定位。") : runLog_);
}
