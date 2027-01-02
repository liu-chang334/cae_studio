#pragma once

#include <QSet>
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
    void selectFaces(QSet<int> faces);
    QSet<int> selectedFaces() const {
        auto set = query_;
        if (selected_ >= 0)
            set.insert(selected_);
        return set;
    }
    int selectedFace() const { return selected_; }
    int hoveredFace() const { return hover_; }
    void setSelecting(bool active, bool body = false);
    void leaveEvent(QEvent *) override;
signals:
    void cancelPick();
    void confirmPick();
    void contextPick(QPoint);
    void faceSelected(int index);

protected:
    void keyPressEvent(QKeyEvent *) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    vtkSmartPointer<vtkRenderer> renderer_;
    vtkSmartPointer<vtkOrientationMarkerWidget> axes_;
    std::vector<vtkSmartPointer<vtkActor>> faces_;
    vtkSmartPointer<vtkActor> edges_;
    int hit(QMouseEvent *);
    void repaintFaces();
    int hover_ = -1;
    bool selecting_ = false, body_ = false;
    QSet<int> query_;
    int style_ = 0;
    int selected_ = -1;
    QPoint press_;
    bool click_ = false;
    double aspectFit_ = 1.0;
};
