# CAEStudio 构建与发布（Windows x64）

当前项目使用 Visual Studio 2022（C++ 桌面开发）、CMake 3.21 及以上版本、Qt 6.9.1（MSVC 2022 x64）和 VTK 9.5.0。发布前，先编译并安装启用 Qt 6 支持的 VTK Release x64 动态库。若安装路径不同，请更新 [CMakeLists.txt](CMakeLists.txt) 中的 `CMAKE_PREFIX_PATH`。

## 使用 VS Code 和 CMake Tools

1. **配置并生成**　打开项目根目录，在 CMake 面板的 **Configure** 下选择 Visual Studio 2022 amd64 工具链和 **Release**，执行 `CMake: Configure`，生成 `build/CAEStudio.sln`。
2. **编译**　在 **Build** 下选择 `CAEStudio`，点击构建按钮，生成 `build/Release/CAEStudio.exe`。
3. **安装**　在 **Pinned Commands（固定的命令）** 中运行 **Install**，将主程序、Qt 插件和运行库部署到 `build/dist/`。
4. **打包**　在项目根目录的 PowerShell 终端执行 `.\package.ps1`。脚本检查发布文件后生成 `build/CAEStudio-win64-yyyyMMdd-HHmmss.zip`。

## 使用命令行

也可以在 Visual Studio 2022 开发者 PowerShell 中进入项目根目录，依次执行以下命令。

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -T host=x64
cmake --build build --config Release --target CAEStudio
cmake --install build --config Release --prefix build/dist
.\package.ps1
```

## 运行发布版

将整个 ZIP 解压到同一目录，双击根目录的 `CAEStudio.exe`。请保留同级的 `qt.conf`、`bin/`、`plugins/` 和 `translations/`。如果系统提示缺少 VC++ 运行库，请运行 `bin/vc_redist.x64.exe` 安装后再启动。
