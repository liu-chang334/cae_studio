#include "AbaqusInpReader.h"
#include "AnalysisProblemBuilder.h"
#include "C3D10Element.h"
#include "C3D4Element.h"
#include "C3D8Element.h"
#include "DisplacementResultIO.h"
#include "ElasticResultIO.h"
#include "FEModel.h"
#include "LinearStaticSolver.h"
#include "PardisoSolver.h"
#include "StepResultIO.h"
#include "vtkBuilder.h"
#include "vtkScene.h"

#include <QFile>
#include <QImage>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <vtkActor.h>
#include <vtkActor2DCollection.h>
#include <vtkActorCollection.h>
#include <vtkAlgorithmOutput.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkCellType.h>
#include <vtkCommand.h>
#include <vtkDataArray.h>
#include <vtkDoubleArray.h>
#include <vtkLabelPlacementMapper.h>
#include <vtkNew.h>
#include <vtkPlane.h>
#include <vtkPlaneCollection.h>
#include <vtkPointData.h>
#include <vtkPointSetToLabelHierarchy.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkPolyDataMapper2D.h>
#include <vtkProperty2D.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkScalarBarActor.h>
#include <vtkScalarsToColors.h>
#include <vtkStringArray.h>
#include <vtkTextProperty.h>
#include <vtkTypeInt64Array.h>
#include <vtkUnsignedCharArray.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <map>
#include <numeric>
#include <stdexcept>

