# 限制 OCCT 自带的编译定义与第三方头文件的作用域。
find_package(OpenCASCADE CONFIG REQUIRED COMPONENTS FoundationClasses ModelingData ModelingAlgorithms
    HINTS "D:/3rd/OCCT-install/cmake")
add_library(CAEGeometry STATIC Part.cpp PlateProfile.cpp)
set_target_properties(CAEGeometry PROPERTIES AUTOMOC OFF)
target_include_directories(CAEGeometry PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(CAEGeometry SYSTEM PRIVATE "${OpenCASCADE_INCLUDE_DIR}")
target_link_libraries(CAEGeometry PRIVATE TKPrim TKBO TKMesh)
set(CAE_OCCT_BIN "${OpenCASCADE_BINARY_DIR}" PARENT_SCOPE)
if(WIN32)
    install(FILES "${OpenCASCADE_INSTALL_PREFIX}/LICENSE_LGPL_21.txt"
        "${OpenCASCADE_INSTALL_PREFIX}/OCCT_LGPL_EXCEPTION.txt" DESTINATION licenses/OCCT)
endif()
