#include "Part.h"

#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRep_Tool.hxx>
#include <GProp_GProps.hxx>
#include <Poly_PolygonOnTriangulation.hxx>
#include <Poly_Triangulation.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_MapOfShape.hxx>
#include <TopoDS.hxx>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace cad {
namespace {
Point coordinates(const gp_Pnt &p) { return {p.X(), p.Y(), p.Z()}; }

void validate(const Parameters &p) {
    for (double value : {p.length, p.width, p.height, p.radius})
        if (!std::isfinite(value) || value < 0.001 || value > 1e6)
            throw std::runtime_error("尺寸须在 0.001 到 1000000 之间。");
    if (p.base != Base::Block && p.base != Base::Cylinder && p.base != Base::Sphere)
        throw std::runtime_error("未知的基体类型。");
    for (std::size_t i = 0; i < p.holes.size(); ++i) {
        const auto &h = p.holes[i];
        if (!std::isfinite(h.x) || !std::isfinite(h.y) || !std::isfinite(h.radius) || h.radius < 0.001)
            throw std::runtime_error("通孔坐标或半径无效。");
        const double clearance =
            p.base == Base::Block ? std::min({h.x, h.y, p.length - h.x, p.width - h.y}) : p.radius - std::hypot(h.x, h.y);
        if (clearance <= h.radius + 1e-6)
            throw std::runtime_error("通孔必须完全位于基体轮廓内，请检查孔心、半径和基体尺寸。");
        for (std::size_t j = 0; j < i; ++j) {
            const auto &other = p.holes[j];
            if (std::hypot(h.x - other.x, h.y - other.y) <= h.radius + other.radius + 1e-6)
                throw std::runtime_error("通孔之间不能相交或相切。");
        }
    }
}

void triangulate(TopoDS_Shape &shape, double size, Solid &solid) {
    BRepMesh_IncrementalMesh tessellator(shape, std::max(1.e-6, size * 0.0006), false, 0.16);
    if (!tessellator.IsDone())
        throw std::runtime_error("曲面离散失败。");
    TopTools_MapOfShape drawn;
    for (TopExp_Explorer it(shape, TopAbs_FACE); it.More(); it.Next()) {
        const auto &face = TopoDS::Face(it.Current());
        TopLoc_Location location;
        const auto &mesh = BRep_Tool::Triangulation(face, location);
        if (mesh.IsNull() || !mesh->NbTriangles())
            throw std::runtime_error("几何面缺少显示数据。");
        auto &surface = solid.faces.emplace_back();
        GProp_GProps props;
        BRepGProp::SurfaceProperties(face, props, 1e-8);
        surface.area = props.Mass();
        BRepAdaptor_Surface exact(face);
        if (exact.GetType() == GeomAbs_Plane) {
            const auto normal = exact.Plane().Axis().Direction();
            for (int axis = 0; axis < 3; ++axis)
                if (std::abs(normal.Coord(axis + 1)) > 1 - 1e-10)
                    surface.region = 2 * axis + (std::abs(props.CentreOfMass().Coord(axis + 1)) > 1e-7);
        } else if (exact.GetType() == GeomAbs_Cylinder) {
            surface.region = 6;
        }
        solid.area += surface.area;
        for (int i = 1; i <= mesh->NbNodes(); ++i)
            surface.points.push_back(coordinates(mesh->Node(i).Transformed(location.Transformation())));
        for (int i = 1; i <= mesh->NbTriangles(); ++i) {
            int a, b, c;
            mesh->Triangle(i).Get(a, b, c);
            if (face.Orientation() == TopAbs_REVERSED)
                std::swap(b, c);
            surface.triangles.push_back({a - 1, b - 1, c - 1});
        }
        // 避免显示内部三角边和周期曲面的接缝。
        for (TopExp_Explorer edges(face, TopAbs_EDGE); edges.More(); edges.Next()) {
            const auto &edge = TopoDS::Edge(edges.Current());
            if (BRep_Tool::Degenerated(edge) || BRep_Tool::IsClosed(edge, face) || drawn.Contains(edge))
                continue;
            const auto &poly = BRep_Tool::PolygonOnTriangulation(edge, mesh, location);
            if (poly.IsNull() || poly->NbNodes() < 2)
                continue;
            drawn.Add(edge);
            auto &line = solid.edges.emplace_back();
            for (int i = 1; i <= poly->NbNodes(); ++i)
                line.push_back(surface.points.at(poly->Node(i) - 1));
        }
    }
}
}  // namespace

Solid build(const Parameters &p) {
    validate(p);
    try {
        TopoDS_Shape shape;
        if (p.base == Base::Block)
            shape = BRepPrimAPI_MakeBox(p.length, p.width, p.height).Shape();
        else if (p.base == Base::Cylinder)
            shape = BRepPrimAPI_MakeCylinder(p.radius, p.height).Shape();
        else
            shape = BRepPrimAPI_MakeSphere(p.radius).Shape();

        const double z = p.base == Base::Sphere ? p.radius : p.height;
        for (const auto &hole : p.holes) {
            gp_Ax2 axis(gp_Pnt(hole.x, hole.y, -2 * z), gp::DZ());
            BRepAlgoAPI_Cut cut(shape, BRepPrimAPI_MakeCylinder(axis, hole.radius, 4 * z).Shape());
            if (!cut.IsDone() || cut.Shape().IsNull())
                throw std::runtime_error("切除失败，请调整孔的位置或半径。");
            shape = cut.Shape();
        }
        if (shape.IsNull() || !BRepCheck_Analyzer(shape).IsValid())
            throw std::runtime_error("实体拓扑无效，请调整特征尺寸。");
        Solid result{};
        GProp_GProps props;
        BRepGProp::VolumeProperties(shape, props, 1e-9);
        result.volume = props.Mass();
        result.center = coordinates(props.CentreOfMass());
        if (!(result.volume > 0) || !std::isfinite(result.volume))
            throw std::runtime_error("实体体积无效。");
        const double span = p.base == Base::Block ? std::max(p.length, p.width) : 2 * p.radius;
        triangulate(shape, std::max(span, z), result);
        result.shape = std::make_shared<TopoDS_Shape>(shape);
        return result;
    } catch (const Standard_Failure &failure) {
        const char *message = failure.GetMessageString();
        throw std::runtime_error(message ? message : "OCCT 建模失败。");
    }
}
}  // namespace cad