namespace {

void expect(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

void checkResults() {
    QTemporaryDir directory;
    expect(directory.isValid(), "Could not create result test directory");
    const QByteArray fingerprint = "test-fingerprint";
    const auto path = directory.filePath(QStringLiteral("job.displacement.csv"));

    vtkNew<vtkUnstructuredGrid> grid;
    vtkNew<vtkPoints> points;
    points->InsertNextPoint(0.0, 0.0, 0.0);
    points->InsertNextPoint(1.0, 0.0, 0.0);
    grid->SetPoints(points);
    vtkNew<vtkTypeInt64Array> nodeIds;
    nodeIds->SetName("NodeIds");
    nodeIds->SetNumberOfComponents(1);
    nodeIds->InsertNextValue(7);
    nodeIds->InsertNextValue(42);
    grid->GetPointData()->AddArray(nodeIds);

    expect(vtkBuilder::setDisplacements(grid, {3.0, 4.0, 0.0, 0.0, 0.0, -2.0}), "Could not display the single-frame result");
    QString error;
    if (!DisplacementResultIO::save(path, grid, fingerprint, error))
        throw std::runtime_error("Could not write the single-frame result: " + error.toStdString());
    const auto legacy = DisplacementResultIO::load(path, grid, fingerprint);
    expect(legacy.success() && legacy.frames.size() == 1 &&
               legacy.frames[0].displacements == linalg::VectorX{3.0, 4.0, 0.0, 0.0, 0.0, -2.0},
           "The original single-frame result did not round-trip");

    MeshData mesh;
    mesh.nodes = {{42, {1.0, 0.0, 0.0}}, {7, {0.0, 0.0, 0.0}}};
    const std::vector<DisplacementFrame> frames{
        {0.0, {0, 0, 0, 0, 0, 0}}, {0.25, {1, 2, 3, 4, 5, 6}}, {0.5, {-1, -2, -3, -4, -5, -6}}};
    if (!DisplacementResultIO::saveHistory(path, mesh, frames, fingerprint, error))
        throw std::runtime_error("Could not write displacement history: " + error.toStdString());
    const auto history = DisplacementResultIO::load(path, grid, fingerprint);
    expect(history.success() && history.frames.size() == frames.size(), "Displacement history did not round-trip");
    for (std::size_t i = 0; i < history.frames.size(); ++i) {
        expect(history.frames[i].time == frames[i].time, "History frame time changed on disk");
        const auto &u = frames[i].displacements;
        expect(history.frames[i].displacements == linalg::VectorX{u[3], u[4], u[5], u[0], u[1], u[2]},
               "Displacements were not reordered by node ID");
    }
    auto *originalMagnitude = grid->GetPointData()->GetArray("DisplacementMagnitude");
    const auto originalTime = originalMagnitude->GetMTime();
    expect(vtkBuilder::setDisplacements(grid, history.frames[1].displacements), "Could not display the intermediate frame");
    expect(grid->GetPointData()->GetArray("DisplacementMagnitude") == originalMagnitude &&
               originalMagnitude->GetMTime() > originalTime,
           "Changing frames replaced or did not update the contour array");
    expect(grid->GetPointData()->GetVectors()->GetComponent(0, 0) == 4.0 &&
               grid->GetPointData()->GetArray("DisplacementY")->GetComponent(1, 0) == 2.0,
           "The intermediate frame did not update the displayed displacements");
    vtkScene scene;
    scene.setMesh(grid, false);
    expect(scene.setContour("DisplacementX", "U1"), "Could not show frame displacement contour");
    auto *bars = scene.renderer()->GetActors2D();
    bars->InitTraversal();
    auto *bar = vtkScalarBarActor::SafeDownCast(bars->GetNextActor2D());
    expect(bar && !bar->GetUseCustomLabels(), "Expected a scalar bar for the nonconstant frame");
    const auto *range = bar->GetLookupTable()->GetRange();
    expect(range[0] == 1.0 && range[1] == 4.0, "Scalar bar did not use the current frame range");
    expect(vtkBuilder::setDisplacements(grid, history.frames[2].displacements) && scene.setContour("DisplacementX", "U1"),
           "Could not show the next displacement frame");
    range = bar->GetLookupTable()->GetRange();
    expect(range[0] == -4.0 && range[1] == -1.0, "Scalar bar did not update to the next frame limits");
    expect(vtkBuilder::setDisplacements(grid, history.frames[0].displacements) && scene.setContour("DisplacementX", "U1"),
           "Could not show constant initial displacement");
    expect(bar->GetUseCustomLabels() && bar->GetCustomLabels()->GetNumberOfTuples() == 1 && bar->GetCustomLabels()->GetValue(0) == 0.0,
           "Scalar bar should display the exact value for the constant frame");
    expect(!DisplacementResultIO::load(path, grid, "different-fingerprint").success(), "History accepted a different INP fingerprint");

    auto invalid = frames;
    invalid.back().displacements[0] = std::numeric_limits<double>::infinity();
    expect(!DisplacementResultIO::saveHistory(path, mesh, invalid, fingerprint, error), "History saved an invalid displacement");
    expect(DisplacementResultIO::load(path, grid, fingerprint).success(), "A failed save replaced the previous results");

    QFile file(path);
    expect(file.open(QIODevice::ReadWrite), "Could not open history for a truncation test");
    const auto data = file.readAll();
    expect(file.resize(data.lastIndexOf('\n', data.size() - 2) + 1), "Could not truncate the last node record");
    file.close();
    expect(!DisplacementResultIO::load(path, grid, fingerprint).success(), "A truncated displacement history was accepted");
}

void checkNodalResults() {
    FEModel model;
    const std::array<std::array<double, 3>, 8> cube{
        {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}}};
    std::map<std::array<double, 3>, MeshId> idsByPosition;
    for (int block = 0; block < 2; ++block) {
        const MeshId id = 41 + 37 * block;
        MeshElement element{id, {}, CellTopology::HEXAHEDRON, ElementFormulation::C3D8};
        for (auto coordinates : cube) {
            coordinates[0] += block;
            const MeshId nextId = 1007 + 13 * static_cast<MeshId>(model.mesh.nodes.size());
            const auto [entry, inserted] = idsByPosition.try_emplace(coordinates, nextId);
            if (inserted)
                model.mesh.nodes.push_back({entry->second, coordinates});
            element.nodeIds.push_back(entry->second);
        }
        const auto material = "material-" + std::to_string(id);
        model.matDatabase.materials.push_back({material, IsotropicElasticData{1000.0 * (block + 1), 0.25}});
        model.matDatabase.assignMaterial(id, material);
        model.mesh.elements.push_back(std::move(element));
    }
    constexpr MeshId isolatedId = 999;
    model.mesh.nodes.push_back({isolatedId, {3.0, 0.0, 0.0}});
    AnalysisProblemBuilder analysis(model);
    linalg::VectorX displacements(analysis.globalDofCount());
    for (const auto &node : model.mesh.nodes) {
        const auto &[x, y, z] = node.coordinates;
        const auto dof = analysis.globalDofIndex(node.id, 1);
        displacements[dof] = 0.1 + 0.01 * x + 0.04 * y - 0.05 * z;
        displacements[dof + 1] = -0.02 * y + 0.06 * z;
        displacements[dof + 2] = 0.03 * z + 0.01 * x * y;
    }
    const auto expectedFields = [](double x, double y) -> vtkBuilder::NodalFieldValues {
        return {0.01, -0.02, 0.03, 0.04, -0.05 + 0.01 * y, 0.06 + 0.01 * x, 16.0, -8.0, 32.0, 16.0, -20.0 + 4.0 * y, 24.0 + 4.0 * x};
    };
    auto system = std::get<RawLinearSystem>(analysis.build(AnalysisStep{}));
    system.prescribedValues.assign(displacements.begin(), displacements.end());
    LinearStaticSolver solver;
    const auto solution = solver.solve(system);
    expect(solution.elasticFrame && solution.elasticFrame->integrationPoints.size() == 2 &&
               solution.elasticFrame->integrationPoints.front().size() == 8,
           "Static solver did not capture the C3D8 states");

    // 节点和单元都重排。共享面位于 x = 1，其应力是两侧材料外推值的平均。
    auto displayMesh = model.mesh;
    std::reverse(displayMesh.nodes.begin(), displayMesh.nodes.end());
    std::reverse(displayMesh.elements.begin(), displayMesh.elements.end());
    const auto result = vtkBuilder{}.buildResults(displayMesh, analysis, solution);
    const auto modelGrid = vtkBuilder{}.build(model.mesh);
    expect(result.success() && modelGrid.success(), "Could not build the nodal result and model grids");
    for (std::size_t component = 0; component < vtkBuilder::nodalFieldNames.size(); ++component) {
        const auto *name = vtkBuilder::nodalFieldNames[component];
        auto *field = result.grid->GetPointData()->GetArray(name);
        expect(field && field->GetNumberOfTuples() == result.grid->GetNumberOfPoints() && !result.grid->GetCellData()->GetArray(name),
               "Nodal result is missing or attached to cells");
        for (vtkIdType point = 0; point < field->GetNumberOfTuples(); ++point) {
            const auto &node = displayMesh.nodes[static_cast<std::size_t>(point)];
            const double value = field->GetComponent(point, 0);
            if (node.id == isolatedId) {
                expect(std::isnan(value), "Isolated node received an element result");
                continue;
            }
            const auto &[x, y, z] = node.coordinates;
            const double stressFactor = 1.0 + 0.5 * x;
            const double expected = (component < 6 ? 1.0 : stressFactor) * expectedFields(x, y)[component];
            expect(std::abs(value - expected) < 1e-10, "Incorrect extrapolated or shared nodal field");
        }
    }
    QTemporaryDir directory;
    expect(directory.isValid(), "Could not create element result test directory");
    const auto path = directory.filePath(QStringLiteral("job.displacement.csv"));
    const QByteArray fingerprint = "element-test-fingerprint";
    QString error;
    expect(DisplacementResultIO::save(path, model.mesh, solution.displacements, fingerprint, error),
           "Could not save static displacement from the solver");
    const auto single = DisplacementResultIO::load(path, modelGrid.grid, fingerprint);
    expect(single.success() && single.frames[0].displacements == displacements, "Could not reload static displacement");
    const auto paths = ElasticResultPaths::forDisplacement(path);
    const auto staticHash = DisplacementResultIO::fingerprint(path, error);
    if (!ElasticResultIO::save(paths, model.mesh, {*solution.elasticFrame}, staticHash, error))
        throw std::runtime_error("Could not save static elastic CSV: " + error.toStdString());
    const auto staticNodal = ElasticResultIO::loadNodal(paths, model.mesh, single.frames, staticHash, error);
    expect(staticNodal.size() == 1 && std::abs(staticNodal.front()[1][6] - 24.0) < 1e-10, "The static shared node did not round-trip");

    const std::vector<DisplacementFrame> frames{{0.0, linalg::VectorX(displacements.size())}, {0.2, displacements}};
    system.prescribedValues.assign(displacements.size(), 0.0);
    const auto &zero = solver.solve(system);
    expect(zero.elasticFrame.has_value(), "Static solver did not capture the unloaded state");
    std::vector<ElasticResultFrame> elasticFrames{*zero.elasticFrame, *solution.elasticFrame};
    elasticFrames[1].time = frames[1].time;
    expect(DisplacementResultIO::saveHistory(path, model.mesh, frames, fingerprint, error), "Could not save nodal test history");
    const auto history = DisplacementResultIO::load(path, modelGrid.grid, fingerprint);
    expect(history.success() && history.frames.size() == 2, "Could not reload nodal test history");
    const auto historyHash = DisplacementResultIO::fingerprint(path, error);
    expect(historyHash != staticHash && ElasticResultIO::loadNodal(paths, model.mesh, history.frames, historyHash, error).empty(),
           "A newer displacement run accepted stale elastic CSVs");
    if (!ElasticResultIO::save(paths, model.mesh, elasticFrames, historyHash, error))
        throw std::runtime_error("Could not write solver snapshots as elastic history: " + error.toStdString());
    const auto nodal = ElasticResultIO::loadNodal(paths, model.mesh, history.frames, historyHash, error);
    if (nodal.size() != history.frames.size())
        throw std::runtime_error("Could not reload elastic history: " + error.toStdString());
    expect(std::isnan(nodal[1].back().front()), "An isolated node did not round-trip as missing");
    for (std::size_t frameIndex = 0; frameIndex < history.frames.size(); ++frameIndex) {
        const auto &expected = elasticFrames[frameIndex];
        for (std::size_t cell = 0; cell < model.mesh.elements.size(); ++cell) {
            const auto states = ElasticResultIO::loadIntegrationPoints(paths, model.mesh.elements[cell], history.frames, frameIndex,
                                                                       historyHash, error);
            expect(states.size() == expected.integrationPoints[cell].size(), "The indexed frame did not return the element points");
            for (std::size_t gp = 0; gp < states.size(); ++gp) {
                expect(states[gp].strain == expected.integrationPoints[cell][gp].strain &&
                           states[gp].stress == expected.integrationPoints[cell][gp].stress,
                       "Integration-point state changed on disk");
            }
        }
    }
    auto invalid = elasticFrames;
    invalid.back().integrationPoints.back().pop_back();
    expect(!ElasticResultIO::save(paths, model.mesh, invalid, historyHash, error), "Saved a partial element state");
    expect(ElasticResultIO::loadNodal(paths, model.mesh, history.frames, historyHash, error).size() == history.frames.size(),
           "Failed result export overwrote the valid cache");
    const auto otherPaths = ElasticResultPaths::forDisplacement(directory.filePath(QStringLiteral("other.displacement.csv")));
    expect(ElasticResultIO::save(otherPaths, model.mesh, elasticFrames, historyHash, error),
           "Could not create a second elastic cache batch");
    const ElasticResultPaths mixed{paths.nodes, otherPaths.integrationPoints};
    expect(
        ElasticResultIO::loadNodal(mixed, model.mesh, history.frames, historyHash, error).empty() &&
            ElasticResultIO::loadIntegrationPoints(mixed, model.mesh.elements.front(), history.frames, 1, historyHash, error).empty(),
        "A partial replacement mixed different elastic cache batches");

    const auto &atRest = nodal[0];
    const auto &atLoad = nodal[1];
    expect(vtkBuilder::setNodalFields(modelGrid.grid, atLoad), "Could not show the loaded frame");
    auto *stress = modelGrid.grid->GetPointData()->GetArray("Stress11");
    expect(stress && std::abs(stress->GetComponent(1, 0) - 24.0) < 1e-10, "Incorrect stress at the shared node in the loaded frame");
    const auto before = stress->GetMTime();
    expect(vtkBuilder::setNodalFields(modelGrid.grid, atRest), "Could not return to the initial frame");
    expect(modelGrid.grid->GetPointData()->GetArray("Stress11") == stress && stress->GetMTime() > before &&
               stress->GetComponent(0, 0) == 0.0 && stress->GetComponent(1, 0) == 0.0,
           "Returning to the initial frame did not clear the previous stress");
    QFile points(paths.integrationPoints);
    expect(points.open(QIODevice::ReadWrite) && points.resize(points.size() - 1), "Could not truncate the integration-point index");
    points.close();
    expect(ElasticResultIO::loadNodal(paths, model.mesh, history.frames, historyHash, error).empty(),
           "An incomplete integration-point CSV was accepted");
}

void checkSection(vtkUnstructuredGrid *grid) {
    const auto count = grid->GetNumberOfPoints();
    const auto cells = grid->GetNumberOfCells();
    auto *points = grid->GetPoints();
    vtkNew<vtkUnstructuredGrid> display;
    display->ShallowCopy(grid);
    std::vector<double> u(3 * count, 0.0);
    for (vtkIdType i = 0; i < count; ++i)
        u[3 * i + 2] = grid->GetPoint(i)[2];
    expect(vtkBuilder::setDisplacements(display, u), "Missing section test displacement");
    vtkScene scene;
    scene.setMesh(display);
    expect(!scene.setSectionPlane(SectionPlane{{}, {}}), "Accepted zero section normal");
    const SectionPlane plane{{0, 0, 0.35}, {0, 0, -1}};
    expect(scene.setSectionPlane(plane), "Could not enable section");
    auto *actors = scene.renderer()->GetActors();
    actors->InitTraversal();
    auto *surface = actors->GetNextActor()->GetMapper();
    auto *edges = actors->GetNextActor()->GetMapper();
    auto *actor = actors->GetNextActor();
    auto *cap = actor ? vtkPolyDataMapper::SafeDownCast(actor->GetMapper()) : nullptr;
    expect(cap && surface->GetNumberOfClippingPlanes() == 1 && edges->GetNumberOfClippingPlanes() == 1,
           "Missing cap or unclipped mesh edges");
    auto *clip = surface->GetClippingPlanes()->GetItem(0);
    expect(clip->EvaluateFunction(0, 0, 0) > 0 && clip->EvaluateFunction(0, 0, 1) < 0, "Wrong retained side");
    expect(scene.setContour("DisplacementZ", "U3", false) && cap->GetScalarVisibility() &&
               cap->GetLookupTable() == surface->GetLookupTable(), "Section color scale is inconsistent");
    for (const double scale : {0.0, 1.0, 0.0}) {
        expect(scene.setDeformation(scale), "Could not deform section");
        cap->Update();
        auto *cut = cap->GetInput();
        auto *ids = cut->GetCellData()->GetArray("ElementIds");
        auto *field = cut->GetPointData()->GetArray("DisplacementZ");
        expect(cut->GetNumberOfPolys() >= cells && ids && field, "Missing section polygons, source IDs or field");
        for (vtkIdType i = 0; i < cut->GetNumberOfPoints(); ++i) {
            expect(std::abs(cut->GetPoint(i)[2] - 0.35) < 1e-6, "Section left its plane");
            expect(std::abs(field->GetTuple1(i) - 0.35 / (1.0 + scale)) < 1e-6, "Section did not interpolate current field");
        }
    }
    scene.clearContour();
    expect(!cap->GetScalarVisibility(), "Stale section contour");
    expect(scene.setSectionPlane(SectionPlane{plane.origin, {0, 0, 1}}) && clip->EvaluateFunction(0, 0, 1) > 0,
           "Reversing the section did not change sides");
    scene.faceSection();
    expect(scene.renderer()->GetActiveCamera()->GetDirectionOfProjection()[2] > 0.9999, "Camera faces the wrong cut side");
    expect(scene.setSectionPlane(SectionPlane{{0.5, 0, 0}, {-1, -1, -1}}), "Oblique section failed");
    cap->Update();
    expect(cap->GetInput()->GetNumberOfPolys() > 0, "Oblique plane produced no section");
    for (vtkIdType i = 0; i < cap->GetInput()->GetNumberOfPoints(); ++i) {
        const auto *p = cap->GetInput()->GetPoint(i);
        expect(std::abs(p[0] + p[1] + p[2] - 0.5) < 1e-6, "Oblique section has stale points");
    }
    expect(scene.setSectionPlane(std::nullopt) && scene.renderer()->GetActors()->GetNumberOfItems() == 2 &&
               !surface->GetNumberOfClippingPlanes() && !edges->GetNumberOfClippingPlanes() &&
               display->GetPoints() == points && display->GetNumberOfCells() == cells, "Section did not restore original mesh");
}

void checkSectionOnInterface() {
    MeshData mesh;
    for (int z = 0; z <= 2; ++z) {
        const double h = z;
        mesh.nodes.push_back({4 * z + 1, {0, 0, h}});
        mesh.nodes.push_back({4 * z + 2, {1, 0, h}});
        mesh.nodes.push_back({4 * z + 3, {1, 1, h}});
        mesh.nodes.push_back({4 * z + 4, {0, 1, h}});
    }
    mesh.elements = {{901, {1,2,3,4,5,6,7,8}, CellTopology::HEXAHEDRON},
                     {902, {5,6,7,8,9,10,11,12}, CellTopology::HEXAHEDRON}};
    vtkScene scene;
    scene.setMesh(vtkBuilder{}.build(mesh).grid);
    for (double sign : {-1.0, 1.0}) {
        expect(scene.setSectionPlane(SectionPlane{{0, 0, 1}, {0, 0, sign}}), "Failed to cut at interface");
        auto *actors = scene.renderer()->GetActors();
        actors->InitTraversal();
        actors->GetNextActor();
        actors->GetNextActor();
        auto *cap = vtkPolyDataMapper::SafeDownCast(actors->GetNextActor()->GetMapper());
        cap->Update();
        auto *ids = cap->GetInput()->GetCellData()->GetArray("ElementIds");
        expect(ids && ids->GetNumberOfTuples() == 1 && ids->GetTuple1(0) == (sign < 0 ? 901 : 902),
               "Cut on a shared face reported the discarded cell");
    }
}

void renderSection(const char *path, const QString &output) {
    const auto model = AbaqusInpReader{}.read(path);
    expect(model.success(), "Invalid preview mesh");
    auto grid = vtkBuilder{}.build(model.model.mesh).grid;
    vtkScene scene;
    vtkNew<vtkRenderWindow> window;
    window->SetOffScreenRendering(1);
    window->SetSize(960, 600);
    window->SetMultiSamples(4);
    window->AddRenderer(scene.renderer());
    scene.setMesh(grid);
    auto *camera = scene.renderer()->GetActiveCamera();
    camera->SetPosition(6, -8, 5);
    camera->SetFocalPoint(0, 0, 0);
    camera->SetViewUp(0, 0, 1);
    camera->ParallelProjectionOn();
    scene.resetCamera();
    camera->Zoom(1.35);
    double center[3];
    grid->GetCenter(center);
    scene.setSectionPlane(SectionPlane{{center[0], center[1], center[2]}, {-0.6, 0.2, -1}});
    auto save = [&](const QString &file) {
        window->Render();
        vtkNew<vtkUnsignedCharArray> pixels;
        window->GetRGBACharPixelData(0, 0, 959, 599, 0, pixels);
        const QImage image(pixels->GetPointer(0), 960, 600, QImage::Format_RGBA8888);
        expect(image.mirrored().convertToFormat(QImage::Format_RGB888).save(file), "Preview write failed");
    };
    save(output + ".png");
    expect(scene.pickElement(480, 300).has_value(), "Could not pick the cut surface");
    scene.clearHighlight();
    const auto result = solveSteps(model.model, LinearStaticConstraintMethod::Reduction);
    const auto &frame = result.front().frames.at(0);
    expect(vtkBuilder::setDisplacements(grid, frame.nodal.displacements) && scene.setDeformation(0.5) &&
               scene.setContour("DisplacementMagnitude", "U", false), "Could not show section result");
    scene.setSectionPlane(SectionPlane{{center[0], center[1], center[2]}, {-0.1, 0.55, -1}});
    save(output + "-result.png");
    scene.setSectionPlane(std::nullopt);
    save(output + "-restored.png");
}

void checkC3D8RAndC3D4() {
    QTemporaryDir directory;
    expect(directory.isValid(), "Could not create C3D8R/C3D4 test directory");
    QFile input(directory.filePath(QStringLiteral("solids.inp")));
    expect(input.open(QIODevice::WriteOnly), "Could not create C3D8R/C3D4 input");
    const QByteArray deck = R"inp(*Node
1, 0, 0, 0
2, 1, 0, 0
3, 1, 1, 0
4, 0, 1, 0
5, 0, 0, 1
6, 1, 0, 1
7, 1, 1, 1
8, 0, 1, 1
9, 2, 0, 0
10, 3, 0, 0
11, 2, 1, 0
12, 2, 0, 1
*Element, type=C3D8R, elset=Brick
41, 1, 2, 3, 4, 5, 6, 7, 8
*Element, type=c3d4, elset=Tetra
42, 9, 10, 11, 12
*Nset, nset=All
1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12
*Nset, nset=Base
1, 2, 3, 4, 9, 10, 11
*Nset, nset=Top
5, 6, 7, 8
*Material, name=Solid
*Elastic
1000, 0.25
*Density
6
*Solid Section, elset=Brick, material=Solid
*Solid Section, elset=Tetra, material=Solid
*Boundary
All, 1, 2
Base, 3, 3
*Step, name=Compression
*Static
*Cload
Top, 3, -3
12, 3, -2
*Output, field
*Node Output
U, RF
*Element Output
S, E
*End Step
)inp";
    expect(input.write(deck) == deck.size(), "Could not write C3D8R/C3D4 input");
    input.close();
    const auto read = AbaqusInpReader{}.read(input.fileName().toStdWString());
    if (!read.success())
        throw std::runtime_error("C3D8R/C3D4 import failed: " + read.error);
    const auto &model = read.model;
    const auto &mesh = model.mesh;
    expect(mesh.elements.size() == 2 && mesh.elements[0].formulation == ElementFormulation::C3D8R &&
               mesh.elements[1].formulation == ElementFormulation::C3D4,
           "Input did not preserve both element formulations");

