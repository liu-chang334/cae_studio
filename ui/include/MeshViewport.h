#pragma once

#include "ConditionSymbols.h"
#include "SectionPlane.h"

#include <optional>

#include <QVTKOpenGLNativeWidget.h>
#include <vtkSmartPointer.h>

class QWidget;
class QVariantAnimation;
class vtkScene;
class vtkUnstructuredGrid;
class vtkOrientationMarkerWidget;

/**
 * @brief vtk视口
 * @details 显示网格, 并提供交互功能
 */
class MeshViewport : public QVTKOpenGLNativeWidget {
    Q_OBJECT
public:
    explicit MeshViewport(QWidget *parent = nullptr);
    ~MeshViewport() override;

    /**
     * @brief 添加网格
     * @param grid 网格数据
     * @param animateImport 是否显示导入动画
     * @param resetView 是否重置相机
     * @details 显示网格, 并开始导入动画
     */
    void setMesh(vtkUnstructuredGrid *grid, bool animateImport = true, bool resetView = true);
    bool setDeformation(double scale);
    void setSectionPlane(const std::optional<SectionPlane> &section);
    void faceSection();
    void setConditionSymbols(const ConditionSymbols &symbols, LoadDisplayMode loadMode, bool showBoundaries);
    void setConditionVisibility(LoadDisplayMode loadMode, bool showBoundaries);
    void setEdgeWaveEnabled(bool enabled);

    bool setContour(const char *arrayName, const char *title, bool showLegend = true, const char *legendFooter = nullptr);
    void layoutScene(const QRect &area, bool reserveLegend, double bottomInset = 0.0);

    void clearContour();

    /**
     * @brief 清除网格, 停止所有动画
     */
    void clear();

    /**
     * @brief 重置相机, 刷新视图
     */
    void resetCamera();
    void copyCameraFrom(MeshViewport *source);

    void setNodePickingEnabled(bool enabled);

signals:
    void cameraChanged();
    /**
     * @brief 选中一个单元
     * @param elementId 原始单元编号
     */
    void elementPicked(MeshId elementId);

    /**
     * @brief 选中一个节点
     * @param nodeId 原始节点编号
     */
    void nodePicked(MeshId nodeId);

    /**
     * @brief 点击空白, 取消选择
     */
    void selectionCleared();

private:
    void adjustCamera(double previousFit);
    double fit_ = 1.0;
    double horizontalInset_ = 0.0;
    void queueCameraChange();
    unsigned long cameraObserver_ = 0;
    bool copyingCamera_ = false;
    bool cameraChangePending_ = false;
    vtkSmartPointer<vtkUnstructuredGrid> sourceGrid_;
    vtkSmartPointer<vtkUnstructuredGrid> displayGrid_;
    /**
     * @brief 更新导入进度
     * @param value 导入进度值
     */
    void updateImportProgress(const QVariant &value);

    /**
     * @brief 更新边线传播进度
     * @param value 边线传播进度值
     */
    void updateEdgeProgress(const QVariant &value);
    void refreshEdgeWave();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    QPoint pressPosition_;

    /// @brief 导入动画
    QVariantAnimation *importAnimation_ = nullptr;

    /// @brief 边线传播动画
    QVariantAnimation *edgeAnimation_ = nullptr;

    bool clickCandidate_ = false;
    bool nodePickingEnabled_ = false;
    bool edgeWaveEnabled_ = false;

    /// @brief vtk场景
    vtkScene *scene_ = nullptr;
    std::optional<SectionPlane> section_;

    /// @brief 坐标系
    vtkSmartPointer<vtkOrientationMarkerWidget> orientationWidget_ = nullptr;
};
