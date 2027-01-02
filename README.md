# CAEStudio 构建与发布（Windows x64）

当前项目使用 Visual Studio 2022（C++ 桌面开发）、CMake 3.21 及以上版本、Qt 6.9.1（MSVC 2022 x64）、VTK 9.5.0 和 Open CASCADE Technology 7.9.1。构建回归测试还需 Python 3 解释器及标准库，发布版运行无需 Python。构建前先安装启用 Qt 6 支持的 VTK 和 OCCT 的 Release x64 动态库。若安装路径不同，请更新 [CMakeLists.txt](CMakeLists.txt) 中的 `CMAKE_PREFIX_PATH`，并用 `-DOpenCASCADE_DIR=D:/3rd/OCCT-install/cmake` 指向包含 `OpenCASCADEConfig.cmake` 的目录。

## 创建和编辑部件

启动时主窗口最大化。在模型树右边的上下文栏切换模块。菜单和双列工具箱随模块更新，模型和结果共用左侧树区。单击定位，双击或按 Enter 执行默认操作，右键打开对象菜单。拖动树和消息区的分隔条调整比例，重启后恢复。通过 **视图 → 恢复默认布局** 重置。工具组可长按或点箭头展开，选中后保留本次工具。灰色预留命令会提示“暂未实现”。

1. 按 `Ctrl+P` 或双击模型树中的**部件**。输入名称，选择长方体、圆柱体或球体，点**继续**，核对尺寸并确认。也可从**形状**菜单直接创建。长方体从原点向正向延伸，圆柱体沿 Z 正方向拉伸，球心在原点。尺寸使用自行约定的一致长度单位。
2. 选择**形状 → 切除通孔**，输入 XY 孔心及半径，沿 Z 轴贯穿整个实体。每个孔必须完全在投影轮廓内，孔之间不能相交或相切。
3. 双击树中的基体或通孔修改尺寸。右键可删除通孔或整个部件。`Ctrl+Z` 撤销，`Ctrl+Y` 重做。单击实体表面高亮整面并查看面积。**部件 → 几何属性**显示体积、表面积和形心。
4. `Ctrl+S` 将当前部件列表和特征参数写入 `.cspart` 文件。`Ctrl+Shift+O` 打开 [带孔板样例](examples/plate-with-hole.cspart)，它的体积约为 140575.222，形心为 (50, 25, 15)。

用 **文件 → 打开 INP 工作目录**（`Ctrl+O`）选择只含一个 INP 的文件夹，导入后可从 **模型 → 已导入模型** 返回。顶部**工作目录**只设置文件对话框的起始目录。导入保留部件编辑。部件视口的三角片仅用于显示。原生工程和导入模型共用分析视口，切换分析模型后可回到部件重新划网。

## 从空工程进行一次线弹性静力分析

按 `Ctrl+Alt+N` 新建工程。在上下文栏切换模块，从菜单、工具箱或模型树执行命令。使用 mm、N、MPa 一致单位。可直接通过 **文件 → 打开工程**（`Ctrl+Alt+O`）载入 [A 长方体](examples/A.caeproj) 或 [B 带孔板](examples/B.caeproj)，也可将工程路径作为 CAEStudio.exe 的参数。

| 模块 | A 单轴位移 | B 通孔板压力 |
|---|---|---|
| Part 部件 | 新建长方体 100 × 50 × 30 | 采用同一尺寸，再切除通孔，孔心 (50, 25)，半径 10，沿 Z 贯穿 |
| Property 属性 | 整体实体截面，E = 210000，ν = 0 | E = 210000，ν = 0.3 |
| Assembly 装配 | 启用 Instance-1 恒等实例 | 同 A |
| Step 分析步 | 启用 Static-1 小变形静力步 | 同 A |
| Load 载荷 | 固定 XMin，XMax 指定 U1 = 0.1 | 固定 XMin，XMax 均布面压力 +1，正值向内 |
| Mesh 网格 | 全局种子 20 或 10，结构化 C3D8 | 种子 8，弦高上限 0.2，沿厚度挤出 C3D4 |
| Job 作业 | 默认 Native CSR PCG，点击提交，查看消息区 | 同 A |
| Visualization 可视化 | 查看 U1、RF1、S11 和 E11 | 查看 U1 和孔边 S11，可拾取单元查看积分点 |

### 建模和提交顺序

