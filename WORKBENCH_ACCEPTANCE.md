# CAEStudio 工作台改造与 Windows Release 验收报告

2027 年 1 月 2 日 · Windows x64 · `dev-test` · 基线 `0d6a6d6ceade75eb8fd5f4091ae1c3a0cf79c578`

## 交付结论

**任务 01–12 已按序实施。Windows Release 构建成功，CTest 16/16 通过，两个发布包均通过独立解压验收。** 从空工程生成单孔板、施加压力、划网、提交和查看双视口结果的路径已跑通。A、B 五组网格的原系统相对残差均小于 1×10⁻⁹。Abaqus/CAE 2024 的本机操作对照只覆盖下文列出的环节，尚未逐项核实其完整商业建模流程。

| 可运行交付物 | 适用场景 | 验收 |
|---|---|---|
| [轻量版 ZIP](build/CAEStudio-win64-20270102-142635.zip) · 82.8 MiB | 使用自研 Native CSR PCG 或 Eigen，无随包 Intel 运行库 | [解压自检通过](build/phase/ui-1798867568569/final/verify-lite.log) |
| [oneMKL 版 ZIP](build/CAEStudio-win64-mkl-20270102-142701.zip) · 235.8 MiB | 同时需要 PARDISO，包含 oneMKL、Intel OpenMP 和许可文件 | [解压与本地 PARDISO 自检通过](build/phase/ui-1798867568569/final/verify-mkl.log) |
| [本机已安装的 CAEStudio.exe](build/phase/ui-1798867568569/dist/CAEStudio.exe) | 可从独立安装目录启动轻量版 | [主程序和 CLI 与 Release 构建的 SHA-256 一致](build/phase/ui-1798867568569/final/binaries.txt) |
| [本次工程 A](build/phase/ui-1798867568569/final/A.caeproj) · [本次工程 B](build/phase/ui-1798867568569/final/B.caeproj) | v2 静力工程，保留设置与历史求解摘要 | 打开后重建网格，再提交作业即可查看结果 |

分发时完整解压一个 ZIP，保留根目录与子目录结构。缺少 Microsoft VC++ x64 运行库时先运行 `bin/vc_redist.x64.exe`，再启动 `CAEStudio.exe`。两种包均默认使用自研原生静力后端。

- 轻量版 SHA-256 为 `D56095A02BEB70BE8BAA6CEE1B67C1B39D621B61E37AFEB19230C3ECFF419BDE`。
- oneMKL 版 SHA-256 为 `663BCA32FA0D7BDBD4B24047DDB4223F94656E14F64C87F17C6238253CFB2143`。

完整证据位于 [本次独立目录](build/phase/ui-1798867568569/)。以下阶段编号指该目录下同名子目录，均有 `build.log`、`smoke.log` 和当时的截图。最终数据以 [最终构建](build/phase/ui-1798867568569/final/build.log)、[CTest](build/phase/ui-1798867568569/final/ctest.log)、[桌面测试](build/phase/ui-1798867568569/final/smoke.log)、[命令位置清单](build/phase/ui-1798867568569/final/commands.tsv) 和 [实际触发计数](build/phase/ui-1798867568569/final/coverage.tsv) 为准。测试和包留在本机 `build` 下，清理构建目录时需要一并保留这些交付物。

## 01–12 开发与验收记录

先检查了分支、工作区、本地任务文件及上阶段文档。保留已有 `ROADMAP.md` 修改和未跟踪的 `DEVELOPMENT_PROMPT.md`，未提交、未推送。上一阶段的 OCCT 部件、结构网格、单孔网格、静力分析、面压力、自研稀疏数学、INP 和结果兼容、CLI、发布能力均按当前代码复用。[基线 CTest](build/phase/ui-1798867568569/00/ctest.log) 15/15 通过，[旧入口](build/phase/ui-1798867568569/00/commands.tsv) 和 [桌面基线](build/phase/ui-1798867568569/00/smoke.log) 用于回归。

