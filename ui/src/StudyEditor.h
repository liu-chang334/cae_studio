#pragma once
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QPushButton>

namespace cae::ui {
class StudyNumber final : public QDoubleSpinBox {
    QString textFromValue(double value) const override {
        auto text = QDoubleSpinBox::textFromValue(value);
        if (text.contains(locale().decimalPoint())) {
            while (text.endsWith(locale().zeroDigit()))
                text.chop(locale().zeroDigit().size());
            if (text.endsWith(locale().decimalPoint()))
                text.chop(locale().decimalPoint().size());
        }
        return text;
    }
};
struct StudyEditor : QDialog {
    QFormLayout *form = new QFormLayout(this);
    StudyEditor(QWidget *parent, QString title) : QDialog(parent) {
        setWindowTitle(title);
        setMinimumWidth(340);
    }
    QDoubleSpinBox *number(QString label, double x, double low = -1e12, double high = 1e12) {
        auto *box = new StudyNumber;
        box->setDecimals(15);
        box->setRange(low, high);
        box->setValue(x);
        form->addRow(label, box);
        return box;
    }
    bool apply(bool next = false) {
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        if (next)
            buttons->button(QDialogButtonBox::Ok)->setText(tr("继续…"));
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        return exec() == Accepted;
    }
};
}  // namespace cae::ui
