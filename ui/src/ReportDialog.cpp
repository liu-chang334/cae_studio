#include "MainWindow.h"
#include "RegionReport.h"
#include <QComboBox>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTableWidget>
#include <QToolButton>

void MainWindow::queryRegion(QString region) {
    if (!selectedFrame() || workspace_ != Workspace::Postprocess) {
        appendLog(tr("请先打开有效结果并选择帧。"));
        return;
    }
    playFramesButton_->setChecked(false);
    QDialog dlg(this);
    dlg.setObjectName("RegionQuery");
    dlg.setWindowTitle(tr("区域查询与平衡 · 全局 XYZ"));
    dlg.resize(qMin(1040, width() - 40), qMin(630, height() - 40));
    auto layout = new QGridLayout(&dlg);
    auto combo = [&](QString label, QString key, int column, int row = 0) {
        layout->addWidget(new QLabel(label), row, column);
        auto c = new QComboBox;
        c->setObjectName(key);
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->setMinimumContentsLength(8);
        layout->addWidget(c, row, column + 1);
        return c;
    };
    auto source = combo(tr("来源"), "Source", 0);
    QString label = native_ ? project_.jobName + " / " + successful_.id : QFileInfo(inputFilePath_).fileName();
    source->addItem(label);
    source->setToolTip(label);
    auto step = combo(tr("步"), "Step", 2);
    for (auto &r : resultSteps_)
        step->addItem(QString::fromStdString(r.name));
    step->setCurrentIndex(stepCombo_->currentIndex());
    auto frame = new QSpinBox;
    frame->setObjectName("Frame");
    layout->addWidget(new QLabel(tr("帧")), 0, 4);
    layout->addWidget(frame, 0, 5);
    auto bounds = [&] { frame->setRange(1, qMax(1, int(resultSteps_.at(step->currentIndex()).frames.size()))); };
    bounds();
    frame->setValue(frameSlider_->value() + 1);
    auto zones = combo(tr("区域"), "Region", 0, 1);
    zones->addItem(tr("全模型"));
    if (native_)
        for (auto &r : project_.study.regions)
            zones->addItem(r.name + (r.surface ? tr(" · 表面") : tr(" · 集合")), r.id);
    else {
        for (auto &it : currentModel_.mesh.nodeSets)
            zones->addItem(QString::fromStdString(it.first), "N:" + QString::fromStdString(it.first));
        for (auto &it : currentModel_.surfaces)
            zones->addItem(QString::fromStdString(it.first), "S:" + QString::fromStdString(it.first));
    }
    zones->setCurrentIndex(qMax(0, zones->findData(region)));
    auto vars = combo(tr("变量"), "Variable", 2, 1);
    vars->addItem(tr("全部"));
    for (QString v : {"U", "RF", "F", "S", "E"})
        vars->addItem(v == "F" ? tr("压力 / 平衡") : v, v);
    auto exportCsv = new QPushButton(tr("导出 CSV…"));
    exportCsv->setObjectName("ExportCsv");
    layout->addWidget(exportCsv, 1, 4, 1, 2);
    auto table = new QTableWidget;
    table->setStyleSheet("QAbstractItemView {selection-background-color:#cce3fa;selection-color:#123f6b;}"
                         "QAbstractItemView::item:selected {background:#cce3fa;color:#123f6b;}");
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    layout->addWidget(table, 2, 0, 1, 6);
    auto note = new QLabel;
    note->setWordWrap(true);
    layout->addWidget(note, 3, 0, 1, 6);
    layout->addWidget(new QLabel(native_ ? tr("未变形坐标 · 正压向内 · 反力按实际约束自由度去重。区域可共享节点，跨区合计请选全模型。")
                                         : tr("INP 使用模型单位。约束及载荷平衡仅对原生静力开放。")),
                      4, 0, 1, 6);
    for (int c : {1, 3, 5})
        layout->setColumnStretch(c, 1);
    auto update = [&](QString path = {}) {
        try {
            auto report = cae::regionReport({currentModel_, resultSteps_.at(step->currentIndex()), frame->value() - 1, label,
                                             zones->currentData().toString(), vars->currentData().toString(),
                                             native_ ? &project_.study : nullptr, native_ ? &*native_ : nullptr},
                                            path);
            table->setUpdatesEnabled(false);
            table->clear();
            table->setColumnCount(report.header.size());
            table->setHorizontalHeaderLabels(report.header);
            table->setRowCount(int(report.rows.size()));
            for (int i = 0; i < report.rows.size(); ++i)
                for (int j = 0; j < report.header.size(); ++j) {
                    auto cell = new QTableWidgetItem(report.rows[i][j]);
                    cell->setToolTip(cell->text());
                    table->setItem(i, j, cell);
                }
            table->resizeColumnsToContents();
            table->setColumnWidth(0, 115);
            for (int j : {1, 3})
                table->setColumnWidth(j, qMin(145, table->columnWidth(j)));
            table->scrollToTop();
            table->setUpdatesEnabled(true);
            note->setText(path.isEmpty()
                              ? tr("显示前 %1 行，共 %2 行。CSV 包含所选变量的全部记录。").arg(report.rows.size()).arg(report.count)
                              : tr("已导出 %1 行 · ").arg(report.count) + path);
            exportCsv->setEnabled(true);
        } catch (const std::exception &e) {
            note->setText(QString::fromUtf8(e.what()));
            if (path.isEmpty()) {
                table->setRowCount(0);
                exportCsv->setEnabled(false);
            }
        }
    };
    for (auto c : {zones, vars})
        connect(c, &QComboBox::currentIndexChanged, &dlg, [&] { update(); });
    connect(step, &QComboBox::currentIndexChanged, &dlg, [&] {
        QSignalBlocker block(frame);
        bounds();
        update();
    });
    connect(frame, &QSpinBox::valueChanged, &dlg, [&] { update(); });
    connect(exportCsv, &QPushButton::clicked, &dlg, [&] {
        auto path = QFileDialog::getSaveFileName(&dlg, tr("导出区域查询"), browserPath_ + "/Report.csv", "CSV (*.csv)", nullptr,
                                                 QFileDialog::DontConfirmOverwrite);
        if (!path.isEmpty())
            update(path.endsWith(".csv", Qt::CaseInsensitive) ? path : path + ".csv");
    });
    update();
    dlg.exec();
}
