#pragma once
#include "FEModel.h"
#include "StepAnalysis.h"
#include <filesystem>
#include <fstream>
#include <iomanip>
namespace fs = std::filesystem;
inline void writeDeck(fs::path path, const FEModel &m) {
    std::ofstream out(path);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    const bool plate = m.mesh.elements.at(0).formulation == ElementFormulation::C3D4;
    out << std::setprecision(17) << "*Heading\nCAEStudio " << (plate ? "B" : "A") << ", mm N MPa\n*Node\n";
    for (auto &n : m.mesh.nodes)
        out << n.id << ", " << n.coordinates[0] << ", " << n.coordinates[1] << ", " << n.coordinates[2] << "\n";
    out << "*Element, type=" << (plate ? "C3D4" : "C3D8") << ", elset=PLATE\n";
    for (auto &e : m.mesh.elements) {
        out << e.id;
        for (auto node : e.nodeIds)
            out << ", " << node;
        out << "\n";
    }
    out << "*Nset, nset=FIXED\n";
    for (auto id : m.mesh.nodeSets.at("XMin"))
        out << id << "\n";
    if (plate) {
        out << "*Surface, type=ELEMENT, name=ENDLOAD\n";
        for (auto f : m.surfaces.at("XMax"))
            out << f.elementId << ", S" << f.number << "\n";
    } else {
        out << "*Nset, nset=DRIVEN\n";
        for (auto id : m.mesh.nodeSets.at("XMax"))
            out << id << "\n";
    }
    out << "*Solid Section, elset=PLATE, material=STEEL\n,\n*Material, name=STEEL\n*Elastic\n210000., " << (plate ? "0.3" : "0.")
        << "\n"
           "*Step, name=Static-1, nlgeom=NO\n*Static\n1., 1.\n*Boundary\nFIXED, 1, 3, 0.\n";
    out << (plate ? "*Dsload\nENDLOAD, P, 1.\n" : "DRIVEN, 1, 1, 0.1\n");
    out << "*Output, field\n*Node Output\nU, RF\n*Element Output, position=INTEGRATION POINTS\nS, E\n*End Step\n";
    out.close();
}
inline void exportFields(fs::path path, const FEModel &m, const FieldResultFrame &f) {
    std::ofstream out(path);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out << std::setprecision(17);
    for (std::size_t i = 0; i < m.mesh.nodes.size(); ++i)
        for (auto name : {"U", "RF"}) {
            const auto &v = name[0] == 'U' ? f.nodal.displacements : f.nodal.reactions;
            out << name << "," << m.mesh.nodes[i].id << ",0";
            for (int d = 0; d < 3; ++d)
                out << "," << v.at(3 * i + d);
            out << "\n";
        }
    for (std::size_t i = 0; i < m.mesh.elements.size(); ++i) {
        // Abaqus numbers the brick points with the first natural coordinate varying fastest.
        constexpr int abaqusIp[] = {1, 2, 4, 3, 5, 6, 8, 7};
        auto &points = f.material.integrationPoints.at(i);
        for (std::size_t g = 0; g < points.size(); ++g) {
            out << "S," << m.mesh.elements[i].id << "," << abaqusIp[g];
            for (double v : points[g].stress)
                out << "," << v;
            out << "\n";
        }
    }
}