1. 在 **属性 → 材料** 输入 E、ν。到 **截面** 创建均质实体截面，引用材料。选择 **赋予 → 赋予截面**，在视口点击实体，点下方 **完成**，确认截面。取消赋予后仍保留材料和截面。
2. 切到 **装配 → 实例** 创建恒等实例，再到 **分析步 → 静力步** 在只读的 Initial 后创建 Static-1。
3. 切到 **载荷 → 边界条件 → 创建边界条件**。保留 BC-Fixed、Initial、Mechanical 和 Symmetry/Antisymmetry/Encastre，点 **继续**。用 **视图 → 左视** 看向 XMin，单击端面，再点 **完成**，确认 ENCASTRE。固定 U1、U2、U3，后续静力步继承。
4. A 选 **边界条件 → 指定位移**，B 选 **载荷 → 均布面压力**，检查静力步和类型后点 **继续**。用 **视图 → 右视** 单击 XMax，完成选区后填写表中数值。正压力指向内部。替换驱动区域类型需显式确认。可通过各自管理器编辑区域、参数或删除。
5. 选区时悬停预选，左键替换，点空白清除，也可在底部按面名选择。按 Enter、中键单击或点 **完成** 确认，右键可返回，Esc 取消。按住左键旋转、中键平移，滚轮缩放。多面选择用 Shift 追加，Ctrl 移除。
6. 在 **网格 → 种子 → 全局种子** 输入尺寸及孔板弦高，先检查离散数量。再点 **网格 → 生成网格** 和 **验证网格**，消息区显示体积、质量和边界计数。网格控制、单元类型显示当前部件支持的方案。
7. 在 **作业 → 创建作业** 确认 Job-1 和后端，点 **提交作业**，在 **监视** 查看迭代和原系统残差。缺项可在作业管理器双击定位。成功后仍停在作业模块，点 **查看结果**。从结果工具栏选择 U、RF、S、E 及分量，或按 `Ctrl+R` 详细设置。应力云图为节点外推平均，拾取单元可查看积分点。按 `Ctrl+0` 适应窗口。
8. 用 **Ctrl+Alt+S** 保存 v3 工程，用 **Ctrl+Alt+Shift+S** 另存副本。尚未完成的模型也能保存。v1、v2 打开时迁移，显式保存才更新文件。单独保存 .cspart 不会清除工程修改标记。

### 从三向压力 C 转为混合载荷 D

从 [C 工程](examples/C/C.caeproj) 或 [D 工程](examples/D/D.caeproj) 开始时，直接在 **作业 → 查看结果** 检查已验证的场量。也可按以下过程独立重建。

1. 新建 100 × 50 × 30 的长方体，按上面的步骤创建材料、赋予截面、创建实例和 Static-1。E = 210000 MPa，ν = 0.3。无需创建固定端。
2. 在 **载荷** 模块用 **工具 → 集合 → 创建集合** 建 Set-X0、Set-Y0、Set-Z0，分别点选 XMin、YMin、ZMin。也可在下方按面名补选。用 **工具 → 表面 → 创建表面** 建 End-X 选 XMax，再建 Side-YZ 选 YMax，转到顶视后按 Shift 点 ZMax。提示为 2 面时按 Enter。区域管理器可预览、重选、改名和检查引用。
3. 在 **边界条件 → 指定位移** 依次建 BC-X、BC-Y、BC-Z，选择 Initial，各自复用上述集合。继续、确认区域后，分别只给 U1、U2、U3 中的一个填 0。其余留空表示自由。通过 **载荷 → 均布面压力** 建 P-X 和 P-YZ，均在 Static-1 生效，分别选择 End-X、Side-YZ，输入 1、2 MPa。双击树中已有对象编辑。初始条件只允许零值，均匀正压向内，负压反向。
4. 生成种子 20 的网格。创建 Job-1，在 **作业 → 数据检查** 核对 54 个约束自由度和 31 个压力单元面。双击问题定位。提交后查看结果，选择 **结果 → 区域查询与平衡**，核对当前来源、步帧、区域和变量。Side-YZ 面积 8000 mm²，合力 (0, −6000, −10000) N。全模型按节点和约束方向去重。表格最多预览 500 条，**导出 CSV** 写出全部所选记录。S/E 原值取关联单元积分点，节点外推平均另列。INP 按模型单位查询，静力平衡和约束反力合计限原生模型。
5. 保存 C。回到作业，用 **写出输入文件** 导出到独立空目录中的 C.inp。写出命令只接受新文件。此子集供 CAEStudio 复读和求解，映射注释记录安全内部名与原对象 ID。可用下方 CLI 命令复算。导入结果时用 Ctrl+O 选择只含这一份 INP 的目录，每套输入与同主名结果放在一起。导入前先保存，切换会卸载原生分析网格。
6. 在 C 的原生模型中新增集合 Set-X1 选 XMax，建 BC-Drive，选择 Static-1 和 Set-X1，仅填 U1 = 0.01 mm。确认替换 P-X，核对 P-YZ、三个初始约束和原网格仍在。原结果随物理输入变更而过期。再次提交，查 Set-X0、Set-X1 的 RF1 应为 −29700、+29700 N。用**工程另存为**保存 D。C、D 是两次提交，各只有一个求解步。
7. 移动或备份工程时，连同 JSON 的 result.file 指定的同目录 **caestudio-*.results** 一并复制，最方便的方式是复制整个工程目录。保存成功结果会新建唯一的同伴文件，旧同伴可能保留。缺失、损坏或错配时模型仍可打开，按作业提示重新提交并保存。v1/v2 的历史文本仅供查阅。改几何或种子后需重新划网，改材料、载荷、边界或后端后保留网格并复算。