以下文件名省略同目录前缀。界面文件位于 `ui/include` 或 `ui/src`，每项均同步更新或运行 `test/WorkbenchSmoke.cpp`。阶段的“通过”表示当项的 CAEStudio Release 验收，不涵盖所有 Abaqus 行为。

| 任务 | 状态与主要改动文件 | 确认结果和证据 |
|---|---|---|
| 01 模块与命令 | 通过 · MainWindow.h、MainWindowLayout.cpp、MainWindowProject.cpp | 按模块 ID 路由，显示页面单独管理。插入禁用项后 Load、Mesh、Job、Visualization 仍正确。创建流程只生成一次。[01 回归](build/phase/ui-1798867568569/01/ctest.log) 15/15，[原 Job](build/phase/ui-1798867568569/00job/BJob.png) |
| 02 布局 | 通过 · MainWindowLayout.cpp、PartModule.cpp、PartViewport.cpp | 全宽消息区、树侧标签、图形侧上下文和提示、白色视口。验证分隔比例重载、重置、异常设置回退和四种尺寸。[02](build/phase/ui-1798867568569/02/smoke.log) · [最终布局](build/phase/ui-1798867568569/final/layout2548.png) |
| 03 菜单与工具箱 | 通过 · WorkbenchCommands.cpp、MinimalUi.cpp、MainWindowLayout.cpp、resources/icons.qrc、left.svg | 八个有效模块切换，INP 单列。工具组长按、关闭、选择圆柱、再次点击并取消通过。工作目录只改变选择器起点。[03](build/phase/ui-1798867568569/03/smoke.log) · [最终入口表](build/phase/ui-1798867568569/final/commands.tsv) |
| 04 对象树 | 通过 · MainWindowLayout.cpp、PartModule.cpp | 对象容器、Initial、实例、作业与实际结果步帧。单击定位、双击创建一个部件、Enter 后取消、切换标签保留选择。[04](build/phase/ui-1798867568569/04/smoke.log) · [空树](build/phase/ui-1798867568569/final100/layout2548.png) |
| 05 选取状态 | 通过 · WorkbenchPick.cpp、PartViewport.h/.cpp、MainWindow.h | Qt 鼠标预选、左键替换、空白清除、空选禁用、拖动不完成、中键确认、右键返回、Esc 取消、切换模块复位。名称列表与选中面一致。[05b](build/phase/ui-1798867568569/05b/smoke.log) · [选面](build/phase/ui-1798867568569/final/pickFixed.png) |
| 06 部件和文件 | 通过 · PartModule.h/.cpp、MainWindowProject.cpp | 名称与基体分步，通孔投影预览。越界、重复名称、取消、编辑、删除、撤销与重做通过。体积 140575.222039 mm³。圆柱、球体和旧部件可用。[06](build/phase/ui-1798867568569/06/ctest.log) · [部件](build/phase/ui-1798867568569/final/BPart.png) |
| 07 对象与迁移 | 通过 · io/include/NativeProject.h、io/src/NativeProject.cpp、MainWindowNative.cpp、MainWindowProject.cpp | 材料、截面、赋予、实例、步分开。四种中间项目重开及缺项诊断、v1 A/B 迁移、材料更名保留结果通过。[07](build/phase/ui-1798867568569/07/smoke.log) · [属性](build/phase/ui-1798867568569/final/Property.png) · [装配](build/phase/ui-1798867568569/final/assembly.png) · [分析步](build/phase/ui-1798867568569/final/step.png) |
| 08 BC 与压力 | 通过 · MainWindowNative.cpp、WorkbenchPick.cpp、NativeMarks.cpp | A/B 均从 XMin 与 XMax 实际拾取。编辑返回改面后取消，原结果保留。显式替换、压力反号及复算通过。[08](build/phase/ui-1798867568569/08/smoke.log) · [压力选面](build/phase/ui-1798867568569/final/LoadPicking.png) · [符号](build/phase/ui-1798867568569/final/FixedSymbols.png) |
| 09 网格 | 通过 · model/include/PartMesh.h、model/src/PartMesh.cpp、PlateMesh.cpp、MainWindowNative.cpp | 种子只预览分段与数量。A 20→10，B 8→5 且弦高 0.08。验证生成、统计、模型 ID、删除取消、实际删除与重建。[09](build/phase/ui-1798867568569/09/ctest.log) · [生成前](build/phase/ui-1798867568569/final/Seed8.png) · [生成后](build/phase/ui-1798867568569/final/BMesh.png) |
| 10 作业 | 通过 · WorkbenchJobs.cpp、MainWindowNative.cpp、MainWindowProject.cpp | 创建不求解，提交后防重复，监视器非模态。缺材料可定位、丢失引用被拒、冲突位移失败后修正再提交、模拟过期回调被丢弃。成功停在 Job，主动查看结果。[10](build/phase/ui-1798867568569/10/smoke.log) · [旧版工程自检](build/phase/ui-1798867568569/10/check.log) · [监视器](build/phase/ui-1798867568569/final/JobMonitor.png) |
| 11 可视化 | 通过 · MainWindow.cpp、MainWindowViews.cpp、WorkbenchCommands.cpp、MainWindowLayout.cpp | 左 U1、右 S11，活动窗切换，相机位置同步、剖切、关闭再新建通过。静力转模态 5 阶、RF 缺失灰显、显式 21 帧播放通过。[11b](build/phase/ui-1798867568569/11b/smoke.log) · [双视口](build/phase/ui-1798867568569/final/Dual.png) · [剖切](build/phase/ui-1798867568569/final/Section.png) · [模态](build/phase/ui-1798867568569/final/Modes.png) · [播放](build/phase/ui-1798867568569/final/Playback.png) |
| 12 发布 | 通过 · CMakeLists.txt、test/WorkbenchSmoke.cpp、test/PlateLoadSmoke.cpp、test/VerifyRelease.ps1、package.ps1、README.md、ARCHITECTURE.md | CTest 新增串行桌面测试，设置与输入副本隔离。完整 B 路径、多 DPI、74 个动作与 18 个预留动作、两套包解压自检通过。[安装记录](build/phase/ui-1798867568569/install.log) · [最终测试](build/phase/ui-1798867568569/final/ctest.log) |

