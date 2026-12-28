# CAEStudio 构建与发布（Windows x64）

当前项目使用 Visual Studio 2022（C++ 桌面开发）、CMake 3.21 及以上版本、Qt 6.9.1（MSVC 2022 x64）和 VTK 9.5.0。发布前，先编译并安装启用 Qt 6 支持的 VTK Release x64 动态库。若安装路径不同，请更新 [CMakeLists.txt](CMakeLists.txt) 中的 `CMAKE_PREFIX_PATH`。

## 使用 VS Code 和 CMake Tools

1. **配置并生成**　打开项目根目录，在 CMake 面板的 **Configure** 下选择 Visual Studio 2022 amd64 工具链和 **Release**，执行 `CMake: Configure`，生成 `build/CAEStudio.sln`。
2. **编译**　在 **Build** 下选择 `CAEStudio`，点击构建按钮，生成 `build/Release/CAEStudio.exe`。Windows 构建会将对应版本的运行库复制到程序旁，开发目录中的 `qt.conf` 使用同一套 Qt SDK 的插件，避免混用 Anaconda 等环境的 Qt。
3. **安装**　在 **Pinned Commands（固定的命令）** 中运行 **Install**，将主程序、Qt 插件和运行库部署到 `build/dist/`。
4. **打包**　给未安装 oneMKL 的电脑发布时，使用下方带 `-WithMKL` 的命令。只运行 `.\package.ps1` 会生成不含 Intel 运行库的轻量包。

## 使用命令行

在项目根目录的 PowerShell 中执行以下命令。并行版使用开发机上同一套 Intel oneAPI 2026.1 的 oneMKL 和编译器 OpenMP 运行库。按本机安装位置调整 `-OneApiRoot`。

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -T host=x64
cmake --build build --config Release --target CAEStudio
cmake --install build --config Release --prefix build/dist
.\package.ps1 -WithMKL -OneApiRoot 'D:\Program Files (x86)\Intel\oneAPI'
```

请分发生成的 `build/CAEStudio-win64-mkl-yyyyMMdd-HHmmss.zip`。脚本在临时目录中加入 CPU 运行库、许可文件及第三方声明，隔离系统搜索路径并实际求解一个线性方程组，核对加载的 DLL 路径后再压缩。原有 `build/dist` 和轻量包都不含 MKL。发布前请查看包内 `licenses/Intel` 下的许可条款。

**新机使用**　将 ZIP 完整解压到 Windows x64 电脑。若未安装对应的 Microsoft VC++ x64 运行库，先运行 `bin\vc_redist.x64.exe`。随后启动 `CAEStudio.exe`，无需安装 oneAPI 或配置 PATH。保留与 EXE 同级的 `mkl`、`bin`、`plugins` 目录。在解压目录中也可执行下列自检。

```powershell
(Start-Process .\CAEStudio.exe -ArgumentList '--check-pardiso' -WindowStyle Hidden -Wait -PassThru).ExitCode
```

退出码 0 表示随包的并行后端完成了分解和回代。2 表示后端不可用，3 表示结果有误，4 表示加载的库与随包版本或位置不符，5 表示求解异常。自检不衡量实际加速比。

## 计算固有频率与振型

在 CAEStudio 中按 `Ctrl+O` 选择 [modal.inp](abaqus/modal/modal.inp) 所在目录，按 `F5` 求解并查看日志中的各阶固有频率，再按 `Ctrl+R` 查看 `MODES` 步。滑块和阶次输入框可切换振型，云图可选 `|U|` 或各方向分量。该四面体算例的前五阶频率约为 4.10936、4.62728、7.11763、7.11763、8.93921 Hz。

在线弹性实体模型中定义正密度 `*Density` 和边界条件后，可加入以下分析步。

```text
*Step, name=MODES, perturbation
*Frequency, eigensolver=Lanczos, normalization=MASS
5,
*Output, field
*Node Output
U
*End Step
```

阶数应为正整数且不超过自由度数。频率单位为模型时间单位的倒数，界面的 Hz 对应以秒为时间单位的模型。刚体模态计入请求阶数。每阶振型按单位广义质量归一化，分量表示相对振动形状。

支持 C3D4、C3D8、C3D8R、C3D10、齐次位移约束和运动耦合。模态步可与线弹性静力步按顺序执行，采用初始弹性刚度，暂不计算预应力效应。模态步仅支持节点场输出 `U`。

## 在变形后的结构上查看云图

按 `Ctrl+R` 打开后处理面板，选择分析步和帧，勾选 **显示变形**。几何形状由当前帧的完整节点位移 `U` 决定，可以在变形后的结构上查看位移、应力、应变或反力云图。关闭 **显示云图** 可单独查看变形。未保存 `U` 的分析步无法显示变形。

默认启用 **自动放大**，将最大显示位移调整到模型包围盒最长边的约 10%。每阶振型单独计算系数，同一时程的各帧共用一个系数。手动输入 **放大系数** 并按回车即可切换到手动模式。点击 **1×** 按原始位移值显示，设为 0 或取消 **显示变形** 可恢复原形。放大只影响显示坐标，色标和结果文件保持原值。模态步的 `U` 是归一化振型，不能用来读出实际振幅。

## 大模型求解与计时

建议用 Release 构建，选择约化法。Windows x64 下，界面为至少 3000 个节点的线弹性模型优先选择本机可用的 Intel MKL PARDISO 并行直接法，其他情况默认使用 Eigen Cholesky。两种直接法均可在模态步与相同支承的静力步间复用刚度分解。日志会逐步显示耗时，首步包含单元构建，总时间包含结果保存。

PARDISO 使用 oneMKL LP64 和 Intel OpenMP。默认优先使用 EXE 旁的 `mkl` 目录。没有该目录时，从 `MKLROOT` 或 `PATH` 查找完整的外部运行库，支持 `mkl_rt.3.dll` 和 `mkl_rt.2.dll`。显式设置 `CAE_MKL_DIR` 会覆盖上述查找顺序。若已有环境变量，请确认 `MKL_INTERFACE_LAYER` 为 `LP64`、`MKL_THREADING_LAYER` 为 `INTEL`，或取消这两项设置。线程数还会受 `MKL_NUM_THREADS` 和 `OMP_NUM_THREADS` 影响。

如已有同一份 `beam.inp` 的六步参考结果，可用以下命令复测。计时范围从求解开始到临时结果文件写完，之后再核对各阶频率、振型、静力位移、反力、反力矩及积分点应力应变。参考文件只读。

```powershell
cmake --build build --config Release --target DisplacementResultSmoke
.\build\test\Release\DisplacementResultSmoke.exe --benchmark abaqus/beam/beam.inp abaqus/beam/beam.results
```

## 运行发布版

将整个 ZIP 解压到同一目录，双击根目录的 `CAEStudio.exe`。请保留同级的 `qt.conf`、`bin/`、`plugins/` 和 `translations/`。如果系统提示缺少 VC++ 运行库，请运行 `bin/vc_redist.x64.exe` 安装后再启动。