    const auto near = [](double value, double expected) { return std::abs(value - expected) < 1e-9; };
    const AnalysisProblemBuilder builder(model);
    const auto &brick = dynamic_cast<const C3D8Element &>(builder.element(1));
    const auto &tetra = dynamic_cast<const C3D4Element &>(builder.element(2));
    const auto brickMass = brick.computeConsistentMass();
    expect(near(brickMass(0, 0), 6.0 / 27) && near(brickMass(0, 3), 3.0 / 27) && brickMass(0, 1) == 0.0,
           "C3D8R did not use full mass integration");
    expect(near(brick.volume(), 1.0) && near(tetra.volume(), 1.0 / 6.0), "Incorrect brick or tetrahedron volume");

    const auto results = solveSteps(model, LinearStaticConstraintMethod::Reduction);
    const auto &frame = results.at(0).frames.back();
    for (const MeshId nodeId : {5, 6, 7, 8, 12})
        expect(near(frame.nodal.displacements.at(builder.globalDofIndex(nodeId, 3)), -0.01), "Incorrect constant-strain displacement");
    for (const auto &points : frame.material.integrationPoints)
        expect(points.size() == 1 && near(points[0].strain[2], -0.01) && near(points[0].stress[2], -12.0),
               "Incorrect one-point strain or stress");
    for (const auto &node : frame.material.nodes)
        expect(near(node[2], -0.01) && near(node[8], -12.0), "Incorrect constant nodal strain or stress");

    const auto grid = vtkBuilder{}.build(mesh);
    expect(grid.success() && grid.grid->GetCellType(0) == VTK_HEXAHEDRON && grid.grid->GetCellType(1) == VTK_TETRA &&
               vtkBuilder::setNodalFields(grid.grid, frame.material.nodes, results[0].fields),
           "New element results could not populate the VTK grid");
    checkSection(grid.grid);
    QString error;
    const auto fingerprint = DisplacementResultIO::fingerprint(input.fileName(), error);
    const auto csv = ElasticResultPaths::forDisplacement(directory.filePath(QStringLiteral("solids.displacement.csv")));
    expect(ElasticResultIO::save(csv, mesh, {frame.material}, fingerprint, error), "Could not save one-point CSV results");
    for (const auto &element : mesh.elements)
        expect(ElasticResultIO::loadIntegrationPoints(csv, element, {frame.nodal}, 0, fingerprint, error).size() == 1,
               "One-point CSV results did not round-trip");

    auto nonlinear = model;
    auto &database = nonlinear.matDatabase;
    expect(database.assignMaterial(41, "Solid") && !database.assignMaterial(41, "Other") && database.materialNameFor(41) == "Solid",
           "Repeated or conflicting material assignment changed the original material");
    database.materials[0].plasticity = MisesPlasticityData{{{5.0, 0.0}, {15.0, 0.1}}};
    const auto plastic = solveSteps(nonlinear, LinearStaticConstraintMethod::Reduction);
    for (const MeshId nodeId : {7, 12})
        expect(plastic[0].frames.back().nodal.displacements.at(builder.globalDofIndex(nodeId, 3)) < -0.01,
               "New element did not capture yielding");

    const auto readProcedure = [&](const QByteArray &procedure) {
        auto modified = deck;
        modified.replace("*Static", procedure);
        QFile file(directory.filePath(QStringLiteral("procedure.inp")));
        expect(file.open(QIODevice::WriteOnly) && file.write(modified) == modified.size(), "Could not write procedure input");
        file.close();
        return AbaqusInpReader{}.read(file.fileName().toStdWString());
    };
    const auto staticRead = readProcedure("*Static\n0.1, 2, 0.001, 0.5");
    expect(staticRead.success() && staticRead.model.steps.size() == 1, "Static time data import failed");
    const auto &staticStep = staticRead.model.steps.front();
    const auto &increments = std::get<StaticStep>(staticStep.parameters);
    expect(staticStep.duration == 2.0 && increments.initialIncrement == 0.1 && increments.minimumIncrement == 0.001 &&
               increments.maximumIncrement == 0.5,
           "Static duration or increment limits were lost during import");
    expect(!readProcedure("*Dynamic, Explicit").success(), "Accepted a missing explicit duration");
    expect(!readProcedure("*Dynamic, Explicit\n, 0.002\n, 0.003").success(), "Accepted duplicate explicit time data");
    auto dynamicRead = readProcedure("*Dynamic, Explicit, Direct User Control\n0.0001, 0.002");
    auto &dynamics = dynamicRead.model;
    expect(dynamicRead.success() && dynamics.steps.size() == 1, "Explicit dynamics import failed");
    auto &dynamicStep = dynamics.steps.front();
    expect(dynamicStep.type() == AnalysisType::ExplicitDynamics && near(dynamicStep.duration, 0.002) &&
               std::get<ExplicitDynamicsStep>(dynamicStep.parameters).timeIncrement == 0.0001,
           "Explicit duration or direct time increment was lost during import");
    dynamicStep.duration = 0.001;
    AnalysisProblemBuilder dynamicBuilder(dynamics);
    const auto &mass = std::get<ExplicitDynamicsProblem>(dynamicBuilder.build(dynamicStep)).lumpedMass;
    for (std::size_t dof = 0; dof < mass.size(); ++dof)
        expect(near(mass[dof], dof < 24 ? 0.75 : 0.25), "Incorrect brick or tetrahedron lumped mass");
    const auto dynamicResults = solveSteps(dynamics, LinearStaticConstraintMethod::Reduction);
    const auto &last = dynamicResults[0].frames.back();
    expect(near(last.nodal.time, 0.001) && near(dynamicResults[0].frames.at(1).nodal.time, 0.0001),
           "Explicit solver did not use the edited duration and imported increment");
    for (const MeshId nodeId : {7, 12})
        expect(last.nodal.displacements.at(builder.globalDofIndex(nodeId, 3)) < 0.0, "New element did not advance in dynamics");

    // 单位立方体的 rs 模态在一个材料点没有应变，应由沙漏刚度提供恢复力。
    linalg::VectorX hourglass(brick.dofCount());
    for (std::size_t node = 0; node < brick.nodeCount(); ++node) {
        const auto &[x, y, z] = brick.nodes()[node].coordinates;
        hourglass[3 * node + 2] = (2 * x - 1) * (2 * y - 1);
    }
    auto state = brick.createState();
    brick.updateTrialState(hourglass, 0.0, state);
    expect(near(state.trial.front().fields.strain[2], 0.0), "Hourglass mode leaked into the material strain");
    state.commit();
    brick.updateTrialState(linalg::VectorX(brick.dofCount()), 0.0, state);
    state.revert();
    linalg::VectorX force;
    linalg::MatrixX tangent(0, 0);
    brick.computeTrialResponse(state, force, tangent);
    const auto stiffness = brick.computeElasticStiffness();
    expect(std::inner_product(hourglass.begin(), hourglass.end(), force.begin(), 0.0) > 0.0,
           "C3D8R hourglass mode has zero energy after reverting");
    for (std::size_t row = 0; row < force.size(); ++row) {
        double expectedForce = 0.0;
        for (std::size_t col = 0; col < force.size(); ++col) {
            expect(near(tangent(row, col), stiffness(row, col)), "C3D8R tangent omitted hourglass stiffness");
            expectedForce += stiffness(row, col) * hourglass[col];
        }
        expect(near(force[row], expectedForce), "C3D8R hourglass force is inconsistent with its tangent");
    }

    auto distorted = model;
    for (auto &node : distorted.mesh.nodes) {
        auto &[x, y, z] = node.coordinates;
        z *= 1.0 + 0.4 * x * y;
        if (node.id >= 9)
            x += 0.2 * z;
    }
    const AnalysisProblemBuilder distortedBuilder(distorted);
    const auto &distortedBrick = dynamic_cast<const C3D8Element &>(distortedBuilder.element(1));
    expect(near(distortedBrick.volume(), 1.1), "C3D8R did not integrate the distorted volume");
    linalg::VectorX warpedDisplacement(distortedBrick.dofCount());
    warpedDisplacement[3 * 4] = 1.0;  // u_x = N_5
    auto warpedState = distortedBrick.createState();
    distortedBrick.updateTrialState(warpedDisplacement, 0.0, warpedState, true);
    expect(near(warpedState.trial.front().fields.strain[0], -(0.25 + 0.4 / 12.0) / 1.1),
           "C3D8R strain was not averaged over the distorted element");
    for (const SolidElement3D *element : {&distortedBuilder.element(1), &distortedBuilder.element(2)}) {
        linalg::VectorX displacement(element->dofCount());
        for (std::size_t node = 0; node < element->nodeCount(); ++node) {
            const auto &[x, y, z] = element->nodes()[node].coordinates;
            displacement[3 * node] = 0.02 * x + 0.03 * y;
            displacement[3 * node + 1] = -0.01 * z;
            displacement[3 * node + 2] = 0.04 * x;
        }
        auto affine = element->createState();
        element->updateTrialState(displacement, 0.0, affine);
        const linalg::Vector<6> strain{0.02, 0, 0, 0.03, 0.04, -0.01};
        for (std::size_t component = 0; component < strain.size(); ++component)
            expect(near(affine.trial.front().fields.strain[component], strain[component]), "Element failed affine strain check");
        for (const auto &amplitude : affine.trialHourglassAmplitudes)
            for (double component : amplitude)
                expect(near(component, 0.0), "C3D8R hourglass corrected an affine displacement");
    }
    for (const auto &element : mesh.elements) {
        auto inverted = model;
        for (auto &node : inverted.mesh.nodes)
            if (std::find(element.nodeIds.begin(), element.nodeIds.end(), node.id) != element.nodeIds.end())
                node.coordinates[0] *= -1.0;
        bool rejected = false;
        try {
            const AnalysisProblemBuilder invalid(inverted);
        } catch (const std::domain_error &) {
            rejected = true;
        }
        expect(rejected, "New solid element accepted inverted geometry");
    }
}

