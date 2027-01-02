#pragma once

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QIcon>
#include <QLabel>
#include <QPoint>
#include <QWidget>

class QAction;
QIcon loadUiIcon(const QString &resourcePath);

struct ToolGroup {
    QString label;
    QList<QAction *> actions;
};
QWidget *makeModuleToolbox(const QList<ToolGroup> &groups);

class CompactDoubleSpinBox : public QDoubleSpinBox {
public:
    using QDoubleSpinBox::QDoubleSpinBox;

protected:
    QString textFromValue(double value) const override;
};

// 自绘状态标记，避免透明小窗中原生复选框的勾选颜色不可见。
class SoftCheckBox : public QCheckBox {
public:
    explicit SoftCheckBox(const QString &text, QWidget *parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    bool hitButton(const QPoint &position) const override;
};

class PopupTitleBar : public QLabel {
public:
    explicit PopupTitleBar(const QString &title, QWidget *parent);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    QPoint dragOffset_;
    bool dragging_ = false;
};
