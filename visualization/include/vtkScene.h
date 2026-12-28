#pragma once

#include "ConditionSymbols.h"
#include "SectionPlane.h"

#include <array>
#include <optional>
#include <vtkSmartPointer.h>

class vtkActor;
class vtkActor2D;
class vtkRenderer;
class vtkUnstructuredGrid;
class vtkPolyData;
class vtkPoints;
class vtkPlane;
class vtkScalarBarActor;
class vtkTextActor;

/**
 * @brief vtk场景类
 * @details 管理vtk场景, 场景对象, 渲染器, 相机
 */
class vtkScene {
public:
    vtkScene();
    ~vtkScene();

    /**
     * @brief 获取渲染器
     * @return 渲染器指针
     */
    vtkRenderer *renderer() const;

    void setMesh(vtkUnstructuredGrid *grid, bool resetView = true);
    bool setSectionPlane(const std::optional<SectionPlane> &section);
    void faceSection();
    /// 根据当前帧的三分量 U 更新显示坐标，系数为零时恢复原始坐标。
    bool setDeformation(double scale);
    void setConditionSymbols(const ConditionSymbols &symbols);
    void setConditionVisibility(LoadDisplayMode loadMode, bool showBoundaries);

    bool setContour(const char *arrayName, const char *title, bool showLegend = true, const char *legendFooter = nullptr);
    void setLegendBottomInset(double inset);

    void clearContour();

    // void setMeshOpacity(double opacity);

    /**
     * @brief 设置网格颜色渐变
     * @param progress 显示进度, 0.0-1.0
     * @note 用于导入动画, 网格颜色渐变显示
     */
    void setMeshRevealProgress(double progress);

    /**
     * @brief 设置沿网格边线传播的波纹相位，0 和 1 对应同一帧
     */
    void setEdgeWavePhase(double phase, double strength = 1.0);
    bool setEdgeWaveVisible(bool visible);

    /**
     * @brief 清除场景
     */
    void clear();

    /**
     * @brief 重置相机
     */
    void resetCamera();

    /**
     * @brief 清除高亮
     */
    void clearHighlight();

    /**
     * @brief 选择单元
     * @param x 鼠标x坐标
     * @param y 鼠标y坐标
     * @return 选中的单元的有限元ID, 未选中返回空
     */
    std::optional<MeshId> pickElement(int x, int y);

    /**
     * @brief 选择节点
     * @param x 鼠标x坐标
     * @param y 鼠标y坐标
     * @return 选中的节点的有限元ID, 未选中返回空
     */
    std::optional<MeshId> pickNode(int x, int y);

private:
    /**
     * @brief 高亮单元
     * @param cellId 单元的vtk数据ID
     */
    void highlightCell(vtkIdType cellId);

    /**
     * @brief 高亮节点
     * @param pointId 节点的vtk数据ID
     */
    void highlightNode(vtkIdType pointId);

    void buildMeshEdges();
    void syncSectionColors();
    void rebuildOverlays();
    void buildConditionSymbols();
    void buildKinematicCouplingLines();
    void buildEdgeWave(vtkPolyData *edges);
    void updateLegendPosition();
    void updateConditionOverlays();
    void updateLoadLabels(int width, int height);
    void updateBoundarySymbols(const std::array<int, 4> &viewport);

private:
    /// @brief 渲染器
    vtkSmartPointer<vtkRenderer> renderer_;

    /// @brief 场景对象
    vtkSmartPointer<vtkActor> meshActor_;
    vtkSmartPointer<vtkPlane> clipPlane_;
    vtkSmartPointer<vtkPlane> cutPlane_;
    vtkSmartPointer<vtkActor> sectionActor_;

    /// @brief 网格
    vtkSmartPointer<vtkUnstructuredGrid> grid_;
    vtkSmartPointer<vtkPoints> referencePoints_;
    ConditionSymbols conditions_;
    LoadDisplayMode loadMode_ = LoadDisplayMode::Hidden;
    bool showBoundaries_ = false;
    vtkSmartPointer<vtkActor2D> loadSymbols_;
    vtkSmartPointer<vtkActor2D> loadValues_;
    vtkSmartPointer<vtkPolyData> loadLabelData_;
    struct LoadLabel {
        std::array<double, 3> point;
        double force;
        bool repeated = false;
    };
    std::vector<LoadLabel> loadLabels_;
    std::vector<std::size_t> shownLoadLabels_;
    vtkSmartPointer<vtkActor2D> boundarySymbols_;
    vtkSmartPointer<vtkActor2D> boundaryBackdrop_;
    vtkSmartPointer<vtkActor2D> kinematicCouplingLines_;
    vtkSmartPointer<vtkPolyData> boundaryGeometry_;
    vtkSmartPointer<vtkPolyData> boundaryBackdropGeometry_;
    struct BoundaryNode {
        std::array<double, 3> point;
        unsigned int directions;
    };
    std::vector<BoundaryNode> boundaryNodes_;
    struct OverlayView {
        vtkMTimeType cameraTime = 0;
        std::array<int, 4> viewport{};

        bool operator==(const OverlayView &other) const { return cameraTime == other.cameraTime && viewport == other.viewport; }
    };
    unsigned long conditionObserver_ = 0;
    OverlayView loadLabelView_;
    OverlayView boundaryView_;

    /// @brief 标量对象
    vtkSmartPointer<vtkScalarBarActor> scalarBar_;
    vtkSmartPointer<vtkTextActor> legendFooter_;
    double legendBottomInset_ = 0.0;

    /// @brief 高亮对象
    /// @details 用于高亮单元或节点, 选中后显示高亮框
    vtkSmartPointer<vtkActor> highlightActor_;
    std::optional<vtkIdType> highlightedNode_;

    /// @brief 边线对象
    vtkSmartPointer<vtkActor> edgeActor_;

    /// @brief 边线波纹对象
    vtkSmartPointer<vtkActor> edgeWaveActor_;
};
