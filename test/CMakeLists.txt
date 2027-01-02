add_executable(GeometrySmoke GeometrySmoke.cpp)
target_link_libraries(GeometrySmoke PRIVATE CAEGeometry)
set_target_properties(GeometrySmoke PROPERTIES AUTOMOC OFF)
add_test(NAME GeometrySmoke COMMAND GeometrySmoke)
if(WIN32)
    set_tests_properties(GeometrySmoke PROPERTIES ENVIRONMENT "PATH=${CAE_OCCT_BIN}")
endif()

add_executable(C3D8Smoke
    C3D8Smoke.cpp
    ../solver/elements/src/C3D8Element.cpp
    ../solver/materials/src/LinearElastic.cpp
)
add_executable(AnalysisModelSmoke
    AnalysisModelSmoke.cpp
    ../io/src/AbaqusInpReader.cpp
    ../solver/analysis/src/AnalysisProblemBuilder.cpp
    ../solver/analysis/src/ElementStatesManager.cpp
    ../solver/analysis/src/LinearStaticSolver.cpp
    ../solver/elements/src/C3D8Element.cpp
    ../solver/elements/src/C3D10Element.cpp
    ../solver/materials/src/LinearElastic.cpp
)

target_include_directories(C3D8Smoke PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../model/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../solver/elements/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../solver/materials/include"
)

target_include_directories(AnalysisModelSmoke PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../io/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../model/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../solver/analysis/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../solver/elements/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../solver/materials/include"
)

target_link_libraries(C3D8Smoke PRIVATE CAEMath)
target_link_libraries(AnalysisModelSmoke PRIVATE CAEMath)

set_target_properties(C3D8Smoke PROPERTIES AUTOMOC OFF)
set_target_properties(AnalysisModelSmoke PROPERTIES AUTOMOC OFF)

add_executable(ExplicitDynamicsSmoke
    ExplicitDynamicsSmoke.cpp
    ../io/src/AbaqusInpReader.cpp
    ../solver/analysis/src/AnalysisProblemBuilder.cpp
    ../solver/analysis/src/ElementStatesManager.cpp
    ../solver/analysis/src/ExplicitDynamicsSolver.cpp
    ../solver/analysis/src/LinearStaticSolver.cpp
    ../solver/elements/src/C3D8Element.cpp
    ../solver/elements/src/C3D10Element.cpp
    ../solver/materials/src/LinearElastic.cpp
)
target_include_directories(ExplicitDynamicsSmoke PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../io/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../model/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../solver/analysis/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../solver/elements/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../solver/materials/include"
)
target_link_libraries(ExplicitDynamicsSmoke PRIVATE CAEMath)
set_target_properties(ExplicitDynamicsSmoke PROPERTIES AUTOMOC OFF)

add_executable(DisplacementResultSmoke
    DisplacementResultSmoke.cpp
    ../io/src/AbaqusInpReader.cpp
    ../io/src/DisplacementResultIO.cpp
    ../io/src/ElasticResultIO.cpp
    ../io/src/StepResultIO.cpp
    ../visualization/src/vtkBuilder.cpp
    ../visualization/src/vtkScene.cpp
    ../solver/analysis/src/LinearStaticSolver.cpp
    ../solver/analysis/src/AnalysisProblemBuilder.cpp
    ../solver/analysis/src/ElementStatesManager.cpp
    ../solver/analysis/src/ExplicitDynamicsSolver.cpp
    ../solver/analysis/src/NonlinearStaticSolver.cpp
    ../solver/analysis/src/StepAnalysis.cpp
    ../solver/analysis/src/ModalSolver.cpp
    ../solver/elements/src/C3D8Element.cpp
    ../solver/elements/src/C3D10Element.cpp
    ../solver/materials/src/LinearElastic.cpp
)
target_include_directories(DisplacementResultSmoke PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../io/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../model/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../solver/analysis/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../visualization/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../solver/elements/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../solver/materials/include"
)
target_link_libraries(DisplacementResultSmoke PRIVATE
    CAEMath Qt6::Core Qt6::Gui VTK::CommonDataModel VTK::FiltersCore VTK::FiltersGeneral
    VTK::RenderingAnnotation VTK::RenderingOpenGL2 VTK::RenderingLabel)
vtk_module_autoinit(TARGETS DisplacementResultSmoke MODULES VTK::RenderingOpenGL2)
set_target_properties(DisplacementResultSmoke PROPERTIES AUTOMOC OFF)

include(nonlinear.cmake)

add_executable(ModalSmoke
    ModalSmoke.cpp
    ../io/src/AbaqusInpReader.cpp
    ../solver/analysis/src/AnalysisProblemBuilder.cpp
    ../solver/analysis/src/ModalSolver.cpp
    ../solver/analysis/src/KinematicDofs.cpp
    ../solver/analysis/src/StiffnessAssembly.cpp
    ../solver/materials/src/LinearElastic.cpp
    ../solver/materials/src/MisesPlasticity.cpp
    ../solver/elements/src/C3D4Element.cpp
    ../solver/elements/src/C3D8Element.cpp
    ../solver/elements/src/C3D10Element.cpp)
target_include_directories(ModalSmoke PRIVATE
    ../io/include ../model/include ../solver/analysis/include
    ../solver/materials/include ../solver/elements/include)
target_link_libraries(ModalSmoke PRIVATE CAEMath)
set_target_properties(ModalSmoke PROPERTIES AUTOMOC OFF)
add_test(NAME ModalSmoke COMMAND ModalSmoke "${CMAKE_CURRENT_SOURCE_DIR}/../abaqus/modal/modal.inp")

add_executable(StepManagerSmoke
    StepManagerSmoke.cpp
    ../ui/include/StepManagerDialog.h
    ../ui/src/StepManagerDialog.cpp
    ../ui/src/SectionDialog.cpp
    ../ui/include/SectionDialog.h
    ../ui/src/SolveSettingsDialog.cpp
    ../ui/src/MinimalUi.cpp
    ../io/src/AbaqusInpReader.cpp
    ../resources/icons.qrc)
target_include_directories(StepManagerSmoke PRIVATE ../ui/include ../io/include ../model/include ../visualization/include)
target_link_libraries(StepManagerSmoke PRIVATE Qt6::Widgets Qt6::Svg)
add_test(NAME StepManagerSmoke COMMAND StepManagerSmoke "${CMAKE_CURRENT_SOURCE_DIR}/../abaqus")
set_tests_properties(StepManagerSmoke PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;QT_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::Core>/../plugins;PATH=$<TARGET_FILE_DIR:Qt6::Core>")
