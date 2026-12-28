#pragma once

#include "MeshData.h"
#include "SectionPlane.h"

#include <QDialog>

class QButtonGroup;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSlider;

class SectionDialog : public QDialog {
    Q_OBJECT
public:
    explicit SectionDialog(const MeshData &mesh, QWidget *parent = nullptr);
    SectionPlane plane() const;

signals:
    void planeChanged();
    void faceRequested();

private:
    void updateDirection();
    void updatePosition();
    void centerPlane();

    const MeshData &mesh_;
    QButtonGroup *directions_;
    QWidget *normalRow_;
    std::array<QDoubleSpinBox *, 3> components_;
    QLabel *positionLabel_;
    QDoubleSpinBox *position_;
    QSlider *slider_;
    QPushButton *reverse_;
    QPushButton *center_;
    QPushButton *face_;
    QLabel *warning_;
    std::array<double, 3> normal_{};
    double minimum_ = 0.0;
    double maximum_ = 0.0;
};
