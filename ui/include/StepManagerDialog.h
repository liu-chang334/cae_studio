#pragma once

#include "AbaqusInpReader.h"

#include <QDialog>

class QTableWidget;
class QTabWidget;
class ConditionTableModel;

class StepManagerDialog : public QDialog {
    Q_OBJECT

public:
    static constexpr int SourceRowRole = Qt::UserRole;
    StepManagerDialog(const FEModel &model, const std::vector<AbaqusStepInfo> &info, int currentStep,
                      QWidget *parent = nullptr);

signals:
    void stepSelected(int index);

private:
    void showStep(int index);

    const FEModel &model_;
    const std::vector<AbaqusStepInfo> &info_;
    QDialog *details_;
    QTableWidget *settings_;
    QTableWidget *output_;
    QTabWidget *tabs_;
    ConditionTableModel *loads_;
    ConditionTableModel *boundaries_;
};