void checkDeformation(vtkUnstructuredGrid *model, const FieldResultFrame &frame) {
    vtkNew<vtkUnstructuredGrid> display;
    display->ShallowCopy(model);
    expect(vtkBuilder::setDisplacements(display, frame.nodal.displacements), "Missing deformation vectors");
    vtkScene scene;
    scene.setMesh(display);
    expect(scene.setContour("Stress33", "S33"), "Could not show stress on the deformed mesh");
    auto *actors = scene.renderer()->GetActors();
    actors->InitTraversal();
    actors->GetNextActor();
    auto *edgeActor = actors->GetNextActor();
    auto *mapper = edgeActor ? vtkPolyDataMapper::SafeDownCast(edgeActor->GetMapper()) : nullptr;
    expect(mapper && mapper->GetInput()->GetNumberOfLines() > 0, "Missing quadratic element edges");
    auto *edges = mapper->GetInput();
    auto *lines = edges->GetLines();
    for (double scale : {5.0, 0.5, 1.0, 0.0}) {
        expect(scene.setDeformation(scale), "Failed to scale the mesh");
        expect(edges->GetPoints() == display->GetPoints() && lines == edges->GetLines(), "Mesh edges did not follow deformation");
        for (vtkIdType i = 0; i < model->GetNumberOfPoints(); ++i) {
            double original[3], moved[3];
            model->GetPoint(i, original);
            display->GetPoint(i, moved);
            for (int axis = 0; axis < 3; ++axis)
                expect(std::abs(moved[axis] - original[axis] - scale * frame.nodal.displacements[3 * i + axis]) < 1e-12,
                       "Scaled point did not match the original position plus the current displacement");
            expect(display->GetPointData()->GetArray("Stress33")->GetTuple1(i) == frame.material.nodes[i][8],
                   "Scaling the geometry changed the stress field");
        }
    }
    expect(display->GetPoints() == model->GetPoints(), "Zero scale did not restore the original points");
    StepResult step;
    step.frames.resize(2);
    auto &u = step.frames[1].nodal.displacements;
    u.resize(frame.nodal.displacements.size());
    expect(vtkBuilder::automaticDeformationScale(model, step, 1) == 1.0, "Zero displacement scale was not finite");
    step.frames[0].nodal.displacements = frame.nodal.displacements;
    u[0] = -0.03;
    u[1] = 0.04;
    expect(std::abs(vtkBuilder::automaticDeformationScale(model, step, 0) - 2.0) < 1e-9,
           "Time frames should share the peak vector magnitude");
    step.frames[0].frequency = 0.0;
    expect(std::abs(vtkBuilder::automaticDeformationScale(model, step, 0) - 10.0) < 1e-9,
           "Each mode should use its own scale");
    expect(scene.setDeformation(5.0) && vtkBuilder::setDisplacements(display, u) && scene.setDeformation(2.0),
           "Could not switch displacement frames");
    double moved[3];
    display->GetPoint(0, moved);
    expect(std::abs(moved[0] + 0.06) < 1e-12 && std::abs(moved[1] - 0.08) < 1e-12, "Frame displacement is stale");
    expect(!scene.setDeformation(std::numeric_limits<double>::infinity()), "Invalid scale was accepted");
    expect(vtkBuilder::setDisplacements(display, {}) && scene.setDeformation(2.0) && display->GetPoints() == model->GetPoints(),
           "Missing displacement field left a deformed mesh");
}

void checkC3D10() {
    QTemporaryDir directory;
    expect(directory.isValid(), "Could not create C3D10 test directory");
    QFile input(directory.filePath(QStringLiteral("tetrahedron.inp")));
    expect(input.open(QIODevice::WriteOnly), "Could not create C3D10 input");
    const QByteArray deck = R"inp(*Node
1, 0, 0, 0
2, 1, 0, 0
3, 0, 1, 0
4, 0, 0, 1
5, 0.5, 0, 0
6, 0.5, 0.5, 0
7, 0, 0.5, 0
8, 0, 0, 0.5
9, 0.5, 0, 0.5
10, 0, 0.5, 0.5
*Element, type=C3D10, elset=Body
42, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10
*Nset, nset=All
1, 2, 3, 4, 5, 6, 7, 8, 9, 10
*Nset, nset=Base
1, 2, 3, 5, 6, 7
*Nset, nset=Middle
8, 9, 10
*Material, name=Solid
*Elastic
1000, 0.25
*Density
6
*Solid Section, elset=Body, material=Solid
*Boundary
All, 1, 2
Base, 3, 3
Middle, 3, 3, 0.0025
*Step, name=Quadratic
*Static
*Cload
4, 3, 0.6
*Output, field
*Node Output
U, RF
*Element Output
S, E
*End Step
)inp";
    expect(input.write(deck) == deck.size(), "Could not write C3D10 input");
    input.close();
    const auto read = AbaqusInpReader{}.read(input.fileName().toStdWString());
    if (!read.success())
        throw std::runtime_error("C3D10 import failed: " + read.error);
    const auto &model = read.model;
    const auto &mesh = model.mesh;
    const auto near = [](double value, double expected) { return std::abs(value - expected) < 1e-9; };
    const AnalysisProblemBuilder analysis(model);
    const auto &element = dynamic_cast<const C3D10Element &>(analysis.element(1));
    const auto consistent = element.computeConsistentMass();
    expect(near(consistent(0, 0), 1.0 / 70) && near(consistent(12, 12), 8.0 / 105),
           "C3D10 consistent mass integrals are incorrect");
    const auto ke = element.computeElasticStiffness();
    expect(ke.rows() == 30 && ke.cols() == 30 && near(ke(0, 0), 200.0) && near(element.volume(), 1.0 / 6.0),
           "C3D10 stiffness or volume did not match the unit tetrahedron");
    for (std::size_t row = 0; row < ke.rows(); ++row)
        for (std::size_t col = 0; col < ke.cols(); ++col)
            expect(near(ke(row, col), ke(col, row)), "C3D10 stiffness was not symmetric");

    const auto results = solveSteps(model, LinearStaticConstraintMethod::Reduction);
    const auto &frame = results.at(0).frames.at(0);
    const auto &points = frame.material.integrationPoints.at(0);
    const auto freeDof = analysis.globalDofIndex(4, 3);
    expect(near(frame.nodal.displacements.at(freeDof), 0.01) && points.size() == 4 && frame.material.nodes.size() == 10,
           "C3D10 static solution did not reproduce u_z = 0.01 z^2");
    double reactionZ = 0.0;
    for (std::size_t node = 0; node < mesh.nodes.size(); ++node) {
        const double z = mesh.nodes[node].coordinates[2];
        const auto &fields = frame.material.nodes[node];
        reactionZ += frame.nodal.reactions.at(3 * node + 2);
        expect(near(fields[2], 0.02 * z) && near(fields[8], 24.0 * z), "C3D10 nodal E33 or S33 was incorrect");
    }
    const double gaussNear = (5.0 + 3.0 * std::sqrt(5.0)) / 20.0;
    expect(near(points[3].strain[2], 0.02 * gaussNear) && near(reactionZ, -0.6), "C3D10 integration point or reaction was incorrect");

    const auto grid = vtkBuilder{}.build(mesh);
    expect(grid.success() && grid.grid->GetCellType(0) == VTK_QUADRATIC_TETRA &&
               vtkBuilder::setNodalFields(grid.grid, frame.material.nodes, results[0].fields),
           "C3D10 results could not populate the quadratic tetrahedron for display");
    checkDeformation(grid.grid, frame);
    checkSection(grid.grid);
    QString error;
    const auto fingerprint = DisplacementResultIO::fingerprint(input.fileName(), error);
    const auto resultPath = directory.filePath(QStringLiteral("tetrahedron.results"));
    expect(StepResultIO::save(resultPath, mesh, results, fingerprint, error), "Could not save C3D10 step results");
    const auto reloaded = StepResultIO::load(resultPath, mesh, fingerprint, error);
    expect(reloaded.size() == 1 && reloaded[0].frames[0].material.integrationPoints[0].size() == 4 &&
               reloaded[0].frames[0].material.nodes == frame.material.nodes,
           "C3D10 step results did not round-trip");
    const auto csv = ElasticResultPaths::forDisplacement(directory.filePath(QStringLiteral("tetrahedron.displacement.csv")));
    expect(ElasticResultIO::save(csv, mesh, {frame.material}, fingerprint, error) &&
               ElasticResultIO::loadIntegrationPoints(csv, mesh.elements[0], {frame.nodal}, 0, fingerprint, error).size() == 4,
           "C3D10 integration-point CSV did not round-trip");

    auto nonlinear = model;
    nonlinear.matDatabase.materials[0].plasticity = MisesPlasticityData{{{100.0, 0.0}, {110.0, 0.1}}};
    const auto nonlinearResults = solveSteps(nonlinear, LinearStaticConstraintMethod::Reduction);
    expect(near(nonlinearResults.at(0).frames.back().nodal.displacements.at(freeDof), 0.01),
           "C3D10 incremental solution did not reproduce the elastic response below yield");
    nonlinear.matDatabase.materials[0].plasticity = MisesPlasticityData{{{5.0, 0.0}, {15.0, 0.1}}};
    const auto plasticResults = solveSteps(nonlinear, LinearStaticConstraintMethod::Reduction);
    const auto &plasticFrame = plasticResults.at(0).frames.back();
    const auto &plasticStress = plasticFrame.material.integrationPoints.at(0).at(3).stress;
    expect(plasticFrame.nodal.displacements.at(freeDof) > 0.01 && plasticStress[2] - plasticStress[0] > 5.0,
           "C3D10 incremental solution did not capture yielding and hardening");
    const auto densePlastic = solveSteps(nonlinear, LinearStaticConstraintMethod::Reduction, linalg::MatrixStorage::Dense);
    const auto &densePlasticFrame = densePlastic.at(0).frames.back();
    for (std::size_t dof = 0; dof < plasticFrame.nodal.displacements.size(); ++dof)
        expect(near(densePlasticFrame.nodal.displacements[dof], plasticFrame.nodal.displacements[dof]) &&
                   near(densePlasticFrame.nodal.reactions[dof], plasticFrame.nodal.reactions[dof]),
               "C3D10 sparse and dense plastic responses disagree");

    auto dynamics = model;
    dynamics.steps[0].duration = 0.001;
    dynamics.steps[0].parameters = ExplicitDynamicsStep{0.0001};
    AnalysisProblemBuilder dynamicBuilder(dynamics);
    const auto &mass = std::get<ExplicitDynamicsProblem>(dynamicBuilder.build(dynamics.steps.front())).lumpedMass;
    for (std::size_t dof = 0; dof < mass.size(); ++dof)
        expect(near(mass[dof], dof < 12 ? 1.0 / 36.0 : 4.0 / 27.0), "C3D10 diagonal mass was incorrect");
    const auto dynamicResults = solveSteps(dynamics, LinearStaticConstraintMethod::Reduction);
    const auto &last = dynamicResults.at(0).frames.back();
    expect(near(last.nodal.time, 0.001) && last.nodal.displacements.at(freeDof) > 0.0 &&
               last.material.integrationPoints.at(0).size() == 4,
           "C3D10 explicit dynamics did not advance the solution and recover the material state");

    // 二次几何映射的雅可比行列式为 (1 + r)(1 + s)(1 + t)。
    auto curved = model;
    for (auto &node : curved.mesh.nodes)
        for (double &coordinate : node.coordinates)
            coordinate *= 1.0 + 0.5 * coordinate;
    const AnalysisProblemBuilder curvedAnalysis(curved);
    const auto &curvedElement = dynamic_cast<const C3D10Element &>(curvedAnalysis.element(1));
    expect(near(curvedElement.volume(), 229.0 / 720.0), "C3D10 volume did not account for curved geometry");
    linalg::VectorX affineDisplacement(30);
    for (std::size_t node = 0; node < curved.mesh.nodes.size(); ++node) {
        const auto &[x, y, z] = curved.mesh.nodes[node].coordinates;
        affineDisplacement[3 * node] = 0.02 * x + 0.03 * y;
        affineDisplacement[3 * node + 1] = -0.01 * z;
        affineDisplacement[3 * node + 2] = 0.04 * x;
    }
    auto state = curvedElement.createState();
    curvedElement.updateTrialState(affineDisplacement, 0.0, state, true);
    const linalg::Vector<6> expectedStrain{0.02, 0, 0, 0.03, 0.04, -0.01};
    for (const auto &point : state.trial)
        for (std::size_t component = 0; component < expectedStrain.size(); ++component)
            expect(near(point.fields.strain[component], expectedStrain[component]),
                   "C3D10 curved element failed the affine strain check");

    for (auto &node : curved.mesh.nodes)
        node.coordinates[0] *= -1.0;
    bool rejected = false;
    try {
        const AnalysisProblemBuilder inverted(curved);
    } catch (const std::domain_error &) {
        rejected = true;
    }
    expect(rejected, "C3D10 accepted an inverted element");
}

