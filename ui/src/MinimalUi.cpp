#include "MinimalUi.h"

#include <QAction>
#include <QGridLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSvgRenderer>
#include <QToolButton>

#include <algorithm>

QIcon loadUiIcon(const QString &resourcePath) {
    // 显式渲染 SVG，多尺寸图标不依赖外部 SVG 图标引擎插件。
    QSvgRenderer renderer(resourcePath);
    QIcon icon;
    for (const int edge : {20, 40, 60, 96}) {
        QPixmap pixmap(edge, edge);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        renderer.render(&painter);
        painter.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}

QWidget *makeModuleToolbox(const QList<ToolGroup> &groups) {
    auto *tools = new QWidget;
    tools->setObjectName("Tools");
    auto *grid = new QGridLayout(tools);
    grid->setContentsMargins(4, 7, 4, 6);
    grid->setSpacing(3);
    int row = 0;
    for (const auto &group : groups) {
        auto *label = new QLabel(group.label);
        label->setAlignment(Qt::AlignCenter);
        grid->addWidget(label, row++, 0, 1, 2);
        int i = 0;
        for (auto *action : group.actions) {
            auto *button = new QToolButton;
            button->setIconSize(QSize(24, 24));
            button->setFixedSize(32, 32);
            button->setDefaultAction(action);
            button->setObjectName("tool." + action->objectName());
            button->setAccessibleName(action->text());
            button->setFocusPolicy(Qt::StrongFocus);
            grid->addWidget(button, row + i / 2, i % 2);
            ++i;
        }
        row += (i + 1) / 2;
    }
    grid->setRowStretch(row, 1);
    return tools;
}

// 保留输入精度，在窄面板中省略小数末尾的零。
QString CompactDoubleSpinBox::textFromValue(double value) const {
    auto text = QDoubleSpinBox::textFromValue(value);
    if (text.contains(locale().decimalPoint())) {
        while (text.endsWith(locale().zeroDigit()))
            text.chop(1);
        if (text.endsWith(locale().decimalPoint()))
            text.chop(locale().decimalPoint().size());
    }
    return text;
}

SoftCheckBox::SoftCheckBox(const QString &text, QWidget *parent) : QCheckBox(text, parent) {
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
}

QSize SoftCheckBox::sizeHint() const {
    return QSize(fontMetrics().horizontalAdvance(text()) + 28, std::max(24, fontMetrics().height() + 4));
}

QSize SoftCheckBox::minimumSizeHint() const { return sizeHint(); }

bool SoftCheckBox::hitButton(const QPoint &position) const { return rect().contains(position); }

void SoftCheckBox::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF indicator(1.0, (height() - 16.0) * 0.5, 16.0, 16.0);
    const bool checked = isChecked();
    const bool enabled = isEnabled();
    const QColor accent = enabled ? QColor("#568e98") : QColor("#a5b8bd");

    painter.setPen(QPen(checked ? accent : QColor(enabled ? "#a9c1c8" : "#c8d5d9"), 1.2));
    painter.setBrush(checked ? accent : QColor(255, 255, 255, 220));
    painter.drawRoundedRect(indicator, 4, 4);
    if (checked) {
        QPainterPath tick;
        tick.moveTo(indicator.left() + 3.7, indicator.top() + 8.0);
        tick.lineTo(indicator.left() + 6.7, indicator.top() + 11.0);
        tick.lineTo(indicator.left() + 12.3, indicator.top() + 5.0);
        painter.setPen(QPen(Qt::white, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPath(tick);
    }
    if (hasFocus()) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor("#739ca6"), 1, Qt::DotLine));
        painter.drawRoundedRect(indicator.adjusted(-1, -1, 1, 1), 5, 5);
    }
    painter.setPen(QColor(enabled ? "#647e88" : "#9bafb6"));
    painter.drawText(QRect(26, 0, width() - 26, height()), Qt::AlignLeft | Qt::AlignVCenter, text());
}

PopupTitleBar::PopupTitleBar(const QString &title, QWidget *parent) : QLabel(title, parent) { setCursor(Qt::OpenHandCursor); }

void PopupTitleBar::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        dragging_ = true;
        dragOffset_ = event->globalPosition().toPoint() - window()->pos();
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QLabel::mousePressEvent(event);
}

void PopupTitleBar::mouseMoveEvent(QMouseEvent *event) {
    if (dragging_) {
        window()->move(event->globalPosition().toPoint() - dragOffset_);
        event->accept();
        return;
    }
    QLabel::mouseMoveEvent(event);
}

void PopupTitleBar::mouseReleaseEvent(QMouseEvent *event) {
    if (dragging_ && event->button() == Qt::LeftButton) {
        dragging_ = false;
        setCursor(Qt::OpenHandCursor);
        event->accept();
        return;
    }
    QLabel::mouseReleaseEvent(event);
}
