#pragma once
#include "ElementFace.h"
#include "Part.h"
namespace cae {
inline constexpr const char *sides[] = {"XMin", "XMax", "YMin", "YMax", "ZMin", "ZMax"};
struct PartMesh {
    MeshData mesh;
    std::map<std::string, Surface> surfaces;
    double volume = 0, minVolume = 0, maxAspect = 0;
};
struct SeedPreview {
    int nx, ny, nz, holeEdges;
    std::size_t elements;
};
SeedPreview previewBlock(const cad::Parameters &p, double seed);
SeedPreview previewPlate(const cad::Parameters &p, double seed, double chord);
PartMesh plateMesh(const cad::Solid &solid, double seed, double chord);
PartMesh blockMesh(const cad::Parameters &part, double seed);
}  // namespace cae
