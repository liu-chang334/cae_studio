add_test(NAME NonlinearStaticSmoke COMMAND NonlinearStaticSmoke
    "${CMAKE_CURRENT_SOURCE_DIR}/../abaqus/plastic-cube/cube.inp")
add_test(NAME C3D8Smoke COMMAND C3D8Smoke)
add_test(NAME AnalysisModelSmoke COMMAND AnalysisModelSmoke
    "${CMAKE_CURRENT_SOURCE_DIR}/../abaqus/job1-static/job1.inp")
add_test(NAME ExplicitDynamicsSmoke COMMAND ExplicitDynamicsSmoke
    "${CMAKE_CURRENT_SOURCE_DIR}/../abaqus/job1-explicit/job1.inp")
add_test(NAME DisplacementResultSmoke COMMAND DisplacementResultSmoke
    "${CMAKE_CURRENT_SOURCE_DIR}/../abaqus/beam/beam.inp")
