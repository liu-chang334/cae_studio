#include "SolveSettingsDialog.h"
#include "MinimalUi.h"

#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

SolveSettingsDialog::SolveSettingsDialog(const std::vector<std::string> &warnings, QWidget *parent) : QDialog(parent) {
    setWindowTitle(tr("求解设置"));
    setWindowIcon(loadUiIcon(":/icons/solve.svg"));
    setMinimumWidth(380);
    setStyleSheet(QStringLiteral(R"(
        QDialog { background: #f5f9fa; }
        QLabel, QComboBox { color: #365561; }
        QPlainTextEdit { background: #fff9ef; color: #85511e; border: 1px solid #ebd6b9; }
        QComboBox { background: white; border: 1px solid #c6d9df; padding: 4px 8px; border-radius: 5px; }
        QComboBox QAbstractItemView { color: #365561; background: white;
            selection-color: #174f58; selection-background-color: #d6edee; }
        QPushButton { padding: 7px 18px; border: 1px solid #c9dade; border-radius: 6px;
            background: white; color: #365561; }
        QPushButton:hover { background: #e1eff1; }
        QPushButton#submit { color: white; background: #287880; border-color: #287880; }
        QPushButton#submit:hover { background: #20646b; }
        QPushButton:focus { border: 1px solid #1b4852; }
    )"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 18, 18, 16);
    layout->setSpacing(16);
    options_ = new QFormLayout;
    options_->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    options_->setVerticalSpacing(10);
    layout->addLayout(options_);

    if (!warnings.empty()) {
        auto *messages = new QPlainTextEdit;
        messages->setAccessibleName(tr("导入提示"));
        messages->setReadOnly(true);
        messages->setMaximumHeight(112);
        QStringList lines;
        for (const auto &warning : warnings)
            lines << QString::fromStdString(warning);
        messages->setPlainText(lines.join('\n'));
        layout->addWidget(messages);
    }
    auto *footer = new QHBoxLayout;
    footer->addStretch();
    auto *cancel = new QPushButton(tr("取消"));
    auto *submit = new QPushButton(tr("求解全部分析步"));
    submit->setObjectName("submit");
    for (auto *button : {cancel, submit}) {
        button->setAutoDefault(false);
        button->setCursor(Qt::PointingHandCursor);
        footer->addWidget(button);
    }
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(submit, &QPushButton::clicked, this, &QDialog::accept);
    layout->addLayout(footer);
}

void SolveSettingsDialog::setMethodLabel(const QString &method) {
    options_->addRow(tr("求解方法"), new QLabel(method));
}

void SolveSettingsDialog::addStaticOptions(bool plastic, bool pardisoAvailable, bool preferPardiso) {
    if (!plastic) {
        methods_ = new QComboBox(this);
        methods_->addItem(tr("约化法"), false);
        methods_->addItem(tr("乘大数法"), true);
        methods_->setAccessibleName(tr("静力约束处理"));
        options_->addRow(methods_->accessibleName(), methods_);
    }
    solvers_ = new QComboBox(this);
    solvers_->setAccessibleName(tr("静力矩阵求解器"));
    solvers_->addItem(tr("稀疏矩阵 · Eigen Cholesky"), static_cast<int>(SolverChoice::EigenSparse));
    if (!plastic && pardisoAvailable) {
        solvers_->addItem(tr("稀疏矩阵 · MKL PARDISO（并行）"), static_cast<int>(SolverChoice::Pardiso));
        if (preferPardiso)
            solvers_->setCurrentIndex(solvers_->count() - 1);
    }
    solvers_->addItem(tr("稀疏矩阵 · 自编 PCG"), static_cast<int>(SolverChoice::NativeSparse));
    solvers_->addItem(tr("稠密矩阵 · Cholesky"), static_cast<int>(SolverChoice::Dense));
    options_->addRow(solvers_->accessibleName(), solvers_);
}

bool SolveSettingsDialog::usePenalty() const {
    return methods_ && methods_->currentData().toBool();
}

SolveSettingsDialog::SolverChoice SolveSettingsDialog::solverChoice() const {
    return static_cast<SolverChoice>(solvers_->currentData().toInt());
}

QString SolveSettingsDialog::staticMethodLabel() const {
    const auto method = methods_ ? methods_->currentText() : tr("增量非线性静力 · Newton · 约化法");
    return method + QStringLiteral(" · ") + solvers_->currentText();
}
