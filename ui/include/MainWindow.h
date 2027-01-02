#pragma once

#include "AbaqusInpReader.h"
#include "StepAnalysis.h"
#include "NativeProject.h"
#include "vtkBuilder.h"

#include <QByteArray>
#include <QList>
#include <QMainWindow>
#include <QString>
#include <vtkSmartPointer.h>
#include <vtkUnstructuredGrid.h>

#include <optional>

class QAction;
class QCheckBox;
class QComboBox;
class QDialog;
class QDoubleSpinBox;
class QFrame;
class QLabel;
class QPlainTextEdit;
class QSlider;
class QSpinBox;
class QTimer;
class QToolButton;
class PartModule;
class QTreeWidget;
class QTreeWidgetItem;
class QTabWidget;
class QStackedWidget;
class QToolBar;
class MeshViewport;
class SectionDialog;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override = default;
    bool loadProject(const QString &path);
    int checkProject(const QString &path);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private slots:
    /// @brief 打开模型文件
    void onOpenFile();
    /// @brief 求解分析
    void onSolve();
    /// @brief 查看结果
    void showResultOptions();
    /// @brief 更新结果显示
    void updateResultDisplay();

private:
    enum class Workspace {
        Part,
        Preprocess,  // 前处理
        Solve,  // 正在求解
        Postprocess  // 后处理
    };
    void setupNative();
    void editStudy(const QString &command);
    void meshPart();
    void displayMesh(cae::PartMesh grid);
    void invalidateNative(bool geometry);
    void submitNative();
    bool hasResults() const;
    enum Module { Part, Property, Assembly, Step, Load, Mesh, Job, Visualization, Input };
    void selectModule(int module);
    void refreshProject();
    bool confirmProject();
    bool saveProject(bool choose);
    void openProject();
    void activateStudy(const QString &command);
    NativeProject project_;
    QString projectPath_, jobStatus_;
    bool projectDirty_ = false;
    int module_ = Part;
    QToolBar *studyBar_ = nullptr;
    QLabel *studyHint_ = nullptr;
    QList<QTreeWidgetItem *> studyItems_;
    std::shared_ptr<const cad::Solid> meshedSolid_;
    std::optional<cae::PartMesh> native_;
    quint64 revision_ = 0;
    void setupLogWidget();
    void appendLog(const QString &message);
    void setupCentral();
    struct ContourSettings {
        QString group;
        QByteArray array;
        QString title;
        bool visible = false;
        bool legend = true;
    };
    struct View {
        int number;
        QFrame *frame;
        QLabel *caption;
        QToolButton *close;
        MeshViewport *mesh;
        ContourSettings contour;
    };
    void addView();
    void closeView(MeshViewport *mesh);
    void activateView(int index);
    void layoutViews();
    void syncCameras();
    void restoreResultControls();
    ContourSettings currentContour() const;
    void renderContour(View &view);
    void applySection();
    void setupStepSelector();
    void setupResultPopup();
    void setupActions();
    void setupWorkbench(QAction *fit, QAction *addView);
    void rebuildInputTree();
    void syncWorkbench();
    void showElementInfo(MeshId elementId);
    void showNodeInfo(MeshId nodeId);
    void refreshConditionSymbols();
    void cycleLoadDisplay();
    void syncModelStepToResult();
    bool switchWorkspace(Workspace workspace);
    void updateActionStates();
    /// @brief 加载已保存的结果文件
    bool loadSavedResults();
    /// @brief 切换分析步时更新结果界面
    /// @return 是否成功切换
    bool showResultStep();
    bool showResultFrame(int index);
    void updateDeformation();
    /// @brief 获取当前选中的分析步结果
    /// @return 当前选中的分析步结果
    const StepResult *selectedStep() const;
    const FieldResultFrame *selectedFrame() const;
    void updateResultGroups();
    void updateResultComponents();

    QPlainTextEdit *logWidget_ = nullptr;
    QWidget *meshCanvas_ = nullptr;
    PartModule *parts_ = nullptr;
    QStackedWidget *pages_ = nullptr;
    QTabWidget *treeTabs_ = nullptr;
    QTreeWidget *modelTree_ = nullptr;
    QTreeWidget *resultsTree_ = nullptr;
    QTreeWidgetItem *partRoot_ = nullptr;
    QTreeWidgetItem *inputRoot_ = nullptr;
    QWidget *partContext_ = nullptr;
    QComboBox *moduleCombo_ = nullptr;
    QComboBox *modelCombo_ = nullptr;
    QLabel *prompt_ = nullptr;
    QToolBar *partBar_ = nullptr;
    QAction *addViewAction_ = nullptr;
    QList<View> views_;
    int activeView_ = 0;
    QAction *linkViewsAction_ = nullptr;
    QWidget *stepPanel_ = nullptr;
    QComboBox *modelStepCombo_ = nullptr;

    /// @brief 结果界面对话框
    QDialog *resultDialog_ = nullptr;
    QLabel *resultTitle_ = nullptr;
    /// @brief 分析步下拉框
    QComboBox *stepCombo_ = nullptr;
    /// @brief 结果量下拉框
    QComboBox *fieldCombo_ = nullptr;
    /// @brief 分量下拉框
    QComboBox *componentCombo_ = nullptr;
    /// @brief 显示云图复选框
    QCheckBox *contourCheck_ = nullptr;
    /// @brief 显示图例复选框
    QCheckBox *legendCheck_ = nullptr;
    QCheckBox *deformationCheck_ = nullptr;
    QCheckBox *autoScaleCheck_ = nullptr;
    QDoubleSpinBox *deformationScale_ = nullptr;
    QToolButton *unitScaleButton_ = nullptr;
    std::optional<double> automaticScale_;
    /// @brief 帧控制区域
    QWidget *frameControls_ = nullptr;
    /// @brief 帧滑块
    QSlider *frameSlider_ = nullptr;
    /// @brief 帧号输入框
    QSpinBox *frameNumber_ = nullptr;
    /// @brief 总帧数标签
    QLabel *frameCountLabel_ = nullptr;
    QLabel *frameTimeLabel_ = nullptr;
    /// @brief 结果界面播放按钮
    QToolButton *playFramesButton_ = nullptr;
    QTimer *frameTimer_ = nullptr;

    QAction *openAction_ = nullptr;
    QAction *solveAction_ = nullptr;
    QAction *stepsAction_ = nullptr;
    QAction *viewResultsAction_ = nullptr;
    QAction *pickNodeAction_ = nullptr;
    QAction *pickElementAction_ = nullptr;
    QAction *showLoadsAction_ = nullptr;
    QAction *showBoundariesAction_ = nullptr;
    QAction *edgeWaveAction_ = nullptr;
    QAction *sectionAction_ = nullptr;
    SectionDialog *sectionDialog_ = nullptr;

    Workspace workspace_ = Workspace::Part;
    bool solving_ = false;
    bool meshOnlyPreview_ = false;
    QString workingDirectory_;
    QString inputFilePath_;
    QString resultFilePath_;
    QString legacyResultPath_;
    /// @brief inp文件指纹, 用于识别模型文件是否被修改
    QByteArray inputFingerprint_;
    QByteArray displacementFingerprint_;
    FEModel currentModel_;
    std::vector<AbaqusStepInfo> stepInfo_;
    std::vector<std::string> importWarnings_;
    ConditionSymbols activeConditions_;
    LoadDisplayMode loadDisplayMode_ = LoadDisplayMode::Hidden;
    vtkSmartPointer<vtkUnstructuredGrid> modelGrid_;
    vtkSmartPointer<vtkUnstructuredGrid> resultGrid_;
    std::vector<StepResult> resultSteps_;
    std::vector<DisplacementFrame> legacyFrames_;
};
