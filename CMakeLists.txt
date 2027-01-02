# 设置最低 CMake 版本
cmake_minimum_required(VERSION 3.21)

# 设置项目名称和语言
project(CAEStudio LANGUAGES CXX)
enable_testing()

# 设置 C++ 标准
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# 设置编译选项, 防止中文乱码
if(MSVC)
    add_compile_options(/utf-8)
endif()
        
# 添加第三方库根目录到 CMake 搜索路径
set(CMAKE_PREFIX_PATH 
  "D:/Qt/6.9.1/msvc2022_64"         # Qt
  "D:/3rd/VTK-9.5.0/install")       # VTK

# 查找 Qt 库
find_package(Qt6 CONFIG REQUIRED COMPONENTS
  Widgets
  Concurrent
  OpenGLWidgets
  Svg
)
find_package(VTK CONFIG REQUIRED COMPONENTS
  CommonCore
  FiltersCore # 提取单元与网格边线
  FiltersGeneral
  GUISupportQt
  RenderingOpenGL2
  InteractionWidgets
  RenderingAnnotation
  RenderingLabel
  eigen
)
message(STATUS "Qt6_DIR: ${Qt6_DIR}")
message(STATUS "VTK_DIR: ${VTK_DIR}")

# 将公共矩阵运算编译成静态库
add_subdirectory(solver/math)
add_library(CAEMath STATIC solver/math/src/Matrix.cpp solver/math/src/SparseMatrix.cpp
    solver/math/src/PardisoSolver.cpp)

