#include "Part.h"
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <cmath>
#include <stdexcept>

namespace cad {
namespace {
struct End {
    double length = 0, width = 0, z = 0;
    Hole hole{};
};
End profile(const TopoDS_Face &face) {
    End end;
    int lines = 0, circles = 0, wires = 0;
    for (TopExp_Explorer wire(face, TopAbs_WIRE); wire.More(); wire.Next()) {
        ++wires;
        for (TopExp_Explorer it(wire.Current(), TopAbs_EDGE); it.More(); it.Next()) {
            BRepAdaptor_Curve curve(TopoDS::Edge(it.Current()));
            auto a = curve.Value(curve.FirstParameter()), b = curve.Value(curve.LastParameter());
            if (curve.GetType() == GeomAbs_Line) {
                if (a.Distance(b) < 1e-7 || (std::abs(a.X() - b.X()) > 1e-7 && std::abs(a.Y() - b.Y()) > 1e-7))
                    throw std::invalid_argument("Invalid rectangle edge");
                ++lines;
                end.length = std::max(end.length, a.X());
                end.width = std::max(end.width, a.Y());
                end.length = std::max(end.length, b.X());
                end.width = std::max(end.width, b.Y());
                end.z = a.Z();
            } else if (curve.GetType() == GeomAbs_Circle && a.Distance(b) < 1e-7) {
                ++circles;
                auto c = curve.Circle();
                end.hole = {c.Location().X(), c.Location().Y(), c.Radius()};
            } else
                throw std::invalid_argument("Unsupported contour edge");
        }
    }
    if (wires != 2 || lines != 4 || circles != 1)
        throw std::invalid_argument("Expected one rectangular wire and one circular through hole");
    return end;
}
}  // namespace
Parameters plateProfile(const Solid &solid) {
    if (!solid.shape || solid.shape->IsNull())
        throw std::invalid_argument("Missing OCCT solid");
    try {
        std::vector<End> ends;
        for (TopExp_Explorer it(*solid.shape, TopAbs_FACE); it.More(); it.Next()) {
            auto &face = TopoDS::Face(it.Current());
            BRepAdaptor_Surface s(face);
            if (s.GetType() == GeomAbs_Plane && std::abs(s.Plane().Axis().Direction().Z()) > 1 - 1e-10)
                ends.push_back(profile(face));
        }
        if (ends.size() != 2)
            throw std::invalid_argument("Expected two plate end profiles");
        if (ends[0].z > ends[1].z)
            std::swap(ends[0], ends[1]);
        auto &a = ends[0];
        auto &b = ends[1];
        if (std::abs(a.z) > 1e-7 || b.z <= 1e-7 || std::abs(a.width - b.width) > 1e-7 || std::abs(a.length - b.length) > 1e-7 ||
            std::hypot(a.hole.x - b.hole.x, a.hole.y - b.hole.y) > 1e-7 || std::abs(a.hole.radius - b.hole.radius) > 1e-7)
            throw std::invalid_argument("Mismatched Z profiles");
        return {Base::Block, a.length, a.width, b.z, 25, {a.hole}};
    } catch (const Standard_Failure &e) {
        throw std::runtime_error("OCCT contour read failed");
    }
}
}  // namespace cad