void checkKinematicCoupling() {
    QTemporaryDir directory;
    expect(directory.isValid(), "Could not create coupling test directory");
    QFile input(directory.filePath(QStringLiteral("coupled.inp")));
    expect(input.open(QIODevice::WriteOnly), "Could not create coupling input");
    const QByteArray deck = R"inp(*Node
1, 0, 0, 0
2, 1, 0, 0
3, 1, 1, 0
4, 0, 1, 0
5, 0, 0, 1
6, 1, 0, 1
7, 1, 1, 1
8, 0, 1, 1
9, 1, 0.5, 0.5
*Element, type=C3D8, elset=Body
42, 1, 2, 3, 4, 5, 6, 7, 8
*Nset, nset=Base
1, 4, 5, 8
*Nset, nset=Face
2, 3, 6, 7
*Surface, type=NODE, name=End
Face, 1.
*Coupling, constraint name=EndPlate, ref node=9, surface=End
*Kinematic
1, 6
*Material, name=Solid
*Elastic
1000, 0.25
*Solid Section, elset=Body, material=Solid
*Boundary
Base, 1, 3
9, 1, 5
*Step, name=Displacement
*Static
*Boundary
9, 6, 6, 0.01
*Cload
2, 1, 2
*Output, field
*Node Output
U, RF, UR, RM
*Element Output
S, E
*End Step
*Step, name=Moment
*Static
*Boundary, op=NEW
Base, 1, 3
9, 1, 5
*Cload
9, 6, 4
*End Step
)inp";
    expect(input.write(deck) == deck.size(), "Could not write coupling input");
    input.close();
    const auto read = AbaqusInpReader{}.read(input.fileName().toStdWString());
    if (!read.success())
        throw std::runtime_error("Kinematic coupling import failed: " + read.error);
    const auto &model = read.model;
    expect(model.kinematicCouplings.size() == 1 && model.kinematicCouplings[0].referenceNode == 9 &&
               model.kinematicCouplings[0].surfaceNodes == std::vector<MeshId>{2, 3, 6, 7},
           "Kinematic coupling could not resolve its surface or reference node");
    const auto coupledGrid = vtkBuilder{}.build(model.mesh, model.kinematicCouplings);
    expect(coupledGrid.success(), "Could not build the coupled mesh for display");
    vtkScene scene;
    scene.setMesh(coupledGrid.grid);
    auto *overlays = scene.renderer()->GetActors2D();
    overlays->InitTraversal();
    auto *relations = overlays->GetNextActor2D();
    expect(overlays->GetNumberOfItems() == 1 && relations && !relations->GetVisibility() && !relations->GetPickable(),
           "The coupling overlay should be hidden until the constraint layer is shown");
    scene.setConditionVisibility(LoadDisplayMode::Hidden, true);
    const auto *color = relations->GetProperty()->GetColor();
    expect(relations->GetVisibility() && relations->GetProperty()->GetLineWidth() == 1.0 &&
               relations->GetProperty()->GetOpacity() == 0.52 && color[0] == 75.0 / 255.0 && color[1] == 104.0 / 255.0 &&
               color[2] == 135.0 / 255.0,
           "Coupling lines should be thin, translucent, and distinct from the constraint fill");
    auto *mapper = vtkPolyDataMapper2D::SafeDownCast(relations->GetMapper());
    auto *geometry = mapper ? mapper->GetInput() : nullptr;
    const auto &surface = model.kinematicCouplings[0].surfaceNodes;
    expect(geometry && geometry->GetNumberOfLines() == static_cast<vtkIdType>(surface.size()),
           "Expected one coupling line per surface node");
    for (vtkIdType link = 0; link < geometry->GetNumberOfLines(); ++link) {
        vtkIdType count{};
        const vtkIdType *ids{};
        geometry->GetLines()->GetCellAtId(link, count, ids);
        expect(count == 2, "A coupling line should have two endpoints");
        std::array<double, 3> reference, node;
        geometry->GetPoint(ids[0], reference.data());
        geometry->GetPoint(ids[1], node.data());
        expect(reference == model.mesh.nodes[8].coordinates && node == model.mesh.nodes[surface[link] - 1].coordinates,
               "A coupling line did not join the reference point to its surface node");
    }
    scene.setConditionSymbols(vtkBuilder::buildConditionSymbols(model, &model.steps[0]));
    overlays = scene.renderer()->GetActors2D();
    overlays->InitTraversal();
    expect(overlays->GetNextActor2D() == relations && relations->GetVisibility(),
           "Changing analysis step markers should preserve the visible coupling overlay");
    overlays->GetNextActor2D();  // 荷载箭头
    auto *backdrop = overlays->GetNextActor2D();
    auto *sectors = overlays->GetNextActor2D();
    scene.setConditionVisibility(LoadDisplayMode::Arrows, true);
    expect(backdrop && sectors && backdrop->GetVisibility() && sectors->GetVisibility() && !backdrop->GetPickable() &&
               backdrop->GetProperty()->GetOpacity() == 1.0 && backdrop->GetProperty()->GetColor()[0] > 0.95,
           "A light opaque backing should draw between the coupling lines and the constraint sectors");
    vtkNew<vtkRenderWindow> overlayWindow;
    overlayWindow->SetSize(800, 600);
    overlayWindow->AddRenderer(scene.renderer());
    scene.renderer()->InvokeEvent(vtkCommand::StartEvent);
    auto *backdropMapper = vtkPolyDataMapper2D::SafeDownCast(backdrop->GetMapper());
    auto *sectorMapper = vtkPolyDataMapper2D::SafeDownCast(sectors->GetMapper());
    auto *backdropData = backdropMapper ? backdropMapper->GetInput() : nullptr;
    auto *sectorData = sectorMapper ? sectorMapper->GetInput() : nullptr;
    expect(backdropData && sectorData && backdropData->GetNumberOfPolys() > 0 &&
               6 * backdropData->GetNumberOfPolys() == sectorData->GetNumberOfPolys(),
           "Expected one backing polygon per six-sector constraint marker");
    std::array<double, 3> topOfBackdrop, topOfMarker;
    backdropData->GetPoint(0, topOfBackdrop.data());
    sectorData->GetPoint(0, topOfMarker.data());
    expect(std::abs(topOfBackdrop[1] - topOfMarker[1] - 2.0) < 1e-3, "The light backing should extend beyond the marker border");
    scene.setConditionVisibility(LoadDisplayMode::Arrows, false);
    expect(!relations->GetVisibility() && !backdrop->GetVisibility(), "Coupling lines and backing should follow boundary visibility");
    vtkNew<vtkUnstructuredGrid> resultGrid;
    resultGrid->ShallowCopy(coupledGrid.grid);
    scene.setMesh(resultGrid);
    expect(scene.renderer()->GetActors2D()->GetNumberOfItems() == 1, "The result mesh lost its coupling overlay");
    scene.setConditionVisibility(LoadDisplayMode::Hidden, true);
    std::vector<double> displacement(3 * model.mesh.nodes.size());
    displacement[3 * 8] = 0.25;
    expect(vtkBuilder::setDisplacements(resultGrid, displacement) && scene.setDeformation(2.0), "Could not deform coupled mesh");
    overlays = scene.renderer()->GetActors2D();
    overlays->InitTraversal();
    relations = overlays->GetNextActor2D();
    mapper = relations ? vtkPolyDataMapper2D::SafeDownCast(relations->GetMapper()) : nullptr;
    expect(mapper && relations->GetVisibility() &&
               mapper->GetInput()->GetPoint(0)[0] == model.mesh.nodes[8].coordinates[0] + 0.5,
           "Coupling lines did not follow the deformed reference node");
    scene.setMesh(vtkBuilder{}.build(model.mesh).grid);
    expect(resultGrid->GetPoints() == coupledGrid.grid->GetPoints(), "Mesh switch retained deformed coordinates");
    expect(scene.renderer()->GetActors2D()->GetNumberOfItems() == 0, "An unrelated mesh retained the previous coupling overlay");

    const AnalysisProblemBuilder analysis(model);
    const auto ke = analysis.element(1).computeElasticStiffness();
    linalg::VectorX unitRotation(3 * model.mesh.nodes.size(), 0.0);
    for (std::size_t node = 0; node < model.mesh.nodes.size(); ++node) {
        const auto &point = model.mesh.nodes[node].coordinates;
        if (point[0] == 1.0)
            unitRotation[3 * node] = 0.5 - point[1];
    }
    double rotationalStiffness = 0.0;
    double forceAtReference = -2.0;
    for (std::size_t row = 0; row < ke.rows(); ++row) {
        double force = 0.0;
        for (std::size_t col = 0; col < ke.cols(); ++col)
            force += ke(row, col) * unitRotation[col];
        rotationalStiffness += unitRotation[row] * force;
        if (unitRotation[row] != 0.0)
            forceAtReference += 0.01 * force;
    }

    const auto eigen = solveSteps(model, LinearStaticConstraintMethod::Reduction);
    const auto &imposed = eigen.at(0).frames.at(0).nodal;
    const auto &loaded = eigen.at(1).frames.at(0).nodal;
    const auto near = [](double actual, double expected) { return std::abs(actual - expected) < 1e-9; };
    // 耦合端面仅保留绕 z 转动。单位转角位移 u_x=x(0.5-y)，单位密度下广义质量为 1/36。
    auto coupledModal = model;
    coupledModal.matDatabase.materials.front().density = 1.0;
    coupledModal.steps.erase(coupledModal.steps.begin());
    coupledModal.steps.front().parameters = FrequencyStep{1};
    coupledModal.steps.front().loads.clear();
    const auto modes = solveSteps(coupledModal, LinearStaticConstraintMethod::Reduction);
    const auto &mode = modes.at(0).frames.at(0);
    expect(mode.frequency && near(*mode.frequency, std::sqrt(36 * rotationalStiffness) / (2 * std::acos(-1.0))),
           "Coupled mode used the wrong rotational mass or stiffness");
    const double scale = mode.nodal.displacements.at(3) / unitRotation[3];
    expect(near(std::abs(scale), 6.0), "Coupled mode was not mass normalized");
    for (std::size_t i = 0; i < unitRotation.size(); ++i)
        expect(near(mode.nodal.displacements.at(i), scale * unitRotation[i]), "Coupled shape did not expand to physical nodes");
    expect(near(imposed.rotations.at(26), 0.01) && near(imposed.reactionMoments.at(26), 0.01 * rotationalStiffness - 1.0) &&
               near(imposed.reactions.at(24), forceAtReference),
           "Coupled prescribed rotation or reference reactions did not match the element stiffness");
    expect(near(loaded.rotations.at(26), 5.0 / rotationalStiffness) && near(loaded.reactionMoments.at(26), 0.0),
           "Coupled surface force and reference moment did not drive the released rotational DOF");
    for (const auto *frame : {&imposed, &loaded}) {
        for (std::size_t dof = 0; dof < unitRotation.size(); ++dof)
            expect(near(frame->displacements.at(dof), unitRotation[dof] * frame->rotations.at(26)),
                   "Coupled surface failed to follow the rigid motion of its reference node");
        expect(frame->reactions[3] == 0.0 && frame->reactionMoments[5] == 0.0,
               "Transferred support reactions should be reported at the reference node");
    }
    const auto compare = [&](const auto &expected, const auto &actual) {
        for (std::size_t step = 0; step < expected.size(); ++step) {
            const auto &reference = expected[step].frames.back().nodal;
            const auto &frame = actual.at(step).frames.back().nodal;
            for (std::size_t dof = 0; dof < reference.displacements.size(); ++dof)
                expect(near(reference.displacements[dof], frame.displacements[dof]) &&
                           near(reference.reactions[dof], frame.reactions[dof]) &&
                           near(reference.rotations[dof], frame.rotations[dof]) &&
                           near(reference.reactionMoments[dof], frame.reactionMoments[dof]),
                       "Coupled results differed between solvers");
        }
    };
    for (const auto method : {LinearStaticConstraintMethod::Reduction, LinearStaticConstraintMethod::Penalty}) {
        const auto dense = solveSteps(model, method, linalg::MatrixStorage::Dense);
        const auto native = solveSteps(model, method, linalg::MatrixStorage::Sparse, linalg::SparseSolverMethod::NativePcg);
        compare(dense, native);
        if (method == LinearStaticConstraintMethod::Reduction)
            compare(dense, eigen);
    }
    auto nonlinear = model;
    nonlinear.matDatabase.materials[0].plasticity = MisesPlasticityData{{{100.0, 0.0}, {110.0, 0.1}}};
    const auto incremental = solveSteps(nonlinear, LinearStaticConstraintMethod::Reduction, linalg::MatrixStorage::Sparse,
                                        linalg::SparseSolverMethod::NativePcg);
    compare(eigen, incremental);

    QString error;
    const auto hash = DisplacementResultIO::fingerprint(input.fileName(), error);
    const auto resultPath = directory.filePath(QStringLiteral("coupled.results"));
    expect(StepResultIO::save(resultPath, model.mesh, eigen, hash, error), "Could not save rotational results");
    const auto reloaded = StepResultIO::load(resultPath, model.mesh, hash, error);
    expect(reloaded.size() == eigen.size() && reloaded[0].fields.rotation && reloaded[0].fields.reactionMoment,
           "The reloaded results lost UR or RM");
    compare(eigen, reloaded);

    auto invalid = model;
    invalid.steps.front().boundaries.push_back({MeshId{2}, 1, 0.0});
    bool rejected = false;
    try {
        solveSteps(invalid, LinearStaticConstraintMethod::Reduction);
    } catch (const std::runtime_error &failure) {
        rejected = std::string(failure.what()).find("coupled surface node") != std::string::npos;
    }
    expect(rejected, "A duplicate displacement constraint on a coupled surface was silently accepted");
}

