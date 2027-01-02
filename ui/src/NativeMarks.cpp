#include "MainWindow.h"
#include "MeshViewport.h"
#include "PartModule.h"
#include "PartViewport.h"
#include <cmath>
#include <vtkActor.h>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkUnsignedCharArray.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>

void MainWindow::drawConditions(const cae::Study &study) {
    auto *part = parts_->findChild<PartViewport *>();
    auto renderer = [](auto *view) { return view->renderWindow()->GetRenderers()->GetFirstRenderer(); };
    auto clear = [&](auto *canvas, auto &actor) {
        if (actor) {
            renderer(canvas)->RemoveActor(actor);
            actor = nullptr;
        }
    };
    clear(part, marks_);
    for (auto &v : views_)
        clear(v.mesh, v.marks);
    if (!parts_->parameters())
        return;
    bool geometry = module_ == Load || module_ == Mesh || module_ == Job;
    if (geometry) {
        auto &p = *parts_->parameters();
        double size[] = {p.length, p.width, p.height};
        const double length = std::min({p.length, p.width, p.height}) * .33;
        vtkNew<vtkPoints> points;
        vtkNew<vtkCellArray> cells;
        vtkNew<vtkUnsignedCharArray> colors;colors->SetNumberOfComponents(3);
 bool load=false;
        auto line = [&](cad::Point a, cad::Point b) {
            vtkIdType ids[] = {points->InsertNextPoint(a.data()), points->InsertNextPoint(b.data())};
            cells->InsertNextCell(2, ids);
            if(load)colors->InsertNextTuple3(230,56,24);else colors->InsertNextTuple3(44,117,232);
        };
        auto draw = [&](std::string role, bool fixed, bool pressure, int direction, double value) {
            if (!validRole(role))
                return;
            int side = 0;
            while (side < 6 && role != cae::sides[side])
                ++side;
            for (int i = 0; i < 6; ++i) {
                int d = side / 2, u = (d + 1) % 3, v = (d + 2) % 3;
                cad::Point pt{}, normal{}, tangent{};
                if (side < 6) {
                    normal[d] = (side % 2) ? 1 : -1;
                    tangent[u] = 1;
                    pt[d] = (side % 2) * size[d];
                    pt[u] = size[u] * (1 + i % 3) / 4;
                    pt[v] = size[v] * (1 + i / 3) / 3;
                } else {
                    if (p.holes.empty())
                        return;
                    auto hole = p.holes.front();
                    double a = i * 1.04719755;
                    normal = {-cos(a), -sin(a), 0};
                    tangent = {0, 0, 1};
                    pt = {hole.x - hole.radius * normal[0], hole.y - hole.radius * normal[1], p.height * .5};
                }
                auto at = [&](double n, double t) {
                    auto r = pt;
                    for (int k = 0; k < 3; ++k)
                        r[k] += length * (normal[k] * n + tangent[k] * t);
                    return r;
                };
                if (fixed) {
                    auto support = [&] {
                        line(at(.01, 0), at(.48, .24));
                        line(at(.01, 0), at(.48, -.24));
                        line(at(.48, -.30), at(.48, .30));
                    };
                    support();
                    if (side < 6) {
                        tangent = {};
                        tangent[v] = 1;
                        support();
                    }
                } else {
                    if (!pressure) {
                        pt = at(.2, 0);
                        normal = {};
                        normal[direction - 1] = value < 0 || (value == 0 && side == 2 * (direction - 1)) ? -1 : 1;
                        tangent = {};
                        tangent[direction % 3] = 1;
                    }
                    if (!pressure && value == 0) {
                        line(at(-.04, 0), at(.55, 0));
                        line(at(.55, -.23), at(.55, .23));
                        line(at(.65, -.23), at(.65, .23));
                        continue;
                    }
                    if (pressure && value == 0)
                        continue;
                    const bool inward = pressure && value > 0;
                    double end = inward ? .02 : 1, wing = inward ? .30 : .72;
                    line(at(.02, 0), at(1, 0));
                    line(at(end, 0), at(wing, .12));
                    line(at(end, 0), at(wing, -.12));
                }
            }
        };
        for (auto &c : study.conditions) {
            load=c.load();auto *r = study.find(c.region);
            if (!r || !study.bound(*r))
                continue;
            for (auto &role : r->roles) {
                if (c.load() || c.type == "fixed")
                    draw(role.toStdString(), !c.load(), c.load(), 1, c.pressure);
                else
                    for (int i = 0; i < 3; ++i)
                        if (c.u[i])
                            draw(role.toStdString(), false, false, i + 1, *c.u[i]);
            }
        }
        vtkNew<vtkPolyData> data;
        data->SetPoints(points);
        data->SetLines(cells);data->GetCellData()->SetScalars(colors);
        // Share point data only. Each render window owns a separate OpenGL mapper.
        auto attach = [&](auto *canvas, auto &actor) {
            vtkNew<vtkPolyDataMapper> map;
            map->SetInputData(data);
            actor = vtkSmartPointer<vtkActor>::New();
            actor->SetMapper(map);
            actor->PickableOff();
            actor->GetProperty()->SetColor(.81, .14, .08);
            actor->GetProperty()->SetLineWidth(2.4);
            actor->GetProperty()->LightingOff();
            renderer(canvas)->AddActor(actor);
            renderer(canvas)->ResetCameraClippingRange();
        };
        if (workspace_ == Workspace::Part)
            attach(part, marks_);
        else if (native_)
            for (auto &view : views_)
                attach(view.mesh, view.marks);
    }
    if (part->isVisible())
        part->renderWindow()->Render();
    if (native_)
        for (auto &v : views_)
            if (v.mesh->isVisible())
                v.mesh->renderWindow()->Render();
}
