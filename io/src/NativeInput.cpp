#include "NativeInput.h"
#include "PardisoSolver.h"
#include "Pressure.h"
#include <cmath>
namespace cae {
QString NativeInput::description() const {
    if (!model)
        return QString("数据检查 · %1 项问题，未进入求解").arg(issues.size());
    return QString("数据检查通过 · 1 个静力步 · %1 个约束自由度 · %2 个压力单元面 · 仅校验输入").arg(prescribed).arg(faces);
}
NativeInput prepareInput(const NativeProject &p, const cad::Parameters *part, const PartMesh *grid, bool requireBackend) {
    NativeInput out;
    auto issue = [&](QString id, QString text) { out.issues.append({id, text}); };
    const auto &s = p.study;
    if (p.jobName.trimmed().isEmpty())
        issue("jobs", "作业 · 请先创建命名作业");
    if (!part || part->base != cad::Base::Block || part->holes.size() > 1)
        issue("parts", "部件 · 需要单个长方体或单孔板");
    if (!p.material)
        issue("materials", "属性 · 缺少材料");
    else if (!std::isfinite(s.elastic.youngModulus) || s.elastic.youngModulus <= 0 ||
             !(s.elastic.poissonRatio > -1 && s.elastic.poissonRatio < .5))
        issue("materials.1", p.materialName + " · E 或泊松比无效");
    if (!p.section)
        issue("sections", "属性 · 缺少均质实体截面");
    if (!p.assigned)
        issue("sections", "属性 · 请选择整个实体并赋予截面");
    if (!p.instance)
        issue("instances", "装配 · 创建恒等实例");
    if (!p.step)
        issue("steps", "分析步 · 创建静力步");
    if (!grid)
        issue("grid", "网格 · 请生成网格");
    else if (grid->mesh.nodes.empty() || grid->mesh.elements.empty() || !(grid->minVolume > 0))
        issue("grid", "网格 · 空网格或非正体积");
    if (s.conditions.empty() || std::all_of(s.conditions.begin(), s.conditions.end(), [](auto &c) { return c.load(); }))
        issue("bcs", "缺少边界条件");
    if (requireBackend && p.backend == "PARDISO" && !linalg::PardisoSolver::available())
        issue("jobs.1", "PARDISO 不可用，请检查 oneMKL 运行库或编辑作业");
    if (p.backend != "PARDISO" && p.backend != "Native CSR PCG" && p.backend != "Eigen Cholesky")
        issue("jobs", "未知求解器");
    for (auto &r : s.regions) {
        bool valid = s.bound(r) && !r.roles.empty();
        for (auto &role : r.roles)
            valid &= (role == "Hole" && part && part->holes.size() == 1) ||
                     std::any_of(std::begin(sides), std::end(sides), [&](auto k) { return role == k; });
        if (!valid) {
            issue(r.id, r.name + " · 区域为空或已失效，请重新选择成员");
            continue;
        }
        if (grid)
            try {
                resolveRegion(*grid, s, r);
            } catch (const std::exception &e) {
                issue(r.id, QString::fromUtf8(e.what()));
            }
    }
    auto check = [&](QString group, auto fn) {
        try {
            fn();
        } catch (const ConditionError &e) {
            issue(e.object, QString::fromUtf8(e.what()));
        } catch (const std::exception &e) {
            issue(group, QString::fromUtf8(e.what()));
        }
    };
    check("bcs", [&] { s.validate(); });
    if (!s.conditions.empty())
        check("bcs", [&] { out.prescribed = constraints(s, grid).size(); });
    check("loads", [&] { checkPressures(s, grid); });
    if (out.issues.empty())
        check("grid", [&] {
            auto model = staticModel(*grid, s, p.materialName.toStdString(), p.stepName.toStdString());
            const auto &step = model.steps.front();
            pressureForces(model, step);
            for (auto &load : step.pressures)
                out.faces += model.surfaces.at(load.surface).size();
            out.model = std::move(model);
        });
    return out;
}
}  // namespace cae