# 让CAEMath及链接它的目标能找到公开头文件
target_include_directories(CAEMath PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/solver/math/include")
target_link_libraries(CAEMath PUBLIC VTK::eigen CAENative)

# 数学库关闭该目标的AUTOMOC
set_target_properties(CAEMath PROPERTIES AUTOMOC OFF)

add_library(CAESolver STATIC
  io/src/AbaqusInpReader.cpp
  io/src/InputFingerprint.cpp
  io/src/StepResultIO.cpp

  solver/elements/src/C3D8Element.cpp # C3D8单元几何计算实现
  solver/elements/src/C3D4Element.cpp
  solver/elements/src/C3D10Element.cpp
  solver/materials/src/LinearElastic.cpp # 线性弹性材料实现
  solver/materials/src/MisesPlasticity.cpp
  solver/analysis/src/NonlinearStaticSolver.cpp
  solver/analysis/src/AnalysisProblemBuilder.cpp # 计算问题构建器实现
  solver/analysis/src/ElementStatesManager.cpp
  solver/analysis/src/ExplicitDynamicsSolver.cpp # 显式动力求解器实现
  solver/analysis/src/LinearStaticSolver.cpp # 线性静力求解器实现
  solver/analysis/src/StepAnalysis.cpp
  solver/analysis/src/ModalSolver.cpp
  solver/analysis/src/Pressure.cpp
  solver/analysis/src/StiffnessAssembly.cpp
  solver/analysis/src/KinematicDofs.cpp
)
target_include_directories(CAESolver PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/io/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/model/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/solver/elements/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/solver/materials/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/solver/analysis/include"
)
target_link_libraries(CAESolver PUBLIC CAEMath Qt6::Core)
set_target_properties(CAESolver PROPERTIES AUTOMOC OFF)
if(MSVC)
    target_compile_options(CAESolver PRIVATE /MP8)
endif()

add_subdirectory(geometry)
add_library(CAEModel STATIC io/src/RegionReport.cpp io/src/NativeResults.cpp io/src/NativeDeck.cpp io/src/NativeInput.cpp model/src/Constraints.cpp io/src/NativeProject.cpp model/src/PlateMesh.cpp model/src/PartMesh.cpp model/src/Study.cpp)
target_link_libraries(CAEModel PUBLIC CAEGeometry CAESolver)
set_target_properties(CAEModel PROPERTIES AUTOMOC OFF)
add_executable(cae-solve cli/main.cpp)
target_link_libraries(cae-solve PRIVATE CAESolver)
if(WIN32)
    add_custom_command(TARGET cae-solve POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:Qt6::Core>" "$<TARGET_FILE_DIR:cae-solve>")
endif()

# 主程序与桌面交互回归测试共用同一份窗口实现和图标资源。
add_library(CAEWorkbench STATIC
  ui/src/MainWindow.cpp
  ui/src/MainWindowNative.cpp
  ui/src/MainWindowProject.cpp
  ui/src/MainWindowViews.cpp
  ui/src/MainWindowLayout.cpp
  ui/src/WorkbenchCommands.cpp
  ui/src/ProjectEdits.cpp
  ui/src/ConditionEditor.cpp
  ui/src/ReportDialog.cpp
  ui/src/RegionEditor.cpp
  ui/src/WorkbenchPick.cpp
  ui/src/NativeMarks.cpp
  ui/src/WorkbenchJobs.cpp
  ui/src/PartModule.cpp
  ui/src/PartViewport.cpp
  ui/include/PartModule.h
  ui/include/PartViewport.h
  ui/src/StepManagerDialog.cpp
  ui/src/SectionDialog.cpp
  ui/src/SolveSettingsDialog.cpp
  ui/src/MinimalUi.cpp
  ui/src/MeshViewport.cpp
  
  io/src/DisplacementResultIO.cpp
  io/src/ElasticResultIO.cpp
  visualization/src/vtkScene.cpp
  visualization/src/vtkBuilder.cpp
)

# 添加头文件搜索路径
target_include_directories(CAEWorkbench PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/ui/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/visualization/include"
)

# 将含有 Q_OBJECT 的头文件加入目标，供 AUTOMOC 扫描
target_sources(CAEWorkbench PRIVATE
    ui/include/MainWindow.h
    ui/include/StepManagerDialog.h
    ui/include/SectionDialog.h
    ui/include/MeshViewport.h
)

# 链接 Qt + VTK
target_link_libraries(CAEWorkbench PUBLIC
  CAEModel
  
  Qt6::Widgets
  Qt6::Concurrent
  Qt6::OpenGLWidgets
  Qt6::Svg
  VTK::GUISupportQt
  VTK::RenderingOpenGL2
  VTK::InteractionWidgets
  VTK::RenderingAnnotation
  VTK::RenderingLabel
  VTK::FiltersCore # 链接单元与边线提取模块
  VTK::FiltersGeneral
)

add_executable(CAEStudio WIN32 main.cpp resources/icons.qrc)
target_link_libraries(CAEStudio PRIVATE CAEWorkbench)

# 窗口测试需要支持 OpenGL 的桌面。使用独立临时工程与设置，串行运行。
add_executable(WorkbenchSmoke test/WorkbenchSmoke.cpp resources/icons.qrc)
target_link_libraries(WorkbenchSmoke PRIVATE CAEWorkbench)
add_dependencies(CAEStudio cae-solve)
add_dependencies(WorkbenchSmoke CAEStudio)
add_test(NAME WorkbenchSmoke COMMAND WorkbenchSmoke --ctest
    "${CMAKE_SOURCE_DIR}/abaqus/job1-static" "${CMAKE_SOURCE_DIR}/examples/plate-with-hole.cspart")
set_tests_properties(WorkbenchSmoke PROPERTIES RUN_SERIAL TRUE TIMEOUT 120)
if(MSVC)
    target_compile_options(CAEWorkbench PRIVATE /MP6)
endif()
add_subdirectory(test)

# 检查生成平台
if (MSVC AND CMAKE_GENERATOR_PLATFORM)
  message(STATUS "Generator platform: ${CMAKE_GENERATOR_PLATFORM}")
endif()

# Windows 程序发布与运行依赖部署
if(WIN32)

    # Windows 在进入 main 之前通过私有程序集定位 bin 中的 DLL。
    foreach(exe CAEStudio cae-solve WorkbenchSmoke)
        target_sources(${exe} PRIVATE resources/CAEStudio.manifest)
    endforeach()
    install(TARGETS cae-solve RUNTIME DESTINATION .)
    install(FILES README.md ARCHITECTURE.md DESTINATION .)
    install(FILES examples/VALIDATION.md test/fixtures/A-v2.caeproj test/fixtures/B-v2.caeproj DESTINATION examples)
    foreach(study C D)
        file(READ "${CMAKE_SOURCE_DIR}/examples/${study}/${study}.caeproj" project_json)
        string(JSON companion GET "${project_json}" result file)
        if(NOT companion MATCHES "^caestudio-[a-f0-9]+[.]results$")
            message(FATAL_ERROR "Invalid example result file")
        endif()
        install(FILES "examples/${study}/${study}.caeproj" "examples/${study}/${study}.inp"
                      "examples/${study}/${companion}" DESTINATION "examples/${study}")
    endforeach()
    install(FILES examples/A.caeproj examples/B.caeproj examples/plate-with-hole.cspart examples/plateB1.inp
            DESTINATION examples)
    set(bin_manifest_header [=[<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">
  <assemblyIdentity type="win32" name="bin" version="1.0.0.0" />
]=])
    # 开发目录将链接目标的运行库放在 EXE 旁，防止 PATH 中另一套 Qt 抢先加载。
    # Qt 插件从同一套 SDK 读取。安装目录仍使用下方部署脚本生成的独立 qt.conf。
    add_custom_command(TARGET CAEStudio POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_RUNTIME_DLLS:CAEStudio> "$<TARGET_FILE_DIR:CAEStudio>"
        COMMAND_EXPAND_LISTS VERBATIM
    )
    file(GENERATE OUTPUT "$<TARGET_FILE_DIR:CAEStudio>/qt.conf"
        CONTENT "[Paths]\nPrefix = $<TARGET_FILE_DIR:Qt6::Core>/..\n")
    file(GENERATE OUTPUT "$<TARGET_FILE_DIR:CAEStudio>/bin.manifest"
        CONTENT "${bin_manifest_header}</assembly>\n")

    install(TARGETS CAEStudio RUNTIME_DEPENDENCY_SET cae_dependencies
        RUNTIME DESTINATION .
    )
    install(RUNTIME_DEPENDENCY_SET cae_dependencies
        DIRECTORIES "$<TARGET_FILE_DIR:VTK::CommonCore>" "${CAE_OCCT_BIN}"
        PRE_INCLUDE_REGEXES "^vtk" "^[Tt][Kk].*\\.dll$"
        PRE_EXCLUDE_REGEXES ".*"
        RUNTIME DESTINATION bin
    )

    # qt.conf 跟随主程序，Qt 动态库与 VTK 动态库放在一起。
    qt_generate_deploy_script(
        TARGET CAEStudio
        OUTPUT_SCRIPT deploy_script
        CONTENT [[
            set(QT_DEPLOY_BIN_DIR ".")
            qt_deploy_runtime_dependencies(
                EXECUTABLE "$<TARGET_FILE:CAEStudio>"
                BIN_DIR "bin"
                GENERATE_QT_CONF
            )
        ]]
    )
    # 将命令行传入的相对 --prefix 转换为 Qt 需要的绝对路径。
    install(CODE [[
        cmake_path(ABSOLUTE_PATH CMAKE_INSTALL_PREFIX NORMALIZE OUTPUT_VARIABLE QT_DEPLOY_PREFIX)
    ]])
    # 普通 PowerShell 没有开发者终端的环境变量。让 windeployqt 也能找到
    # 当前 VS 的 VC++ 安装程序和 Windows SDK 的 DirectX 编译器。
    if(MSVC AND EXISTS "${CMAKE_GENERATOR_INSTANCE}/VC/Redist")
        file(TO_NATIVE_PATH "${CMAKE_GENERATOR_INSTANCE}/VC" vc_root)
        install(CODE "set(ENV{VCINSTALLDIR} [==[${vc_root}\\]==])")
    endif()
    if(MSVC AND CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION)
        get_filename_component(rc_dir "${CMAKE_RC_COMPILER}" DIRECTORY)
        get_filename_component(sdk_root "${rc_dir}/../../.." ABSOLUTE)
        # VS generators may report the resource compiler as just "rc".
        if(NOT IS_ABSOLUTE "${CMAKE_RC_COMPILER}" AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.24)
            cmake_host_system_information(RESULT kits QUERY WINDOWS_REGISTRY
                "HKLM/SOFTWARE/Microsoft/Windows Kits/Installed Roots" VALUE "KitsRoot10" VIEW 64)
            if(kits)
                file(TO_CMAKE_PATH "${kits}" sdk_root)
            endif()
        endif()
        if(EXISTS "${sdk_root}/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64/dxcompiler.dll")
            # windeployqt expects the same native separators as the VS developer shell.
            file(TO_NATIVE_PATH "${sdk_root}" kits_root)
            install(CODE "set(ENV{WindowsSdkDir} [==[${kits_root}\\]==])
                          set(ENV{WindowsSDKVersion} [==[${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}\\]==])")
        endif()
    endif()
    install(SCRIPT "${deploy_script}")

    install(CODE "set(bin_manifest [=[${bin_manifest_header}]=])")
    install(CODE [[
        set(bin_dir "${QT_DEPLOY_PREFIX}/bin")
        file(GLOB libraries RELATIVE "${bin_dir}" "${bin_dir}/*.dll")
        foreach(library IN LISTS libraries)
            string(APPEND bin_manifest "  <file name=\"${library}\" />\n")
        endforeach()
        file(WRITE "${bin_dir}/bin.manifest" "${bin_manifest}</assembly>\n")
        # Windows 根据 EXE 时间戳缓存程序集信息，更新依赖后需刷新。
        file(TOUCH_NOCREATE "${QT_DEPLOY_PREFIX}/CAEStudio.exe" "${QT_DEPLOY_PREFIX}/cae-solve.exe")
    ]])
endif()