void checkStepResults(const std::filesystem::path &beamPath) {
    const AbaqusInpReader reader;
    const auto beam = reader.read(beamPath);
    if (!beam.success())
        throw std::runtime_error("Beam import failed: " + beam.error);
    const auto &beamSteps = beam.model.steps;
    expect(beamSteps.size() == 6 && beamSteps.front().type() == AnalysisType::Frequency && beam.model.primaryStep() == &beamSteps[1] &&
               beamSteps.front().isPerturbation() && std::get<FrequencyStep>(beamSteps.front().parameters).modeCount == 5 &&
               beamSteps.front().name == "MODES" && beamSteps.front().output.fields.displacement &&
               beamSteps.back().name == "LOAD_SPAN_RIGHT" && beamSteps.back().boundaries.size() == 7 &&
               beamSteps.back().output.fields.displacement && beamSteps.back().output.fields.reaction &&
               beamSteps.back().output.fields.strain && beamSteps.back().output.fields.stress &&
               beamSteps.back().output.fields.reactionMoment && beam.model.kinematicCouplings.size() == 2 &&
               beam.model.kinematicCouplings[0].referenceNode == 71256 && beam.model.kinematicCouplings[1].referenceNode == 71257 &&
               beam.model.kinematicCouplings[0].surfaceNodes.size() == beam.model.mesh.nodeSets.at("LEFT_FACE").size() &&
               beam.model.kinematicCouplings[1].surfaceNodes.size() == beam.model.mesh.nodeSets.at("RIGHT_FACE").size(),
           "Beam step, boundary or output data did not import");

    QTemporaryDir directory;
    expect(directory.isValid(), "Could not create multi-step test directory");
    const auto inputPath = directory.filePath(QStringLiteral("test.inp"));
    QFile input(inputPath);
    expect(input.open(QIODevice::WriteOnly), "Could not create multi-step INP");
    const QByteArray deck = R"inp(*Node
1, 0, 0, 0
2, 1, 0, 0
3, 1, 1, 0
4, 0, 1, 0
5, 0, 0, 1
6, 1, 0, 1
7, 1, 1, 1
8, 0, 1, 1
*Element, type=C3D8, elset=Body
1, 1, 2, 3, 4, 5, 6, 7, 8
*Nset, nset=Left
1, 4, 5, 8
*Nset, nset=Right
2, 3, 6, 7
*Material, name=Solid
*Elastic
1000, 0.25
*Solid Section, elset=Body, material=Solid
*Boundary
Left, 1, 4
1, 6, 6, 0.25
2, 5
*Step, name=Apply, nlgeom=YES
*Static
1, 2
*Cload
Right, 1, 2
*Output, field
*Node Output
U
*End Step
*Step, name=Modify
*Static
*Boundary, op=MOD
2, 5, 5, 0.5
*Cload, op=MOD
right, 1, 4
*Output, field
*Node Output
RF
*End Step
*Step, name=Replace
*Static
*Boundary, op=NEW
Left, 1, 3
*Cload, op=NEW
3, 1, 1
*Output, field
*Element Output, directions=YES
E
*End Step
*Step, name=Inherit
*Static
*End Step
*Step, name=StressOnly
*Static
*Output, field
*Element Output
S
*End Step
*Step, name=Quiet
*Static
*Output, field, frequency=0
*Node Output
U, RF
*End Step
)inp";
    expect(input.write(deck) == deck.size(), "Could not write multi-step INP");
    input.close();
    const auto model = reader.read(inputPath.toStdWString());
    if (!model.success())
        throw std::runtime_error("Multi-step import failed: " + model.error);
    expect(model.model.steps.size() == 6 && model.model.steps[2].loads.size() == 1 && model.model.steps[3].loads.size() == 1,
           "OP=NEW did not replace and propagate the load");
    const QByteArray legacyDeck =
        deck.left(deck.indexOf("*Boundary")) + "*Boundary\nLeft, 1, 0.0\nLeft, 2, 0.0\nLeft, 3, 0.0\n*Load\nRight, 1, 2\n";
    QFile legacyInput(directory.filePath(QStringLiteral("legacy.inp")));
    expect(legacyInput.open(QIODevice::WriteOnly) && legacyInput.write(legacyDeck) == legacyDeck.size(),
           "Could not write INP without a step");
    legacyInput.close();
    auto legacy = reader.read(legacyInput.fileName().toStdWString());
    expect(legacy.success() && legacy.model.steps.size() == 1, "Missing default analysis step");
    auto &defaultStep = legacy.model.steps.front();
    expect(defaultStep.name == "Step-1" && defaultStep.type() == AnalysisType::Static && defaultStep.loads.size() == 1 &&
               defaultStep.boundaries.size() == 3,
           "Legacy conditions did not import into Step-1");
    defaultStep.loads.front().magnitude = 3.0;
    defaultStep.boundaries.front().displacement = 0.01;
    AnalysisProblemBuilder legacyBuilder(legacy.model);
    const auto &legacySystem = std::get<RawLinearSystem>(legacyBuilder.build(defaultStep));
    const auto symbols = vtkBuilder::buildConditionSymbols(legacy.model, nullptr);
    expect(legacySystem.originalRhs[3] == 3.0 && legacySystem.prescribedValues[0] == 0.01 &&
               symbols.at(2).forces[0] == 3.0 && symbols.at(1).prescribed[0] == 0.01,
           "Builder or markers ignored edits to the default step");
    const auto legacyResults = solveSteps(legacy.model, LinearStaticConstraintMethod::Reduction);
    expect(legacyResults.size() == 1 && legacyResults.front().name == "Step-1" && legacyResults.front().frames.size() == 1 &&
               legacyResults.front().frames.front().nodal.displacements.at(3) > 0.01,
           "Default step did not solve with the updated conditions");

    auto mixed = legacy.model;
    const auto readModal = [&](const QByteArray &procedure) {
        QFile file(directory.filePath(QStringLiteral("modal.inp")));
        const QByteArray data = deck.left(deck.indexOf("*Step")) + "*Step, name=MODES, perturbation\n" + procedure +
                                "*Output, field\n*Node Output\nU\n*End Step\n";
        expect(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), "Could not write modal INP");
        file.close();
        return reader.read(file.fileName().toStdWString());
    };
    for (const auto *bad : {"*Frequency\n", "*Frequency\n0,\n", "*Frequency\n5,100\n", "*Frequency\n2\n3\n",
                            "*Frequency, eigensolver=Subspace\n2\n", "*Frequency, normalization=Displacement\n2\n"})
        expect(!readModal(bad).success(), "Invalid or unsupported frequency option was silently accepted");
    auto modalOnly = readModal("*Frequency, eigensolver=Lanczos, normalization=MASS\n5,\n");
    expect(modalOnly.success(), "Modal-only INP failed to import");
    bool missingDensity = false;
    try {
        solveSteps(modalOnly.model, LinearStaticConstraintMethod::Reduction);
    } catch (const std::runtime_error &error) {
        missingDensity = std::string(error.what()).find("*DENSITY") != std::string::npos;
    }
    expect(missingDensity, "Missing modal density was not diagnosed");
    modalOnly.model.matDatabase.materials.front().density = 1.0;
    const auto modalResults = solveSteps(modalOnly.model, LinearStaticConstraintMethod::Reduction);
    expect(modalResults.size() == 1 && modalResults.front().frames.size() == 5 &&
               modalResults.front().frames.front().frequency.value() > 0.0, "Modal-only INP did not solve");

    // 相同支承先做零移位模态分析再做两次静力，最后改变支承检查缓存失效。
    auto shared = modalOnly.model;
    auto load = model.model.steps.front();
    load.boundaries = shared.steps.front().boundaries;
    shared.steps.push_back(load);
    load.loads.front().magnitude *= 2;
    shared.steps.push_back(load);
    load.boundaries.push_back({MeshId{2}, 1, 0.0});
    shared.steps.push_back(load);
    const auto dense = solveSteps(shared, LinearStaticConstraintMethod::Reduction, linalg::MatrixStorage::Dense);
    for (auto method : {linalg::SparseSolverMethod::EigenCholesky, linalg::SparseSolverMethod::Pardiso}) {
        if (method == linalg::SparseSolverMethod::Pardiso && !linalg::PardisoSolver::available())
            continue;
        std::size_t completed = 0;
        const auto results = solveSteps(shared, LinearStaticConstraintMethod::Reduction, linalg::MatrixStorage::Sparse, method,
                                        [&](const auto &name, double seconds) {
                                            expect(name == shared.steps.at(completed++).name && seconds >= 0, "Step timer mismatch");
                                        });
        expect(completed == shared.steps.size(), "Missing step timing");
        for (std::size_t i = 0; i < 5; ++i)
            expect(std::abs(results[0].frames.at(i).frequency.value() - modalResults[0].frames[i].frequency.value()) < 1e-8,
                   "Zero-shift and shifted modal frequencies disagree");
        for (std::size_t i = 1; i < shared.steps.size(); ++i) {
            const auto &expected = dense.at(i).frames.at(0).nodal.displacements;
            const auto &actual = results.at(i).frames.at(0).nodal.displacements;
            for (std::size_t d = 0; d < expected.size(); ++d)
                expect(std::abs(actual.at(d) - expected[d]) < 1e-10, "Static step used stale or shifted factors");
        }
    }
    mixed.matDatabase.materials.front().density = 1.0;
    mixed.steps.insert(mixed.steps.begin(), AnalysisStep{"Modal", 1.0, FrequencyStep{7}});
    const auto combined = solveSteps(mixed, LinearStaticConstraintMethod::Reduction);
    expect(combined.size() == 2 && combined.front().frames.size() == 7 && combined.back().name == "Step-1" &&
               combined.back().frames.front().nodal.displacements == legacyResults.front().frames.front().nodal.displacements,
           "A leading modal step was lost or changed the first static step");
    const auto mixedPath = directory.filePath(QStringLiteral("mixed.results"));
    const QByteArray mixedHash(64, 'a');
    QString mixedError;
    expect(StepResultIO::save(mixedPath, mixed.mesh, combined, mixedHash, mixedError), "Could not save mixed results");
    const auto restored = StepResultIO::load(mixedPath, mixed.mesh, mixedHash, mixedError);
    expect(restored.size() == 2 && !restored.back().frames.at(0).frequency, "Mixed results lost their frame type");
    for (std::size_t i = 0; i < 7; ++i) {
        const auto &frame = restored.front().frames.at(i);
        expect(frame.frequency && (i < 6 ? *frame.frequency == 0.0 : *frame.frequency > 0.0) &&
                   frame.frequency == combined.front().frames[i].frequency && frame.nodal.time == 0.0 &&
                   frame.nodal.displacements == combined.front().frames[i].nodal.displacements,
               "Rigid modes or mass-normalized shapes did not survive the results round trip");
    }
    mixed.steps.push_back(AnalysisStep{"Dynamic", 1.0, ExplicitDynamicsStep{}});
    bool rejectedMix = false;
    try {
        solveSteps(mixed, LinearStaticConstraintMethod::Reduction);
    } catch (const std::invalid_argument &) {
        rejectedMix = true;
    }
    expect(rejectedMix, "Explicit dynamics must be the only executable step");

    auto displayModel = model.model;
    displayModel.mesh.nodeSets.at("Right").push_back(2);
    const auto firstSymbols = vtkBuilder::buildConditionSymbols(displayModel, &displayModel.steps[0]);
    const auto modifiedSymbols = vtkBuilder::buildConditionSymbols(displayModel, &displayModel.steps[1]);
    const auto replacementSymbols = vtkBuilder::buildConditionSymbols(displayModel, &displayModel.steps[2]);
    const auto legacySymbols = vtkBuilder::buildConditionSymbols(displayModel, nullptr);
    expect(firstSymbols.size() == 8 && firstSymbols.at(2).forces[0] == 2.0 && modifiedSymbols.at(2).forces[0] == 4.0 &&
               replacementSymbols.count(2) == 0 && replacementSymbols.at(3).forces[0] == 1.0 &&
               replacementSymbols.at(1).prescribed[2] == 0.0 && !replacementSymbols.at(1).prescribed[3] &&
               !replacementSymbols.at(1).prescribed[5] && legacySymbols.at(2).forces[0] == 2.0 &&
               legacySymbols.at(1).prescribed[3] == 0.0 && firstSymbols.at(1).prescribed[5] == 0.25 &&
               firstSymbols.at(2).prescribed[4] == 0.0 && modifiedSymbols.at(1).prescribed[5] == 0.25 &&
               modifiedSymbols.at(2).prescribed[4] == 0.5,
           "Step markers did not resolve inherited constraints, changed loads or duplicate set members");
    const auto symbolGrid = vtkBuilder{}.build(displayModel.mesh);
    expect(symbolGrid.success(), "Could not build grid for step markers");
    vtkScene symbolScene;
    symbolScene.setMesh(symbolGrid.grid);
    auto *meshActors = symbolScene.renderer()->GetActors();
    expect(meshActors->GetNumberOfItems() == 2, "Mesh setup created the optional edge wave");
    expect(symbolScene.setEdgeWaveVisible(true), "Could not enable the edge wave");
    meshActors = symbolScene.renderer()->GetActors();
    meshActors->InitTraversal();
    meshActors->GetNextActor();
    auto *meshEdges = meshActors->GetNextActor();
    auto *meshWave = meshActors->GetNextActor();
    expect(meshActors->GetNumberOfItems() == 3 && meshWave && meshWave->GetVisibility(), "Enabling the wave did not show it");
    symbolScene.setEdgeWaveVisible(false);
    expect(meshEdges && meshEdges->GetVisibility() && !meshWave->GetVisibility(),
           "Disabling the wave also hid the regular mesh edges");
    expect(symbolScene.setEdgeWaveVisible(true) && meshWave->GetVisibility() &&
               symbolScene.renderer()->GetActors()->GetNumberOfItems() == 3,
           "Re-enabling the wave replaced or duplicated the geometry");
    symbolScene.setEdgeWaveVisible(false);
    auto labeledSymbols = firstSymbols;
    labeledSymbols.at(1).prescribed[1].reset();
    labeledSymbols.at(1).prescribed[2] = 0.02;
    labeledSymbols.at(2).forces[1] = -3.204;
    symbolScene.setConditionSymbols(labeledSymbols);
    symbolScene.setConditionVisibility(LoadDisplayMode::Arrows, false);
    auto *markers = symbolScene.renderer()->GetActors2D();
    markers->InitTraversal();
    auto *loads = markers->GetNextActor2D();
    auto *boundaries = markers->GetNextActor2D();
    auto *values = markers->GetNextActor2D();
    expect(markers->GetNumberOfItems() == 3 && loads && boundaries && values && loads->GetVisibility() && !loads->GetPickable() &&
               !boundaries->GetVisibility() && !values->GetVisibility(),
           "Load and boundary markers could not be toggled independently");
    auto *loadStyle = loads->GetProperty();
    const auto *loadColor = loadStyle->GetColor();
    expect(loadStyle->GetLineWidth() == 1.5 && loadColor[2] > loadColor[1] && loadColor[1] > loadColor[0],
           "The load arrows should use thin blue strokes");
    auto *loadMapper = vtkPolyDataMapper2D::SafeDownCast(loads->GetMapper());
    expect(loadMapper && loadMapper->GetInput(), "Load arrow geometry is missing");
    auto *loadData = loadMapper->GetInput();
    vtkIdType count{};
    const vtkIdType *ids{};
    loadData->GetLines()->GetCellAtId(0, count, ids);
    expect(loadData->GetNumberOfVerts() == 4 && count == 2, "Unexpected geometry count for the loaded nodes");
    double tail[3], tip[3];
    loadData->GetPoint(ids[0], tail);
    loadData->GetPoint(ids[1], tip);
    expect(std::abs(tip[0] - tail[0] - 0.07 * 2.0 / 3.204) < 1e-9, "The positive load arrow has an incorrect direction or length");
    symbolScene.setConditionVisibility(LoadDisplayMode::Values, true);
    expect(loads->GetVisibility() && boundaries->GetVisibility() && values->GetVisibility() && !values->GetPickable(),
           "Value mode did not retain the arrows and independently show labels");
    auto *labelMapper = vtkLabelPlacementMapper::SafeDownCast(values->GetMapper());
    expect(labelMapper && labelMapper->GetInputConnection(0, 0), "Load value mapper is missing its input");
    auto *hierarchy = vtkPointSetToLabelHierarchy::SafeDownCast(labelMapper->GetInputConnection(0, 0)->GetProducer());
    expect(hierarchy && labelMapper->GetShape() == vtkLabelPlacementMapper::NONE && labelMapper->GetBackgroundOpacity() == 0.0 &&
               hierarchy->GetTextProperty()->GetBackgroundOpacity() == 0.0,
           "The force label should be floating text without a background");
    const auto systemTimes = QStandardPaths::locate(QStandardPaths::FontsLocation, QStringLiteral("timesi.ttf"));
    auto *font = hierarchy->GetTextProperty();
    const bool expectedFont = systemTimes.isEmpty()
                                  ? font->GetFontFamily() == VTK_TIMES
                                  : font->GetFontFamily() == VTK_FONT_FILE && QString::fromUtf8(font->GetFontFile()) == systemTimes;
    expect(expectedFont, "The force label did not select Times New Roman or its Times fallback");
    const auto *textColor = font->GetColor();
    expect(font->GetFontSize() == 13 && font->GetItalic() && !font->GetShadow() && textColor[0] == 0.0 && textColor[1] == 0.0 &&
               textColor[2] == 0.0,
           "The load values should use small black italic text without a shadow");
    auto *labelInput = vtkPolyData::SafeDownCast(hierarchy->GetInputDataObject(0, 0));
    auto *labelText = labelInput ? vtkStringArray::SafeDownCast(labelInput->GetPointData()->GetAbstractArray("ForceLabel")) : nullptr;
    expect(labelText && labelText->GetNumberOfValues() == 0, "Load labels were prepared before the scene rendered");

    vtkNew<vtkRenderWindow> symbolWindow;
    symbolWindow->SetSize(800, 600);
    symbolWindow->AddRenderer(symbolScene.renderer());
    symbolScene.resetCamera();
    auto *symbolCamera = symbolScene.renderer()->GetActiveCamera();
    symbolCamera->ParallelProjectionOn();
    symbolCamera->SetParallelScale(8.0);
    symbolScene.renderer()->InvokeEvent(vtkCommand::StartEvent);
    expect(labelText->GetNumberOfValues() == 2, "Nearby repeated force labels should be shown only once");
    expect(labelText->GetValue(0) == "2" && labelText->GetValue(1) == "-3.20",
           "Force labels should show integers as-is and round fractional values to two decimal places");
    const auto labelTime = labelInput->GetMTime();
    symbolScene.renderer()->InvokeEvent(vtkCommand::StartEvent);
    expect(labelInput->GetMTime() == labelTime, "An unchanged view rebuilt the load labels");
    symbolCamera->SetParallelScale(1.0);
    symbolScene.renderer()->InvokeEvent(vtkCommand::StartEvent);
    expect(labelText->GetNumberOfValues() == 3 && labelText->GetValue(2) == "2",
           "Zooming did not restore labels for the geographically separate equal forces");
    auto *boundaryMapper = vtkPolyDataMapper2D::SafeDownCast(boundaries->GetMapper());
    expect(boundaryMapper && boundaryMapper->GetInput(), "Displacement constraint geometry is missing");
    auto *boundaryData = boundaryMapper->GetInput();
    expect(boundaryData->GetNumberOfPolys() == 5 * 6 && boundaryData->GetNumberOfLines() == 5 * 4,
           "Expected one outlined hexagon and six sectors per constrained node");
    boundaryData->GetLines()->GetCellAtId(0, count, ids);
    expect(count == 7 && ids[0] == ids[6], "A displacement constraint marker did not have six sides");
    boundaryData->GetLines()->GetCellAtId(1, count, ids);
    expect(count == 2, "The hexagon is missing its central divider");
    double top[3], bottom[3];
    boundaryData->GetPoint(ids[0], top);
    boundaryData->GetPoint(ids[1], bottom);
    expect(top[0] == bottom[0] && top[1] > bottom[1], "The central divider must run down the middle of the hexagon");
    const double middleY = (top[1] + bottom[1]) / 2.0;
    const double rowSpacing = (top[1] - bottom[1]) / 4.0;
    for (int dof = 0; dof < NodalBoundary::dofCount; ++dof) {
        boundaryData->GetPolys()->GetCellAtId(dof, count, ids);
        expect(count == 3, "Expected triangular sectors");
        double centerX = 0.0;
        double centerY = 0.0;
        for (vtkIdType vertex = 0; vertex < count; ++vertex) {
            double point[3];
            boundaryData->GetPoint(ids[vertex], point);
            centerX += point[0] / 3.0;
            centerY += point[1] / 3.0;
        }
        const bool right = dof < NodalBoundary::translationDofCount;
        const double expectedY = middleY + (1 - dof % NodalBoundary::translationDofCount) * rowSpacing;
        expect((centerX > top[0]) == right && std::abs(centerY - expectedY) < 1e-3,
               "Expected U1–U3 on the right and R1–R3 on the left, both from top to bottom");
    }
    auto *sectorColors = vtkUnsignedCharArray::SafeDownCast(boundaryData->GetPointData()->GetScalars());
    expect(sectorColors && sectorColors->GetNumberOfTuples() == boundaryData->GetNumberOfPoints(),
           "The hexagon sectors are missing colors");
    const auto color = [boundaryData, sectorColors](vtkIdType sector) {
        std::array<unsigned char, 3> rgb{};
        vtkIdType size{};
        const vtkIdType *vertices{};
        boundaryData->GetPolys()->GetCellAtId(sector, size, vertices);
        sectorColors->GetTypedTuple(vertices[0], rgb.data());
        return rgb;
    };
    const auto constrained = color(0);
    const auto free = color(1);
    expect(constrained == std::array<unsigned char, 3>{23, 63, 112} && free == std::array<unsigned char, 3>{220, 230, 239} &&
               constrained == color(2) && constrained == color(3) && constrained == color(5) && free == color(4),
           "Prescribed sectors should be dark blue and free sectors light gray-blue");
    for (int dof = 0; dof < NodalBoundary::dofCount; ++dof)
        expect(color(6 + dof) == (dof == 4 ? constrained : free), "An R2-only boundary colored the wrong sector");
    for (int dof = 0; dof < NodalBoundary::dofCount; ++dof)
        expect(color(12 + dof) == (dof < 4 ? constrained : free), "A U1–R1 boundary colored the wrong sectors");
    symbolScene.setConditionVisibility(LoadDisplayMode::Hidden, true);
    expect(!loads->GetVisibility() && !values->GetVisibility() && boundaries->GetVisibility(),
           "Hiding the loads affected the displacement layer or left value labels");
    symbolScene.setConditionSymbols(replacementSymbols);
    markers = symbolScene.renderer()->GetActors2D();
    markers->InitTraversal();
    loads = markers->GetNextActor2D();
    loadMapper = loads ? vtkPolyDataMapper2D::SafeDownCast(loads->GetMapper()) : nullptr;
    expect(markers->GetNumberOfItems() == 3 && loadMapper && loadMapper->GetInput() && loadMapper->GetInput()->GetNumberOfVerts() == 1,
           "Replacing the step left old load markers in the scene");
    symbolScene.clear();
    expect(symbolScene.renderer()->GetActors2D()->GetNumberOfItems() == 0, "Clearing the scene left condition markers attached");

    const auto steps = solveSteps(model.model, LinearStaticConstraintMethod::Reduction);
    expect(steps.size() == 6 && steps[0].frames.front().nodal.time == 2.0 && steps[0].frames.front().nodal.displacements[3] > 0.0 &&
               steps[0].frames.front().nodal.reactions.empty() && steps[0].frames.front().material.nodes.empty(),
           "Displacement-only step generated unrequested results");
    const auto &rf = steps[1].frames.front().nodal;
    expect(rf.displacements.empty() && std::abs(std::accumulate(rf.reactions.begin(), rf.reactions.end(), 0.0) + 16.0) < 1e-10,
           "Reaction-only step did not use MOD loads and inherited boundaries");
    const auto &strain = steps[2].frames.front().material;
    expect(steps[3].fields.strain && steps[3].frames.front().material.nodes == strain.nodes &&
               strain.integrationPoints[0][0].stress[0] == 0.0 && strain.integrationPoints[0][0].strain[0] != 0.0 &&
               steps[5].frames.empty() && !steps[5].fields.any(),
           "Strain field, inherited request or FREQUENCY=0 was incorrect");

    QString error;
    const auto fingerprint = DisplacementResultIO::fingerprint(inputPath, error);
    const auto outputPath = directory.filePath(QStringLiteral("test.results"));
    expect(StepResultIO::save(outputPath, model.model.mesh, steps, fingerprint, error), "Could not write multi-step results");
    const auto loaded = StepResultIO::load(outputPath, model.model.mesh, fingerprint, error);
    expect(loaded.size() == steps.size() && loaded[1].name == "Modify" && loaded[1].frames[0].nodal.reactions == rf.reactions &&
               loaded[2].frames[0].nodal.displacements.empty() &&
               loaded[2].frames[0].material.integrationPoints[0][0].strain == strain.integrationPoints[0][0].strain &&
               !loaded[4].fields.strain && loaded[4].frames[0].material.nodes[0][6] != 0.0 && loaded[5].frames.empty(),
           "Selective named step results did not round-trip");
    expect(StepResultIO::load(outputPath, model.model.mesh, QByteArray(64, '0'), error).empty(),
           "Results accepted another INP fingerprint");
    auto invalid = steps;
    invalid[1].frames[0].nodal.reactions.pop_back();
    expect(!StepResultIO::save(outputPath, model.model.mesh, invalid, fingerprint, error) &&
               StepResultIO::load(outputPath, model.model.mesh, fingerprint, error).size() == steps.size(),
           "An invalid selective frame replaced a valid result");

    const auto grid = vtkBuilder{}.build(model.model.mesh);
    const auto &u = loaded[0].frames[0].nodal.displacements;
    expect(grid.success() && vtkBuilder::setDisplacements(grid.grid, u) && vtkBuilder::setDisplacements(grid.grid, {}) &&
               vtkBuilder::setReactions(grid.grid, loaded[1].frames[0].nodal.reactions) &&
               !grid.grid->GetPointData()->GetArray("DisplacementX") && grid.grid->GetPointData()->GetArray("ReactionX") &&
               vtkBuilder::setNodalFields(grid.grid, loaded[2].frames[0].material.nodes, loaded[2].fields) &&
               grid.grid->GetPointData()->GetArray("Strain11") && !grid.grid->GetPointData()->GetArray("Stress11") &&
               vtkBuilder::setNodalFields(grid.grid, loaded[4].frames[0].material.nodes, loaded[4].fields) &&
               !grid.grid->GetPointData()->GetArray("Strain11") && grid.grid->GetPointData()->GetArray("Stress11"),
           "Switching steps kept an old contour array or omitted a requested array");

    auto explicitModel = model.model;
    explicitModel.matDatabase.materials.front().density = 1.0;
    explicitModel.steps.resize(1);
    auto &explicitStep = explicitModel.steps.front();
    explicitStep.duration = 0.05;
    explicitStep.parameters = ExplicitDynamicsStep{};
    explicitStep.output.fields = {false, true, false, false};
    explicitStep.output.frequency = 2;
    const auto explicitResults = solveSteps(explicitModel, LinearStaticConstraintMethod::Reduction);
    const auto &explicitFrames = explicitResults.front().frames;
    expect(explicitFrames.size() >= 2 && explicitFrames.front().nodal.time == 0.0 && explicitFrames.back().nodal.time == 0.05 &&
               explicitFrames.back().nodal.reactions.size() == 3 * explicitModel.mesh.nodes.size() &&
               explicitFrames.back().nodal.displacements.empty() && explicitFrames.back().material.nodes.empty(),
           "Explicit dynamics did not record the requested reactions at the requested frames");

    auto plastic = model.model;
    plastic.matDatabase.materials.front().plasticity = MisesPlasticityData{{{1.0, 0.0}, {1.2, 0.1}}};
    plastic.steps.resize(2);
    auto &loading = plastic.steps[0];
    loading.loads.clear();
    const auto rightDisplacement = loading.boundaries.size();
    loading.boundaries.insert(loading.boundaries.end(), {{"Right", 1, 0.02}, {"Right", 2, 0.0}, {"Right", 3, 0.0}});
    loading.output.frequency = 0;
    auto &unloading = plastic.steps[1];
    unloading.loads.clear();
    unloading.boundaries = loading.boundaries;
    unloading.boundaries[rightDisplacement].displacement = 0.0;
    unloading.output.frequency = 3;
    const auto plasticResults = solveSteps(plastic, LinearStaticConstraintMethod::Reduction);
    const auto &unloadedFrames = plasticResults[1].frames;
    expect(plasticResults[0].frames.empty() && unloadedFrames.front().nodal.time == 0.0 && unloadedFrames.back().nodal.time == 1.0 &&
               unloadedFrames[1].nodal.time > 0.2 && std::abs(unloadedFrames.back().nodal.reactions[0]) > 0.01,
           "Plastic state did not survive a step with suppressed output, or frame sampling was incorrect");
}