原生分析限一个长方体或单 Z 向圆孔板、一个截面和恒等实例、一个小变形线弹性静力步、一个可重复提交的作业。允许多个集合、表面、边界条件与互不重复的压力面。圆孔用外切多边形离散，弦高控制孔边顶点向外偏离圆的最大距离。网格上限为 50 万个单元，极端种子、间隙或弦高组合可能被拒绝。多部件、圆柱和球体几何使用 `.cspart`。原生提交直接使用内存 FEModel。

## 无界面求解和数值复验

`cae-solve input.inp output.results [eigen|native|pardiso] [reduction|penalty]` 默认使用 Eigen Cholesky 和约化法。读取、求解或写入失败时返回非零值，并在标准错误输出阶段和原因。把结果保存在输入文件旁并使用相同主文件名，可在桌面导入后查看。

```powershell
cmake --build build --config Release --target ALL_BUILD WorkbenchSmoke -- /m:1 /nr:false
ctest --test-dir build -C Release --output-on-failure
New-Item -ItemType Directory -Force build/phase/cli
Copy-Item abaqus/job1-static/job1.inp build/phase/cli
.\build\Release\cae-solve.exe build/phase/cli/job1.inp build/phase/cli/job1.results native reduction

# 以下工程只需要 C++17 编译器和 CMake
cmake -S solver/math -B build/phase/math -G "Visual Studio 17 2022" -A x64 -T host=x64
cmake --build build/phase/math --config Release
ctest --test-dir build/phase/math -C Release -V
```

压力 INP 子集使用 `*Surface, type=ELEMENT, name=...` 下的显式单元号和 S 面号，以及单个线弹性静力步内 `*Dsload` 下的 `面名, P, 数值`。重复或无效面会报错。暂不支持 `*DLOAD`、压力幅值、耦合压力和压力跨步继承。可直接使用 [B 粗网格 INP](examples/plateB1.inp)。

运行 CTest 后，`StaticSmoke` 和 `PlateLoadSmoke` 分别在 `build/test/runs/<独立编号>` 下生成 `blockA1`、`blockA2` 和 `plateB1` 到 `plateB3`。每个目录包含同名 INP 和按 ID 输出的 `native.csv`。具备 Abaqus/Standard 2024 许可的机器可在全新目录运行以下对照。结果的 U、RF 按节点，S 按单元和积分点比较，分量按照 ODB 字段标签排列。

```powershell
$root = (Get-Location).Path
$check = New-Item -ItemType Directory -Path ("build/phase/abaqus-" + [guid]::NewGuid())
Push-Location $check.FullName
try {
    # 从两条 CTest 的 Numerical fixtures in 日志取得 A、B 各自输出目录，设为 $runA、$runB。
    $fields = New-Item -ItemType Directory -Path (Join-Path $check.FullName 'fields')
    foreach ($n in 'blockA1','blockA2','plateB1','plateB2','plateB3') {
        $source = if ($n.StartsWith('block')) { $runA } else { $runB }
        Copy-Item "$source/$n" $fields.FullName -Recurse
        Copy-Item "$source/$n/$n.inp" .
        abaqus job=$n cpus=1 interactive
        if ($LASTEXITCODE -ne 0 -or !(Test-Path "$n.odb")) { throw "Abaqus failed for $n" }
    }
    abaqus python "$root/test/compare_plate_odb.py" $fields.FullName blockA1 blockA2 plateB1 plateB2 plateB3
    if ($LASTEXITCODE -ne 0) { throw "ODB comparison failed" }
} finally { Pop-Location }
```

[数值验收记录](examples/VALIDATION.md) 给出了模型范围、单位、网格、残差和对照容差。

## 桌面交互回归

CTest 包含 WorkbenchSmoke，需要支持 OpenGL 的 Windows 桌面。自动测试将设置和工程放到独立临时目录。可在构建后执行以下命令，在隐藏窗口中测试建模、几何选面、保存重开、模块切换、INP 导入、静力求解和多视口云图。求解使用临时目录中的输入副本。

