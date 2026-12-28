#include "SectionDialog.h"
#include "MinimalUi.h"

#include <QButtonGroup>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace {
class CoordinateBox : public CompactDoubleSpinBox {
public:
    CoordinateBox() {
        setKeyboardTracking(false);
        setButtonSymbols(QAbstractSpinBox::NoButtons);
        setAlignment(Qt::AlignCenter);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    }

};
}  // namespace

SectionDialog::SectionDialog(const MeshData &mesh, QWidget *parent) : QDialog(parent, Qt::Tool), mesh_(mesh) {
    setWindowTitle(tr("剖切视图"));
    setWindowIcon(loadUiIcon(":/icons/section.svg"));
    setStyleSheet(QStringLiteral(R"(
        QDialog { background: #f5f9fa; }
        QLabel { color: #365561; }
        QDoubleSpinBox, QPushButton { color: #365561; background: white; padding: 5px 7px;
            border: 1px solid #ccdee3; border-radius: 5px; }
        QPushButton:hover { background: #e5f2f2; }
        QPushButton:checked { color: white; background: #287880; border-color: #287880; }
        QPushButton:disabled, QDoubleSpinBox:disabled { color: #9badb2; }
        QDoubleSpinBox:focus { border-color: #287880; }
        QSlider::groove:horizontal { height: 4px; background: #d4e4e8; border-radius: 2px; }
        QSlider::handle:horizontal { width: 12px; margin: -5px 0; border-radius: 7px;
            border: 1px solid #287880; background: #ffffff; }
        QSlider::sub-page:horizontal { background: #50999d; border-radius: 2px; }
    )"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 13, 14, 14);
    layout->addStrut(278);
    layout->setSpacing(10);
    layout->setSizeConstraint(QLayout::SetFixedSize);
    auto *presets = new QHBoxLayout;
    directions_ = new QButtonGroup(this);
    const QStringList names{"XY", "YZ", "XZ", tr("自定义")};
    for (int i = 0; i < names.size(); ++i) {
        auto *button = new QPushButton(names[i]);
        button->setCheckable(true);
        directions_->addButton(button, i);
        presets->addWidget(button);
    }
    directions_->button(0)->setChecked(true);
    layout->addLayout(presets);

    normalRow_ = new QWidget;
    auto *normalLayout = new QHBoxLayout(normalRow_);
    normalLayout->setContentsMargins(0, 0, 0, 0);
    normalLayout->addWidget(new QLabel(tr("法向量")));
    for (int axis = 0; axis < 3; ++axis) {
        auto *box = components_[axis] = new CoordinateBox;
        box->setRange(-1e9, 1e9);
        box->setDecimals(8);
        box->setValue(axis == 1 ? 0.0 : 1.0);
        box->setPrefix(QString("XYZ").mid(axis, 1) + " ");
        box->setAccessibleName(tr("法向量 %1").arg(box->prefix()));
        normalLayout->addWidget(box, 1);
        connect(box, &QDoubleSpinBox::valueChanged, this, &SectionDialog::updateDirection);
    }
    layout->addWidget(normalRow_);
    warning_ = new QLabel;
    warning_->setStyleSheet("color: #a15b26;");
    layout->addWidget(warning_);

    auto *coordinates = new QHBoxLayout;
    positionLabel_ = new QLabel;
    position_ = new CoordinateBox;
    position_->setObjectName("sectionPosition");
    position_->setAccessibleName(tr("剖切位置"));
    positionLabel_->setBuddy(position_);
    coordinates->addWidget(positionLabel_);
    coordinates->addWidget(position_, 1);
    center_ = new QPushButton(tr("居中"));
    coordinates->addWidget(center_);
    layout->addLayout(coordinates);
    slider_ = new QSlider(Qt::Horizontal);
    slider_->setRange(0, 1000);
    slider_->setPageStep(50);
    slider_->setFixedHeight(18);
    slider_->setAccessibleName(tr("移动剖切面"));
    layout->addWidget(slider_);

    auto *actions = new QHBoxLayout;
    reverse_ = new QPushButton(tr("反向保留"));
    reverse_->setCheckable(true);
    face_ = new QPushButton(tr("正视剖面"));
    auto *restore = new QPushButton(tr("恢复完整"));
    actions->addWidget(reverse_);
    actions->addWidget(face_);
    actions->addStretch();
    actions->addWidget(restore);
    layout->addLayout(actions);
    for (auto *button : findChildren<QPushButton *>()) {
        button->setAutoDefault(false);
        button->setCursor(Qt::PointingHandCursor);
    }

    connect(directions_, &QButtonGroup::idClicked, this, &SectionDialog::updateDirection);
    connect(center_, &QPushButton::clicked, this, &SectionDialog::centerPlane);
    connect(reverse_, &QPushButton::toggled, this, &SectionDialog::updatePosition);
    connect(face_, &QPushButton::clicked, this, &SectionDialog::faceRequested);
    connect(restore, &QPushButton::clicked, this, &QDialog::reject);
    connect(position_, &QDoubleSpinBox::valueChanged, this, &SectionDialog::updatePosition);
    connect(slider_, &QSlider::valueChanged, this, [this](int value) {
        position_->setValue(minimum_ + (maximum_ - minimum_) * value / slider_->maximum());
    });
    updateDirection();
}

void SectionDialog::updateDirection() {
    const int id = directions_->checkedId();
    const bool custom = id == 3;
    normalRow_->setVisible(custom);
    std::array<double, 3> n{};
    if (custom) {
        for (int axis = 0; axis < 3; ++axis)
            n[axis] = components_[axis]->value();
    } else {
        n[(id + 2) % 3] = 1.0;
    }
    const double length = std::hypot(n[0], n[1], n[2]);
    if (length > 0)
        for (auto &v : n)
            v /= length;
    double low = std::numeric_limits<double>::infinity(), high = -low;
    for (const auto &node : mesh_.nodes) {
        const double d = std::inner_product(n.begin(), n.end(), node.coordinates.begin(), 0.0);
        low = std::min(low, d);
        high = std::max(high, d);
    }
    const bool valid = high > low && std::isfinite(high - low);
    warning_->setText(length == 0 ? tr("法向量不能为零") : tr("该方向无厚度"));
    warning_->setVisible(!valid);
    slider_->setEnabled(valid);
    position_->setEnabled(valid);
    center_->setEnabled(valid);
    reverse_->setEnabled(valid);
    face_->setEnabled(valid);
    if (!valid)
        return;
    normal_ = n;
    minimum_ = low;
    maximum_ = high;
    {
        const QSignalBlocker block(position_);
        position_->setDecimals(std::clamp(8 - static_cast<int>(std::floor(std::log10(high - low))), 6, 100));
        position_->setRange(low, high);
        position_->setSingleStep((high - low) / 100.0);
        position_->setToolTip(custom ? tr("沿单位法向量到原点的有符号距离") : tr("模型坐标"));
    }
    centerPlane();
}

void SectionDialog::centerPlane() {
    const QSignalBlocker block(position_);
    position_->setValue(minimum_ + (maximum_ - minimum_) / 2.0);
    updatePosition();
}

void SectionDialog::updatePosition() {
    const auto axis = QStringList{"Z", "X", "Y", tr("距离")}.at(directions_->checkedId());
    positionLabel_->setText(axis + (reverse_->isChecked() ? " ≥" : " ≤"));
    const QSignalBlocker block(slider_);
    slider_->setValue(qRound((position_->value() - minimum_) / (maximum_ - minimum_) * slider_->maximum()));
    emit planeChanged();
}

SectionPlane SectionDialog::plane() const {
    SectionPlane plane;
    for (int axis = 0; axis < 3; ++axis) {
        plane.origin[axis] = normal_[axis] * position_->value();
        plane.normal[axis] = normal_[axis] * (reverse_->isChecked() ? 1.0 : -1.0);
    }
    return plane;
}
