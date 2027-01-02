# CAEStudio 构建与发布（Windows x64）

当前项目使用 Visual Studio 2022（C++ 桌面开发）、CMake 3.21 及以上版本、Qt 6.9.1（MSVC 2022 x64）、VTK 9.5.0 和 Open CASCADE Technology 7.9.1。构建前先安装启用 Qt 6 支持的 VTK 和 OCCT 的 Release x64 动态库。若安装路径不同，请更新 [CMakeLists.txt](CMakeLists.txt) 中的 `CMAKE_PREFIX_PATH`，并用 `-DOpenCASCADE_DIR=D:/3rd/OCCT-install/cmake` 指向包含 `OpenCASCADEConfig.cmake` 的目录。

## 创建和编辑部件

启动时主窗口最大化。顶部模块栏在**部件**、**网格与分析**、**可视化**之间切换。拖动左侧模型树右边和消息区上方的分隔条可调整大小。

1. 按 `Ctrl+P` 或双击模型树中的**部件**。输入名称，选择长方体、圆柱体或球体。长方体从原点向正向延伸，圆柱体沿 Z 正方向拉伸，球心在原点。尺寸使用自行约定的一致长度单位。
2. 选择**形状 → 切除通孔**，输入 XY 孔心及半径，沿 Z 轴贯穿整个实体。每个孔必须完全在投影轮廓内，孔之间不能相交或相切。
3. 双击树中的基体或通孔修改尺寸。右键可删除通孔或整个部件。`Ctrl+Z` 撤销，`Ctrl+Y` 重做。单击实体表面高亮整面并查看面积。**部件 → 几何属性**显示体积、表面积和形心。
4. `Ctrl+S` 将当前部件列表和特征参数写入 `.cspart` 文件。`Ctrl+Shift+O` 打开 [带孔板样例](examples/plate-with-hole.cspart)，它的体积约为 140575.222，形心为 (50, 25, 15)。

用 `Ctrl+O` 打开已有 INP 工作目录，返回部件模块时保留当前的几何编辑。两种数据独立管理。部件视口的三角片仅用于显示，暂未提供几何到有限元网格的转换或 INP 导出。

桌面交互测试需要 OpenGL。可在构建后执行以下命令，在隐藏窗口中测试建模、几何选面、保存重开、模块切换、INP 导入、静力求解和多视口云图。求解使用临时目录中的输入副本。

```powershell
cmake --build build --config Release --target WorkbenchSmoke
New-Item -ItemType Directory -Path build/part-check -Force
.\build\Release\WorkbenchSmoke.exe build/part-check abaqus/job1-static examples/plate-with-hole.cspart
```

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

## 求解前查看分析步

用 `Ctrl+O` 按完整模型方式读取 INP。在求解与后处理工具栏点击列表图标，或按 `Ctrl+I` 打开**分析步管理器**。单击表格中的一行同步主视图并打开该步详情，按 `Esc` 返回列表。也可以用方向键选行，按回车打开详情。

荷载、约束、场输出三列分别绘制来源。沿青色箭头可从来源步追踪到接收步，分叉表示多个步取自同一步，箭头上的加号表示本步还有新定义。蓝色实点表示本步定义，空心菱形表示初始条件，橙色回转箭头表示重置，灰色空心圆表示默认设置或模型级定义。悬停可查看来源及数量。

- **分析参数**显示分析类型、步时长或模态阶数、增量参数及原始 `*STEP` 行。线性静力一次求解，几何非线性暂按小变形处理。
- **输出**显示全域场输出来源、变量和实际保存频率。历史输出暂不支持。
- **集中荷载**与**边界与耦合**显示解析后的条件、节点或节点集、方向、数值和来源。荷载按输入条目计数，节点集的参考值为单节点值。约束按自由度计数，每组运动耦合另计一条。

步定义为只读。需要修改时，编辑 INP 后重新加载。点击工具栏的滑杆图标或按 `F5` 单独打开**求解设置**，查看导入提示并选择求解方法。静力求解选项适用于本次任务的静力步。点击**求解全部分析步**才会按输入顺序计算并保存结果。

## 计算固有频率与振型

在 CAEStudio 中按 `Ctrl+O` 选择 [modal.inp](abaqus/modal/modal.inp) 所在目录，按 `F5` 后点击**求解全部分析步**，查看日志中的各阶固有频率，再按 `Ctrl+R` 查看 `MODES` 步。滑块和阶次输入框可切换振型，云图可选 `|U|` 或各方向分量。该四面体算例的前五阶频率约为 4.10936、4.62728、7.11763、7.11763、8.93921 Hz。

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

## 多视口对比

在网格与分析或可视化模块中，点击**视口 → 新增视图**，复制当前画面并选中新视口。两个视口左右并排，三个视口上排两个、下排一个居中，四个视口按两行两列排列。点击画面或视口标题切换选中状态，青绿色边框标出当前视口。点击视口右上角的 × 关闭该视口。

- 按 `Ctrl+R` 设置当前视口的云图分量和色标。保持面板打开，点击另一视口即可切换设置对象。例如，左侧查看位移 U2，右侧查看应力 S33。
- 点击新增视图旁的**视角联动**链条图标，其他视口立即对齐当前视口。在任一视口旋转、平移、缩放或按 `Ctrl+0` 适应窗口，其余视口同步跟随。再次点击即可独立调整视角。
- 所有视口共用模型、分析步、结果帧、变形比例、剖切面和荷载与约束显示。切换分析步时，若新步缺少原结果量，相应视口会切换到首个可用分量。

## 剖切视图

读取模型或仅预览网格后，点击左侧工具栏的剖切图标，或按 `Ctrl+J`。默认沿 XY 面居中剖切，保留 Z 坐标较小的一侧。拖动滑块或输入坐标即可移动剖面，`≤` 和 `≥` 表示当前保留侧。

- **XY / YZ / XZ** 分别沿 Z、X、Y 方向移动。**自定义**可输入任意非零法向量，距离是沿单位法向量从坐标原点量取的有符号距离。修改方向后剖面自动居中。
- **反向保留**切换显示侧。**正视剖面**将视角转到被切去的一侧，垂直看向截面。**居中**回到该方向投影范围的中点。
- 网格截面以橙色填充。开启云图后，截面显示当前节点场的插值结果，色标与完整模型一致。移动范围以原始网格为准，剖面固定在空间中，变形或切换结果帧时截面随结构更新。
- 点击**恢复完整**、关闭面板或再按 `Ctrl+J` 即可取消剖切。剖切只影响显示，原始网格、求解输入和结果文件保持不变。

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