```powershell
cmake --build build --config Release --target WorkbenchSmoke
$out = New-Item -ItemType Directory -Path ("build/phase/ui-" + [guid]::NewGuid().ToString("N"))
.\build\Release\WorkbenchSmoke.exe $out.FullName abaqus/job1-static examples/plate-with-hole.cspart
```

## 使用 VS Code 和 CMake Tools

1. **配置并生成**　打开项目根目录，在 CMake 面板的 **Configure** 下选择 Visual Studio 2022 amd64 工具链和 **Release**，执行 `CMake: Configure`，生成 `build/CAEStudio.sln`。
2. **编译**　在 **Build** 下选择 `CAEStudio`，点击构建按钮，生成 `build/Release/CAEStudio.exe`。Windows 构建会将对应版本的运行库复制到程序旁，开发目录中的 `qt.conf` 使用同一套 Qt SDK 的插件，避免混用 Anaconda 等环境的 Qt。
3. **安装**　在 **Pinned Commands（固定的命令）** 中运行 **Install**，将主程序、Qt 插件和运行库部署到 `build/dist/`。
4. **打包**　给未安装 oneMKL 的电脑发布时，使用下方带 `-WithMKL` 的命令。只运行 `.\package.ps1` 会生成不含 Intel 运行库的轻量包。

## 使用命令行

在项目根目录的 PowerShell 中执行以下命令。并行版使用开发机上同一套 Intel oneAPI 2026.1 的 oneMKL 和编译器 OpenMP 运行库。按本机安装位置调整 `-OneApiRoot`。

```powershell
$build = "build/v3-" + [guid]::NewGuid().ToString("N")
cmake -S . -B $build -G "Visual Studio 17 2022" -A x64 -T host=x64
cmake --build $build --config Release --target ALL_BUILD -- /m:3 /nr:false
ctest --test-dir $build -C Release --output-on-failure --no-tests=error
cmake --install $build --config Release --prefix "$build/dist"
.\package.ps1 -BuildDir $build -InstallDir "$build/dist"
.\package.ps1 -BuildDir $build -InstallDir "$build/dist" -WithMKL -OneApiRoot 'D:\Program Files (x86)\Intel\oneAPI'
Get-ChildItem "$build/*.zip" | ForEach-Object { .\test\VerifyRelease.ps1 -BuildDir $build -Archive $_.FullName }
```

已有安装目录需保留时，请用新的 `--prefix`，并向两种打包命令传入相同的 `-InstallDir <目录>`。运行发布自检前还需构建 WorkbenchSmoke。

请分发生成的 `<构建目录>/CAEStudio-win64-mkl-yyyyMMdd-HHmmss.zip`。脚本在临时目录中加入 CPU 运行库、许可文件及第三方声明，隔离系统搜索路径并实际求解一个线性方程组，核对加载的 DLL 路径后再压缩。原有 `build/dist` 和轻量包都不含 MKL。发布前请查看包内 `licenses/Intel` 下的许可条款。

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

在网格、作业、INP 或可视化模块中，点击**视口 → 新增视图**，复制当前画面并选中新视口。两个视口左右并排，三个视口上排两个、下排一个居中，四个视口按两行两列排列。点击画面或视口标题切换选中状态，青绿色边框标出当前视口。点击视口右上角的 × 关闭该视口。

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

## 验证解压包

构建 WorkbenchSmoke 后，在仓库根目录执行 `.\test\VerifyRelease.ps1 -BuildDir <构建目录> -Archive <ZIP路径>`。脚本为每次验证创建单独目录，清除子进程中的 Qt 和 Intel 环境变量，PATH 仅保留 Windows 系统路径。先运行解压包中的 CAEStudio 工程自检、命令行静力分析和适用的 PARDISO 自检，再将外部 WorkbenchSmoke 驱动复制进测试目录验证建模、复算和云图，覆盖随包 v1、归档 v2、带结果的 v3 样本，以及驱动新保存的 v3 A/B/C/D、独立回算、损坏降级、CSV 和双视口。该驱动不随 ZIP 分发。

在解压根目录也可以运行 `(Start-Process .\CAEStudio.exe -ArgumentList '--check-project examples\B.caeproj' -WindowStyle Hidden -Wait -PassThru).ExitCode`。返回 0 表示资源、工程、求解后端、自由度残差和 U、RF、S、E 云图检查成功。10–14 分别表示工程或资源、提交、作业、后端或残差、结果显示失败。用 `--check-recovery examples\C\C.caeproj` 只读检查，成功为 0，无有效结果为 15，意外启动求解为 16。

## 运行发布版

将整个 ZIP 解压到同一目录，双击根目录的 `CAEStudio.exe`。请保留同级的 `qt.conf`、`bin/`、`plugins/` 和 `translations/`。如果系统提示缺少 VC++ 运行库，请运行 `bin/vc_redist.x64.exe` 安装后再启动。
