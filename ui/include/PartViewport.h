#pragma once

#include <QVTKOpenGLNativeWidget.h>
#include <vector>
#include <vtkSmartPointer.h>

namespace cad {
struct Solid;
}
class vtkActor;
class vtkRenderer;
class vtkOrientationMarkerWidget;

class PartViewport : public QVTKOpenGLNativeWidget {
    Q_OBJECT
public:
    explicit PartViewport(QWidget *parent);
    ~PartViewport() override;
    void showSolid(const cad::Solid *solid);
    void fit();
    void orient(int direction);
    void setStyle(int index);
    void selectFace(int index);
signals:
    void faceSelected(int index);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    vtkSmartPointer<vtkRenderer> renderer_;
    vtkSmartPointer<vtkOrientationMarkerWidget> axes_;
    std::vector<vtkSmartPointer<vtkActor>> faces_;
    vtkSmartPointer<vtkActor> edges_;
    int style_ = 0;
    int selected_ = -1;
    QPoint press_;
    bool click_ = false;
    double aspectFit_ = 1.0;
};
