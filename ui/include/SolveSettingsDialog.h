#pragma once

#include <QDialog>
#include <string>
#include <vector>

class QComboBox;
class QFormLayout;

class SolveSettingsDialog : public QDialog {
public:
    enum class SolverChoice { EigenSparse, Pardiso, NativeSparse, Dense };

    explicit SolveSettingsDialog(const std::vector<std::string> &warnings, QWidget *parent = nullptr);
    void addStaticOptions(bool plastic, bool pardisoAvailable, bool preferPardiso);
    void setMethodLabel(const QString &method);
    bool usePenalty() const;
    SolverChoice solverChoice() const;
    QString staticMethodLabel() const;

private:
    QFormLayout *options_;
    QComboBox *methods_ = nullptr;
    QComboBox *solvers_ = nullptr;
};
