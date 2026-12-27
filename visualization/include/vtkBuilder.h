#pragma once

#include "ConditionSymbols.h"
#include "ElasticResultFrame.h"
#include "FEModel.h"
#include "MeshData.h"
#include "OutputRequest.h"

#include <QString>
#include <vtkSmartPointer.h>
#include <vtkUnstructuredGrid.h>

#include <array>
#include <vector>

class AnalysisProblemBuilder;
struct AnalysisStep;
struct LinearStaticResult;
struct StepResult;

struct vtkBuildResult {
    vtkSmartPointer<vtkUnstructuredGrid> grid;
    QString error;
    bool success() const { return grid != nullptr && error.isEmpty(); }
};

class vtkBuilder {
public:
    inline static constexpr char kinematicCouplingLinks[] = "KinematicCouplingLinks";
    inline static constexpr std::array nodalFieldNames{"Strain11", "Strain22", "Strain33", "Strain12", "Strain13", "Strain23",
                                                       "Stress11", "Stress22", "Stress33", "Stress12", "Stress13", "Stress23"};
    using NodalFieldValues = NodalStressStrainValues;
    inline static constexpr std::array displacementFields{"DisplacementMagnitude", "DisplacementX", "DisplacementY", "DisplacementZ"};
    inline static constexpr std::array reactionFields{"ReactionMagnitude", "ReactionX", "ReactionY", "ReactionZ"};

    /**
     * @brief 从网格数据中构建vtk网格, 用于显示网格
     * @param mesh 网格数据
     */
    vtkBuildResult build(const MeshData &mesh, const std::vector<KinematicCoupling> &couplings = {}) const;
    static ConditionSymbols buildConditionSymbols(const FEModel &model, const AnalysisStep *step);

    /**
     * @brief 从网格数据和计算结果中构建vtk网格, 用于显示计算结果
     * @param mesh 网格数据
     * @param builder 计算问题构建器
     * @param solution 计算结果
     */
    vtkBuildResult buildResults(const MeshData &mesh, const AnalysisProblemBuilder &analysis,
                                const LinearStaticResult &solution) const;
    vtkBuildResult buildResults(const MeshData &mesh, const AnalysisProblemBuilder &analysis, const std::vector<double> &displacements,
                                const std::vector<double> &reactions) const;

    /**
     * @brief 根据逐帧位移数据更新vtk网格的点数据
     * @param grid 已有的vtk网格
     * @param displacements 逐帧位移数据
     * @return true 成功更新网格点数据，false 失败
     */
    static bool setDisplacements(vtkUnstructuredGrid *grid, const std::vector<double> &displacements);
    /// 将最大显示位移调整至原模型最长边长的 10%，时程内各帧共用比例。
    static double automaticDeformationScale(vtkUnstructuredGrid *model, const StepResult &step, std::size_t frameIndex);
    static bool setReactions(vtkUnstructuredGrid *grid, const std::vector<double> &reactions);

    // 将已有的应变应力节点结果填入 VTK 点数据。
    static bool setNodalFields(vtkUnstructuredGrid *grid, const std::vector<NodalFieldValues> &values,
                               const ResultFields &fields = {false, false, true, true});
};