## 本机对照、视觉结果与取舍

**本机实测**使用两个独立 Abaqus/CAE 2024 临时会话。第二个会话使用[临时几何建模脚本](build/phase/ui-1798867568569/demo/sample.py)建立 100 × 50 × 30 mm 长方体、恒等实例与 Static-1。仅关闭自建会话，无商业作业提交，无用户工程操作或全局偏好修改。个人路径、许可信息和系统通知未收录到对照图。

| 场景 | 本机 Abaqus/CAE 2024 观察 | CAEStudio 落地与证据边界 |
|---|---|---|
| 空工程、Part | 模块顺序与任务一致。创建工具默认 Part-1、3D、Deformable、Solid、Extrusion、近似尺寸 200，Continue 或 Cancel，取消后无新对象。本机初始绘图区深蓝 | **用户截图**为白底，采用白色。**产品设计**将基体选择接到已有参数对话框，保留直接图元，未实现任意草图拉伸 |
| Property、Assembly、Step | 双击 Materials 切 Property，出现 Material、Section、Profile、Composite、Assign、Special，创建和管理工具相邻 | 已实现材料、均质实体截面、整体赋予、实例、步和相邻管理器。本机实例与步通过演示脚本创建，完整对话框和菜单细项**待核实** |
| BC 与 Load | 双击 BCs 切 Load，看到 Load、BC、Predefined Field、Load Case。BC-1 默认 Initial、Mechanical，可选 Encastre 类或 Displacement/Rotation。Continue 后视口下方可返回、取消、选区、Create set、Done。左键选面红色橙边，Done 进入编辑，取消未生成 BC。双击 Loads 可切回 Load | **产品设计**采用青色预选、橙色单选、按类型锁定所属步，底部可按面名补选。压力 Uniform 详细字段、完整鼠标组合和工具组记忆未在 Abaqus 全程复演。未支持任意集合创建和 Load Case |
| Mesh、Job、Visualization | Mesh 有 Assembly/Part 对象范围，Seed 与 Mesh 分列。无作业时可创建和管理，Edit、Submit、Monitor、Results、Kill 等灰显。Result 有 Step/Frame、Field Output、History Output 等 | **产品设计**锁定单部件网格方案。提交缺项时可以打开可定位的诊断，便于补齐。结果显示真实字段。商业作业、实际 ODB 和结果回放**未运行** |