struct FieldError {
    double delta = 0.0, scale = 0.0;
    template <class Values> void add(const Values &a, const Values &b, double sign = 1) {
        expect(a.size() == b.size(), "Result field dimensions changed");
        for (std::size_t d = 0; d < a.size(); ++d) {
            if (std::isnan(a[d]) && std::isnan(b[d]))
                continue;
            delta += std::pow(a[d] - sign * b[d], 2);
            scale += b[d] * b[d];
        }
    }
    double relative() const { return scale == 0 ? std::sqrt(delta) : std::sqrt(delta / scale); }
};

// 显式调用才运行梁算例。结果写入临时目录，保留用户的参考文件。
void benchmark(const char *inputPath, const char *referencePath) {
    const auto input = AbaqusInpReader{}.read(inputPath);
    expect(input.success(), input.error.c_str());
    const auto &model = input.model;
    QTemporaryDir directory;
    QString error;
    const auto hash = DisplacementResultIO::fingerprint(QString::fromLocal8Bit(inputPath), error);
    expect(directory.isValid() && !hash.isEmpty(), "Benchmark setup failed");
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    const auto method = preferredDirectSolver(model);
    std::cout << (method == linalg::SparseSolverMethod::Pardiso ? "PARDISO" : "Eigen") << std::endl;
    const auto result = solveSteps(model, LinearStaticConstraintMethod::Reduction, linalg::MatrixStorage::Sparse, method,
                                   [](const auto &name, double elapsed) { std::cout << name << " " << elapsed << " s" << std::endl; });
    const auto solved = Clock::now();
    expect(StepResultIO::save(directory.filePath("test.results"), model.mesh, result, hash, error), "Benchmark save failed");
    std::cout << "Solve " << std::chrono::duration<double>(solved - start).count() << " s, solve + save "
              << std::chrono::duration<double>(Clock::now() - start).count() << " s" << std::endl;
    const auto reference = StepResultIO::load(QString::fromLocal8Bit(referencePath), model.mesh, hash, error);
    expect(result.size() == reference.size(), "Reference result missing or incompatible");
    for (std::size_t i = 0; i < result.size(); ++i) {
        const auto &step = result[i];
        expect(step.name == reference[i].name && step.frames.size() == reference[i].frames.size(), "Step mismatch");
        for (std::size_t j = 0; j < step.frames.size(); ++j) {
            const auto &a = step.frames[j];
            const auto &b = reference[i].frames[j];
            const auto &u = a.nodal.displacements;
            const auto &v = b.nodal.displacements;
            expect(u.size() == v.size() && !u.empty(), "Missing displacements");
            const double sign = a.frequency && std::inner_product(u.begin(), u.end(), v.begin(), 0.0) < 0 ? -1 : 1;
            FieldError displacement, reaction, moment, stress, strain;
            displacement.add(u, v, sign);
            reaction.add(a.nodal.reactions, b.nodal.reactions);
            moment.add(a.nodal.reactionMoments, b.nodal.reactionMoments);
            const auto &points = a.material.integrationPoints;
            const auto &expected = b.material.integrationPoints;
            expect(points.size() == expected.size(), "Element result dimensions changed");
            for (std::size_t e = 0; e < points.size(); ++e) {
                expect(points[e].size() == expected[e].size(), "Integration point count changed");
                for (std::size_t p = 0; p < points[e].size(); ++p) {
                    stress.add(points[e][p].stress, expected[e][p].stress);
                    strain.add(points[e][p].strain, expected[e][p].strain);
                }
            }
            std::cout << step.name << " " << a.frequency.value_or(0) << " relative errors U " << displacement.relative()
                      << " RF " << reaction.relative() << " RM " << moment.relative() << " S " << stress.relative()
                      << " E " << strain.relative() << '\n';
            for (const auto &metric : {displacement, reaction, moment, stress, strain})
                expect(metric.relative() <= 1e-6, "Result mismatch");
            expect(a.frequency.has_value() == b.frequency.has_value() &&
                       (!a.frequency || std::abs(*a.frequency - *b.frequency) <= 1e-8 * *b.frequency), "Frequency mismatch");
        }
    }
}
}  // namespace

int main(int argc, char **argv) {
    try {
        if (argc == 4 && std::string(argv[1]) == "--section-preview") {
            renderSection(argv[2], QString::fromLocal8Bit(argv[3]));
            return 0;
        }
        if (argc == 4 && std::string(argv[1]) == "--benchmark") {
            benchmark(argv[2], argv[3]);
            return 0;
        }
        checkResults();
        checkNodalResults();
        checkSectionOnInterface();
        checkC3D8RAndC3D4();
        checkC3D10();
        checkKinematicCoupling();
        if (argc > 1)
            checkStepResults(argv[1]);
        std::cout << "Displacement result smoke test passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Displacement result smoke test failed: " << error.what() << '\n';
        return 1;
    }
}
