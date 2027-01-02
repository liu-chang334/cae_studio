#pragma once
#include <array>
#include <memory>
#include <vector>

class TopoDS_Shape;

namespace cad {
enum class Base { Block, Cylinder, Sphere };

struct Hole {
    double x, y, radius;
};

struct Parameters {
    Base base = Base::Block;
    double length = 100, width = 50, height = 30, radius = 25;
    std::vector<Hole> holes;
};

using Point = std::array<double, 3>;
struct Face {
    int region = -1;  // XMin, XMax, YMin, YMax, ZMin, ZMax, Hole
    double area;
    std::vector<Point> points;
    std::vector<std::array<int, 3>> triangles;
};

// 精确实体与显示用三角片独立保存，面索引只在本次重建内有效。
struct Solid {
    std::shared_ptr<const TopoDS_Shape> shape;
    double volume, area;
    Point center;
    std::vector<Face> faces;
    std::vector<std::vector<Point>> edges;
};

// 构造失败抛出 std::runtime_error，不修改原实体。
Solid build(const Parameters &parameters);
Parameters plateProfile(const Solid &solid);
}  // namespace cad