**指南参考**以[任务文件](notes/abaqus-ui/NEXT_PHASE_PROMPT.md)所列 2016 版[提示区](https://ceae-server.colorado.edu/v2016/books/usi/pt01ch03s01s02.html)、[选区](https://ceae-server.colorado.edu/v2016/books/usi/pt01ch06s02hlb01.html)和[对象管理器](https://ceae-server.colorado.edu/v2016/books/usi/pt01ch03s04.html)为补充索引。未将旧版习惯计为 2024 实机证据。

![用户参考、改造前与改造后空工程，七个区域标线](build/phase/ui-1798867568569/comparison.png)

| Qt 逻辑尺寸 | 树宽 | 视口起点 x, y | 视口宽 × 高 | 提示区 y | 消息区高 |
|---|---:|---:|---:|---:|---:|
| [2548 × 1519](build/phase/ui-1798867568569/final100/layout2548.png) | 408 | 488, 141 | 2060 × 967 | 1108 | 380 |
| [1920 × 1080](build/phase/ui-1798867568569/final100/layout1920.png) | 307 | 387, 141 | 1533 × 638 | 779 | 270 |
| [1440 × 900](build/phase/ui-1798867568569/final100/layout1440.png) | 230 | 310, 141 | 1130 × 503 | 644 | 225 |
| [920 × 600](build/phase/ui-1798867568569/final100/layout920.png) | 158 | 238, 141 | 682 × 333 | 474 | 95 |

[系统 150%](build/phase/ui-1798867568569/final/smoke.log) 实测 DPR 1.5、逻辑 DPI 96。[模拟 100%](build/phase/ui-1798867568569/final100/smoke.log) 在同一桌面给测试进程设置 `QT_SCALE_FACTOR=0.6666666667`，实测 DPR 1。两套各留 65 张真实 Qt 窗口和对话框截图，文件选择器及工作目录使用测试环境，截图的工作目录按钮做了路径遮蔽。两套逻辑尺寸测量一致。最大窗口树宽 16.0%，绘图区起点 19.2%，消息区高 25.0%。顶部 105、上下文 36、工具箱宽 76 逻辑像素，工具组比参考少，保留更多垂直绘图空间。小窗口树与消息区限制最小尺寸，长名称可用滚动或悬停查看。

![单孔板从部件到双视口结果的界面记录](build/phase/ui-1798867568569/workflow.png)

## 入口迁移与状态规则

[逐个命令位置表](build/phase/ui-1798867568569/final/commands.tsv) 记录不同上下文的命令 ID、菜单或工具箱、标题、快捷键、启用状态、提示和树节点。[信号计数表](build/phase/ui-1798867568569/final/coverage.tsv) 按 ID 去重。共 92 个命名 QAction，74 个已实现动作均实际触发，18 个预留动作均未发出 triggered 信号。入口覆盖包含打开后取消、只读查看、失败诊断等行为，不能据此推断每个参数组合、每条快捷键或每项管理器操作都经过穷举测试。

### 已实现且有入口

| 原入口或能力 | 当前菜单和全局入口 | 工具箱、树和管理器 | 条件、结果与验证 |
|---|---|---|---|
| 文件与工程 | 文件 → 新建、打开、保存、另存为工程。Ctrl+Alt+N/O/S、Ctrl+Alt+Shift+S | 顶部打开及保存，Model-1 | 单部件原生项目。v1/v2 读回、损坏文件保护、四种半成品通过 |
| 原部件文件 | 文件 → 新建、打开、保存、另存为部件。Ctrl+N、Ctrl+Shift+O、Ctrl+S、Ctrl+Shift+S | 顶部部件文件组、部件选择器 | 多部件 `.cspart`、特征保存重开，工程修改标记独立 |
| 欢迎页与 Part | 部件 → 创建部件，Ctrl+P。形状 → 长方体、圆柱体、球体、切除通孔 | 部件与形状图标组、上下文加号、双击部件容器 | 名称唯一，先建实体再切孔。取消、重复名、越界和通孔体积通过 |
| 编辑和查询 | 特征 → 撤销、重做、编辑、删除。部件或工具 → 几何属性 | 特征组、树中基体和通孔、右键 | 按当前对象编辑，Ctrl+Z/Y，删除孔再撤销通过 |
| 原有限元材料命令 | 属性中的材料、截面、赋予菜单 | 三组工具，材料和截面树、各自管理器、截面赋予节点 | 先材料，再截面，再点选实体确认。四种未完成项目验证 |
| 原装配、分析步横条 | 装配 → 实例，分析步 → 静力步 | 实例、步工具和管理器，装配 → 实例，分析步 → Initial、Static-1 | 实例恒等，Initial 只读。重命名与作业重新提交通过 |
| 固定面和位移 | 载荷模块 → 边界条件 → 创建边界条件或指定位移 | 边界工具组、BC 容器与管理器 | 需实例，位移另需静力步。A 固定面与单向位移、B 固定面通过 |
| 压力 | 载荷模块 → 载荷 → 均布面压力 | 载荷工具组、载荷容器与管理器 | 只允许静力步。B 正负压力、显式替换和返回取消通过 |
| 一次划网 | 网格模块 → 种子、网格控制、单元类型、生成、验证、删除 | 种子与网格工具组，部件下的网格节点 | 预览数量、生成、重划、删除和再生成通过 |
| 后端与提交 | 作业 → 管理器、创建、编辑、提交、监视、查看结果 | 作业工具组、独立分析 → 作业分支、管理器 | 创建命名作业后提交。错误定位、拒绝重复、拒收过期、修复和主动进入结果通过 |
| INP 原入口 | 文件 → 打开 INP 工作目录，Ctrl+O。模型 → 已导入模型。分析 → 分析步管理器、求解设置，Ctrl+I、F5 | INP 分支、查询及分析工具，载荷与约束显示 | 一个目录一个 INP，完整模型可求解，预览只显示网格。旧 job1、模态、显式、同名 `.results` 已验 |
| 相机、拾取和剖切 | 视图 → 标准视向、适应窗口 Ctrl+0、剖切 Ctrl+J、网格波浪、重置布局。工具 → 单元或节点 | 全局工具栏、选择过滤器、查询组 | 需对应几何或网格。五个视向、缩放旋转、拾取 ID、剖切及开关动作已验 |
| 原结果面板与多视口 | 结果 → 显示云图 Ctrl+R。视口 → 新增视图、视角联动 | Results 树、步与帧、结果工具栏和详细面板 | 当前有效结果可查看。U/RF 为节点值，S/E 为节点外推平均，单元查询给出积分点原值。双窗、图例、变形、回放通过 |

### 已实现但缺少条件

空模型没有可编辑特征，需先创建部件。没有材料时不能建有效截面，未建截面不能赋予。未建实例或静力步时对应 BC、位移和压力命令给出下一步。没有网格时无法验证和求解。未建作业时编辑和监视不可用，提交诊断会列出缺项并可双击定位。运行中锁定重复提交。未输出的场量和过期结果不可查看。单视口没有可联动对象。这些状态通过工具提示、图形侧提示、消息区或作业管理器解释。

### 尚未实现的预留位置

- 模块下拉框保留 Interaction、Optimization、Sketch。树中保留校准、型材、场与历史输出请求、时间点、ALE、相互作用和接触各组、约束、连接器截面、场、幅值、预定义场、重划网格规则等。
- 18 个预留动作包括复制模型、脚本解释器、插件管理、草图、任意拉伸、旋转成形、扫掠、阵列、定位、原生动态步、预定义场、局部种子、任意自由四面体、质量修复、终止、排队、远程提交和直接读取 ODB。另有边、顶点过滤与命令行切换位置。
- 预留动作禁用并提示“暂未实现”。测试在空工程、各模块、已有结果等状态尝试触发，检查工程修订号、修改标记、部件、最近报告和结果数量保持不变。三项禁用模块均拒绝切换。

## 从空工程复现 B

1. 启动后按 Ctrl+Alt+N。展开模型数据库 → 模型 (1) → Model-1，双击**部件**。名称 Part-1，三维可变形实体，基体选长方体，点**继续**。输入 100、50、30 mm，确定。
2. 点工具箱**切除通孔**。确认目标 Part-1，孔心 X=50、Y=25，半径 10 mm，沿 Z 贯穿。核对 XY 预览后确定。用**部件 → 几何属性**核对体积。
3. 切到**属性**。从**材料 → 创建或编辑材料**输入 Material-1、E=210000 MPa、ν=0.3。用截面工具创建 Section-1，引用 Material-1。点**赋予截面**，左键点整个实体，点**完成**，选择 Section-1 并确定。
4. 切到**装配**，从实例工具创建 Instance-1，来源 Part-1，恒等变换。切到**分析步**，在 Initial 后建 Static-1，使用 Static, General、小变形。
5. 切到**载荷**，选**边界条件 → 创建边界条件**。保留 BC-Fixed、Initial、Mechanical、Symmetry/Antisymmetry/Encastre。点**继续**，选**视图 → 左视 · XMin**，左键点端面。底部应显示 XMin、1/1，点**完成**或中键，确认 ENCASTRE。实体仅约束 U1、U2、U3。
6. 选**载荷 → 均布面压力**。名称 Pressure-1，Static-1、Mechanical、Pressure。点**继续**，用**视图 → 右视 · XMax**选择另一端面。核对 XMax 后完成，输入 Uniform、+1 MPa，检查箭头向内，确定。切等轴测查看符号。需要改面时可从参数页返回，取消会放弃本次草稿。
7. 切到**网格**。选**种子 → 全局种子**，尺寸 8 mm，弦高 0.2 mm。确认预览后仍显示几何。点**网格 → 生成网格**，再选**验证网格**，应为 790 节点、3072 个 C3D4。
8. 切到**作业**。点**创建作业**，保留 Job-1 和 Native CSR PCG，确认后再点**提交作业**。用**监视**查看状态、迭代数和残差。完成后点**查看结果**进入可视化。
9. 选 U → U1。若只有一个视口，点**视口 → 新增视图**。点右窗，选 S → S11，按需联动视角或 Ctrl+J 剖切，Ctrl+R 打开详细面板。
10. Ctrl+Alt+S 保存工程。重开后重新提交并主动查看结果。B 改为 5 mm、弦高 0.08 mm 时需重新生成网格。复现 A 时省略通孔、ν 取 0、固定端同 B，在 Static-1 对 XMax 只指定 U1=0.1 mm，种子先 20 再 10 mm。

## 数值验收

采用 mm、N、MPa 与 N·mm。以下为本轮 [StaticSmoke、PlateSmoke、PlateLoadSmoke 输出](build/phase/ui-1798867568569/final/ctest.log)。使用 Native CSR PCG 约化法。按 [VALIDATION.md](examples/VALIDATION.md) 的原始系统定义，`r = ‖(Ku − F)f‖₂`，`ρ = r / max(1, ‖Ff − Kfc uc‖₂)`，约束反力为 `(Ku − F)c`。验收阈值 ρ < 1×10⁻⁹。

| 工况与种子 / 弦高 mm | 节点 / 单元 | 迭代 | r (N) | ρ | 端面 RF1 (N) |
|---|---:|---:|---:|---:|---:|
| A · 20 | 72 / 30 C3D8 | 22 | 1.80047×10⁻⁶ | 3.54194×10⁻¹² | −315000.00000009 / +315000 |
| A · 10 | 264 / 150 C3D8 | 32 | 1.10909×10⁻⁶ | 1.57460×10⁻¹² | −315000.00000006 / +315000 |
| B · 12.5 / 0.5 | 272 / 864 C3D4 | 64 | 4.06436×10⁻⁹ | 1.19543×10⁻¹¹ | +1499.9999999988 |
| B · 8 / 0.2 | 790 / 3072 C3D4 | 102 | 2.29852×10⁻⁹ | 9.14314×10⁻¹² | +1499.9999999998 |
| B · 5 / 0.08 | 2184 / 9576 C3D4 | 142 | 1.79614×10⁻⁹ | 1.03920×10⁻¹¹ | +1499.9999999994 |

- **A** 的解析 ε11=0.001、σ11=210 MPa。20 和 10 mm 的最大积分点应变误差分别为 6.84218×10⁻¹⁵、6.35299×10⁻¹⁵，最大应力误差分别为 1.43686×10⁻⁹、1.33414×10⁻⁹ MPa。全部通过。
- **B** 三套网格合力均为 (−1500, 0, 0) N，对原点合力矩均为 (0, −22500, 37500) N·mm。按一致面力权重 −Fx/1500 求得中网格端面平均 **U1 = −0.00056124535544223 mm**。增加了与目标值差小于 1×10⁻¹² mm 的断言。该值来自原生帧数据，图例为节点范围和舍入显示。
- **B 网格**体积依次为 140353.829072、140452.206366、140535.473048 mm³。相对精确体积的绝对误差依次为 0.157491%、0.087509%、0.028276%。细网格最小单元体积 3.75576 mm³，最大边长比 3.34820。
- **跨模块编辑**先将 E 改为 200000 MPa，再将压力改为 +2、−2 MPa，固定端反力分别为 +3000、−3000 N。此后细化得到的桌面 BSeed 是修改工况，表中的 B 使用 E=210000 MPa、+1 MPa 重新验算。
- **旧 INP** 的 job1-static 在相同 Eigen Cholesky、约化法下，桌面与 CLI 输出逐字节一致，共 616161 字节。常规 CTest 没有加载 PARDISO，另将 `CAE_MKL_DIR` 指向解压包的 mkl 目录，单独 [CompareSmoke 通过](build/phase/ui-1798867568569/mkl-compare.log)，A 两网格与 job1-static 的 PARDISO 相对残差依次为 4.95488×10⁻¹⁶、6.71449×10⁻¹⁶、2.89652×10⁻¹²。
- **仅历史证据**为上阶段 Abaqus/Standard 同网格 U、RF、积分点 S 对照。此次提取了离散预览的公共计算，网格连接、方程、压力积分和场量语义沿用原实现。本轮未运行商业求解，未重新生成 ODB 对照结果。

## 自主架构决策、回归与风险

| 决策 | 解决的问题与迁移方式 | 验证或剩余边界 |
|---|---|---|
| 保留 MainWindow 作为协调者，分开模块、工作空间、命令、选取、作业和视口实现 | 模块决定入口，Workspace 决定渲染页面。旧 QAction、快捷键和对象名继续复用，动态菜单和树按语义键定位 | 禁用模块插入不影响后续定位。部分状态仍由主窗口集中协调。工具组记忆只在当前会话内有效 |
| v2 工程采用固定单例槽位和可修改标签 | v1 solidSection 映射到材料、截面、赋予，实例和静力步标志继承，补齐缺省对象名与 Job-1。先解析和重建，再替换文档，使用 QSaveFile 保存 | 单材料、单截面、单部件、单恒等实例、单静力步、单作业。不能把这些单例身份直接推广成多实例。旧圆柱、球体、多部件继续用 .cspart |
| 选区只提交稳定角色 | 视口拾取映射到 XMin、XMax、Hole 等 OCCT 角色。草稿与已提交对象分离，引用丢失时定位重选。符号为各窗口独立 VTK actor | 显示三角片和临时 cell 下标不写入分析引用。只支持整体截面赋予、一个固定面与一个压力或位移驱动面 |
| 后台作业按值冻结 FEModel 并检查修订号 | 材料、载荷与后端改动使结果过期，几何或种子改动同时卸载网格。历史日志与有效结果分开，只有完成后才可主动查看 | 重开不缓存原生场量。INP 与原生网格共享一个分析来源，切换后需要重新导入或划网。过期回调用测试探针递增版本模拟 |
| Qt 隐藏窗口测试和独立发布目录 | 测试使用临时 INI、输入副本、模态显示事件、信号等待和超时。B 路径包含菜单项、工具按钮、树双击、参数确认、VTK 拾取、底部提示按钮和作业结果入口 | 部分细粒度操作通过 QAction、Qt 信号或测试探针驱动。无全程人工鼠标录像，未穷举多显示器切换、每条快捷键组合及每种非法参数 |

**过程失败和修复**均保留原始日志。菜单测试的 Qt 坐标重载冲突 [12a](build/phase/ui-1798867568569/12a/build.log) 改为显式 QPoint。双窗只有一侧绘出压力，拆分每窗 mapper 和 actor，补齐 vtkActor 类型定义 [12c](build/phase/ui-1798867568569/12c/build.log)，复验两侧符号。隐藏窗口未返回活动菜单 [12e](build/phase/ui-1798867568569/12e/smoke.log)，改用选区菜单标识定位。冲突测试用关闭对话框模拟确认导致替换未执行 [12g](build/phase/ui-1798867568569/12g/smoke.log)，改为真实点击“是”，再查树、结果和保存文件。Enter 在隐藏窗口未路由 [12i](build/phase/ui-1798867568569/12i/smoke.log)，改为对象树直接处理按键。所有上述场景最终复测通过，未遗留失败的自动测试。

## 发布验证与复现

- 使用 VS 2022 x64、Qt 6.9.1、VTK 9.5、OCCT 7.9.1。[配置](build/phase/ui-1798867568569/configure.log) 报告可选 WrapVulkanHeaders 未找到，当前 OpenGL 构建和桌面测试均通过。[最终 CTest](build/phase/ui-1798867568569/final/ctest.log) 16/16，耗时 22.78 秒，包括 WorkbenchSmoke、NativeSmoke、GeometrySmoke、NonlinearStaticSmoke、C3D8Smoke、AnalysisModelSmoke、ExplicitDynamicsSmoke、DisplacementResultSmoke、ModalSmoke、StepManagerSmoke、BlockSmoke、StaticSmoke、CompareSmoke、PressureSmoke、PlateSmoke、PlateLoadSmoke。
- 用独立安装前缀保护原 `build/dist`。两次打包分别见[轻量版记录](build/phase/ui-1798867568569/package-lite.log)和[oneMKL 记录](build/phase/ui-1798867568569/package-mkl.log)。验证脚本清除子进程 Qt、Intel、OCCT 相关环境变量，将 PATH 限于 Windows 系统路径。先测试包内资源、旧 A/B 工程、CLI Native，再复制外部桌面测试驱动，验证 92 项动作状态、截图和新 A/B。驱动不随包分发。
- [轻量版解压证据](build/phase/verify-3989c98e28184afb87281510af643422/workbench.log) 与 [oneMKL 解压证据](build/phase/verify-94dd9fbde5304ebc84b4a276be67cdd2/workbench.log) 的桌面、CLI、两种工程版本均返回 0。oneMKL 另通过 `--check-pardiso`。验证环境为当前 Windows 机器上的隔离子进程，未在另一台全新 Windows 或其他显卡驱动上运行。
- 构建、独立前缀安装、打包及命令行复测见 [README](README.md)，约束和依赖见 [ARCHITECTURE](ARCHITECTURE.md)。原始产品标识、OCCT、VTK、Qt、自研网格、数学库和求解器保留，未将参考截图、第三方图标或商标嵌入程序。
