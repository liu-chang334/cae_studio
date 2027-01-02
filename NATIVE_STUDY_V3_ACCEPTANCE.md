# CAEStudio 原生多载荷分析与工程数据闭环 V3 开发与验收汇总报告

**2027 年 1 月 2 日 · Windows x64 Release · dev-test · 0d6a6d6**

| 交付物 | 本轮核验位置 |
|---|---|
| 可直接启动的安装目录 | [CAEStudio](build/v3-3981673/CAEStudio/) 中双击 [CAEStudio.exe](build/v3-3981673/CAEStudio/CAEStudio.exe)，同目录有 [cae-solve.exe](build/v3-3981673/CAEStudio/cae-solve.exe) |
| Windows 轻量版 | [CAEStudio-win64-20270102-162316.zip](build/v3-3981673/CAEStudio-win64-20270102-162316.zip) · 86,988,961 字节，约 83.0 MiB |
| Windows MKL 版 | [CAEStudio-win64-mkl-20270102-162329.zip](build/v3-3981673/CAEStudio-win64-mkl-20270102-162329.zip) · 247,415,103 字节，约 236.0 MiB |
| 源码与测试 | 当前工作区 [D:/liuchang/cae_studio](./) 和 [源码快照](build/v3-3981673/publish/CAEStudio-v3-source.zip)，含生产代码、测试、测试数据、样例和文档 |
| 旧工程 | [A v1](examples/A.caeproj) · [B v1](examples/B.caeproj) · [A v2](test/fixtures/A-v2.caeproj) · [B v2](test/fixtures/B-v2.caeproj) |
| 原生 C | [工程](examples/C/C.caeproj) · [结果](examples/C/caestudio-808a55413f3c4ceba6e5160dbcd8517d.results) · [导出 INP](examples/C/C.inp) · [全模型 CSV](build/v3-3981673/12c/views/CFull.csv) |
| 原生 D | [工程](examples/D/D.caeproj) · [结果](examples/D/caestudio-cece65c1a12f4c89aca69b25ff1a02f0.results) · [导出 INP](examples/D/D.inp) · [全模型 CSV](build/v3-3981673/12c/views/DFull.csv) |
| 复测与证据 | [构建和桌面命令](build/v3-3981673/12c/run.txt) · [24 项测试](build/v3-3981673/12c/tests.log) · [发布命令与退出码](build/v3-3981673/publish/run.txt) · [证据包](build/v3-3981673/publish/CAEStudio-v3-evidence.zip) |
| 工程文档 | [操作、构建与解压](README.md) · [架构及迁移](ARCHITECTURE.md) · [数值推导及复验](examples/VALIDATION.md) |

**验收结论**　任务 01–12 的产品开发与 CAEStudio 本机验证按顺序完成，最终 Release CTest 24/24 通过，独立桌面回归及两份 ZIP 隔离验收均通过。C 与 D 复用同一分析网格，各有一个实际静力步，分别提交、保存和恢复。重开工程后可直接查看有效结果，无需再次求解。Abaqus/CAE 2024 的逐控件对照受 Windows 桌面访问限制，列为环境阻塞。未运行商业求解，也未用商业软件导入本次 INP。本文的产品实测、受控探针与外部对照分开列示。

**核心数值**　C、D 两种网格、两种后端共 8 组原生计算，最大相对残差 8.60054e−12，最大位移误差 1.53684e−13 mm，最大积分点应力误差 2.33199e−9 MPa。A、B、C、D 从界面导出 INP 后用同后端独立复算，U、RF、E、S 与各自内存解的最大差值均为 0。

**首次使用**　完整解压轻量版或 MKL 版 ZIP，启动 `CAEStudio.exe`。用 Ctrl+Alt+O 打开 `examples/C/C.caeproj` 或 `examples/D/D.caeproj`，选择 **作业 → 查看结果**。若复制数据，请复制整套算例目录，同伴文件名以工程内 `result.file` 为准。直接运行上表安装目录可使用 PCG 和 Eigen。使用随包 PARDISO 请解压 MKL 版，保持 mkl 与 bin、plugins、qt.conf 同级。Windows 缺少 VC++ x64 运行库时可用 bin/vc_redist.x64.exe 安装。

## 1. 起点与保护范围

分支为 `dev-test`，HEAD 为 `0d6a6d6ceade75eb8fd5f4091ae1c3a0cf79c578`。以现场 25 个已修改文件和 7 个未跟踪文件在内的完整工作区为基线。本轮文件都在原工作区或独立的 `build/v3-3981673/` 下，所有证据链接均以本报告所在目录为起点。没有重置、清理、强制切换、提交或推送。既有构建、发布目录、WORKBENCH_ACCEPTANCE.md、ROADMAP.md 及原始样例均保留。

- [起始状态](build/v3-3981673/base/status.txt)、[已跟踪改动](build/v3-3981673/base/tracked.patch)、[起始源文件快照](build/v3-3981673/base/src/)、[哈希](build/v3-3981673/base/sha256.txt) 覆盖基线。191 个文件备份重新校验，原路径删除 0。最终相对快照修改 34 个文件，新增 40 个产品、文档、测试和样例文件，另有本报告。六个归档夹具与只读参考逐字节一致。
- [工作区逐文件核对](build/v3-3981673/publish/workspace.tsv)、[相对快照的文本差异](build/v3-3981673/publish/workspace.diff)、[Git 状态](build/v3-3981673/publish/status.txt) 和 [diff 检查](build/v3-3981673/publish/diff-check.txt) 同时覆盖跟踪与新增文件的盘点。Git 对原 ROADMAP.md 给出下次接触会转为 CRLF 的提示，该文件和起始快照一致。
- 工具链为 VS 2022 x64、MSVC 19.44.35214、Windows SDK 10.0.26100.0、CMake/CTest 4.1.0、Qt 6.9.1、VTK 9.5、OCCT 7.9.1、Python 3.12.7。保留自研网格、CSR、IC(0)、PCG、有限元与原有 Eigen、PARDISO 接口。Python 供回归测试使用。
- 起始版本复跑 [16/16](build/v3-3981673/base/ctest.log)，[桌面 74 个执行、18 个预留](build/v3-3981673/base/views/coverage.tsv)。当时原生工程固定面和驱动面各一个，不能从空工程创建 C、D。底层压力积分已支持多项并拒绝同单元同面重复，分析构建器已有节点方向冲突检查。原场量文件不足以单独证明作业身份、有效输入及摘要，因而增加了工程元数据。

## 2. 逐项实施与验收

每项通过验收的主目录内含 `run.txt`、`build.log`、`tests.log`、`smoke.log`、`views/`、`sha256.txt` 和 `changed.txt`。其中 `run.txt` 记录实际命令和退出码，`changed.txt` 给出相对前次成功快照的实际文件。下表列代表性文件。通过目录中的构建、测试、桌面退出码均为 0。补充的 100% 缩放测试复用同一批 Release 程序，单独保存命令、桌面日志和截图。失败目录保留原日志。

| 任务 | 实际改动及验收依据 | 结果与证据 |
|---|---|---|
| 01 基线与物理复核 | LinearStaticSolver.cpp 提升报告精度。MultiCli.cpp、MultiChecks.h、fixtures 通过独立 CLI 和 StepResultIO 核查 C/D 双网格、双后端共八次，另测模态缺场和压力重复拒绝。 | 通过，专项 3/3，[01](build/v3-3981673/01/) |
| 02 工程 v3 | Study.h/.cpp、NativeProject.h/.cpp、ProjectMigration.h 迁移命名对象、引用和完成状态。真实 v1/v2 A、B 另存重开，网格及边界语义符合预期，U、RF 与节点材料场逐项相等。拒绝未来版、重复 ID、损坏 JSON、错误引用。 | 通过，2/2，[02](build/v3-3981673/02/) |
| 03 事务和撤销 | ProjectEdits.cpp、PartModule、MainWindowProject.cpp 使用一个建模历史，分离部件保存点、工程保存点及未保存结果。未使用集合创建、改名、取消、连撤两次再连重做两次，保留当前解。 | 通过，2/2，[03](build/v3-3981673/03/) |
| 04 多面区域 | RegionEditor.cpp、WorkbenchPick.cpp、PartViewport、PartModule 和树节点引入多选与稳定特征身份。鼠标建立三集合与两个表面。Side-YZ 两套网格分别 25 面/36 节点和 80 面/99 节点。孔删除、撤销、重做、重建、重选通过。 | 通过，2/2，[04c](build/v3-3981673/04c/) |
| 05 分量约束 | Constraints.cpp、ConditionEditor.cpp、ConditionSmoke.cpp 区分空白、零、非零。三向支承的 A 变体最大 ΔS 为 9.83533e−10 MPa。验证同值来源、异值节点 1 U1、支承秩 5/6 和非法 Initial。 | 通过，3/3，[05c](build/v3-3981673/05c/) |
| 06 多压力与位移 | Study.cpp、ConditionEditor.cpp、NativeMarks.cpp、MultiNative.cpp 按面法向积分和显式替换。两个视口均显示载荷与约束符号。C 转 D 仅替换 P-X，P-YZ 身份和网格节点存储地址保持，切换即过期。B 的 ±2 MPa 得 ±3000 N。 | 通过，4/4，[06c](build/v3-3981673/06c/) |
| 07 输入与检查 | NativeInput.cpp、WorkbenchJobs.cpp、MainWindowNative.cpp 复用预检和 FEModel 构建。只有部件时报告 8 个缺项，双击可定位。C、D 检查不启动求解，提交时再次校验。 | 通过，4/4，[07](build/v3-3981673/07/) |
| 08 可回读 INP | NativeDeck.cpp、DeckSmoke.cpp 保留 ID、连接、面号、材料、截面、边界和输出，用安全别名和 UTF-8 映射注释。覆盖长中文、大小写、同单元多面、已存在目标和不可写路径。A/B/C/D 回读独立求解的四场差值为 0。 | 通过，5/5，[08](build/v3-3981673/08/) |
| 09 作业与恢复 | NativeResults.cpp、main.cpp、MainWindowProject.cpp、ResultStore.cpp 增加运行身份、输入签名和同目录同伴文件。跨进程直读与强制复算的退出码均为 0，文件缺失时直读退出码为预期的 15。覆盖同尺寸互换、篡改、错版本、移动、改名和工程提交失败。 | 通过，6/6，[09](build/v3-3981673/09/) 和 [独立进程记录](build/v3-3981673/09/process/run.txt) |
| 10 区域报表 | Pressure.cpp、RegionReport.cpp、ReportDialog.cpp、verify_query.py。三角形解析积分，四边形 2×2 高斯积分。独立读取 CSV 重算面积、U、F、RF 与力矩。重开、换窗、手动放大 42.5 倍后同一查询字节一致。 | 通过，7/7，[10c](build/v3-3981673/10c/) |
| 11 桌面交互 | MainWindowLayout.cpp、StudyEditor.h、ConditionEditor.cpp、RegionEditor.cpp、WorkbenchCommands.cpp 和 WorkbenchSmoke.cpp。右键编辑和树定位使用对象 ID，管理器支持滚动和继承信息，修复无变化重排、选中行对比度和来源提示。 | 产品回归通过，7/7，商业界面对照受阻。[11](build/v3-3981673/11/)、[11b](build/v3-3981673/11b/)、[11c](build/v3-3981673/11c/)、[模拟 100%](build/v3-3981673/11c100/) |
| 12 回归与发布 | 两级 CMakeLists.txt、isolated.cmake、verify_recovery.py、WorkbenchSmoke.cpp、package.ps1、VerifyRelease.ps1、三份工程文档及 C/D 示例。补充工作线程接收前的有限性检查、各场故障注入、独立 CLI 回算、隔离样例输出及两种发布包。 | 通过，三轮各 24/24，[12](build/v3-3981673/12/)、[12b](build/v3-3981673/12b/)、[12c](build/v3-3981673/12c/)、[发布](build/v3-3981673/publish/) |

### 失败和复测

| 原记录 | 定位与修复 |
|---|---|
| [04](build/v3-3981673/04/build.log)、[04b](build/v3-3981673/04b/smoke.log) | 测试探针漏声明导致编译退出 1。补齐后孔特征测试因选中层级错误退出 1，修正定位并增加实际孔几何校验。04c 通过。 |
| [05](build/v3-3981673/05/smoke.log)、[05b](build/v3-3981673/05b/smoke.log) | 长树行双击落点超出可见视口，桌面测试退出 1。改取可见交集中心并检查参数对话框确实打开。05c 通过。 |
| [06](build/v3-3981673/06/tests.log)、[06b](build/v3-3981673/06b/smoke.log) | 混合压力下以另一端浮点积分值判零造成误判，CTest 返回 8。改单独零压逐分量严格为零，并检查两组叠加与只施加非零组的节点力相同。几何页通用查看结果命令的可用性不能代表解有效，改在 Job 同时检查两项结果命令。06c 通过。 |
| [10](build/v3-3981673/10/tests.log)、[10b](build/v3-3981673/10b/tests.log) | C 的反力向量尚未填满就计算叉积，报表第一方向矩平衡错至 −160000 N·mm。先完成三分量，再算叉积，增加逐节点未变形坐标独立复算。随后发现 RF 缺失时附带了坐标行，限制坐标输出条件。两次 CTest 返回 8，10c 按原门槛通过。 |
| [部署日志](build/v3-3981673/publish/run.txt) | 初次安装未发现 DXC，首份轻量试包未列为交付。Windows 目录名不区分大小写，日志目录改用 publish 避开 Release。定位 SDK 后，Qt 部署工具对正斜杠环境两次退出 0xc0000409。直接执行对照后改用 Windows 原生分隔符，保留失败目录，重新安装到 CAEStudio，核对 dxcompiler.dll 和 dxil.dll。两份最终包均使用该前缀。 |


## 3. 建模、求解和恢复的操作路径

1. **建立实体和材料。** Ctrl+Alt+N，新建工程。双击模型树的部件，选长方体，默认原点，尺寸 100 × 50 × 30 mm。切到属性模块，创建 E = 210000 MPa、ν = 0.3 的材料，创建均质实体截面，赋予时点整个实体并确认。装配模块创建恒等实例。分析步模块在 Initial 后创建 Static-1，保留小变形。
2. **建立五个命名区域。** 载荷模块中选择 **工具 → 集合 → 创建集合**，分别用左视、前视、仰视选择 XMin、YMin、ZMin，命名 Set-X0、Set-Y0、Set-Z0。再用 **工具 → 表面 → 创建表面**，以右视选择 XMax 建 End-X。另建 Side-YZ，后视选择 YMax，切换到俯视后按住 Shift 点 ZMax。检查提示区显示 2 面，按 Enter、中键或完成。Ctrl 移除，空白清除，右键上一步，Esc 取消。底部面名框可补选，拖动旋转或缩放不会提交区域。
3. **定义 C。** 在 **边界条件 → 指定位移** 创建 BC-X、BC-Y、BC-Z。选择 Initial，复用三个负向集合，继续并确认选区。三条分别只填 U1、U2、U3 中的一个为 0，其余留空。用 **载荷 → 均布面压力** 在 Static-1 创建 P-X，复用 End-X，输入 +1 MPa。再建 P-YZ，复用 Side-YZ，输入 +2 MPa。正压向内，负压向外，零压不画方向箭头。
4. **检查并计算。** 网格模块设置全局种子 20，生成网格，验证 72 节点与 30 个 C3D8。作业模块创建 Job-1，选 Native CSR PCG。数据检查应见 54 个约束自由度、31 个压力单元面。检查只验证输入，提交会重新检查。提交后可开关监视器，成功仍停留在作业模块。点击查看结果，切换 U、RF、S、E。通过 **结果 → 区域查询与平衡** 查看 Side-YZ 和全模型，导出到新的 CSV。Ctrl+Alt+Shift+S 另存 C。
5. **转换为 D。** 回载荷模块，创建 Set-X1 选 XMax。创建 BC-Drive，选择 Static-1 和 Set-X1，仅填 U1 = 0.01 mm。确认替换范围只有 P-X，保留三个 Initial 条件、P-YZ 和原始网格。也可在载荷管理器中先删除 P-X。检查 66 个约束自由度、25 个压力单元面。提交后查 Set-X0、Set-X1 的 RF1，分别约 −29700、+29700 N。另存 D，保留 C 的 JSON 与同伴。
6. **重开和重算。** 关闭后新进程打开任一套工程。作业状态应为已验证、已恢复，点击查看结果。原始场量与显示参数独立。缺失或损坏时模型可编辑，作业视图显示原因，重新提交可恢复。重新提交失败时保留仍匹配输入的上一次成功结果。
7. **写出与回读。** 从作业菜单或管理器选写出输入文件，每例各用独立目录及未存在的 .inp 文件名。用 `cae-solve.exe C.inp C.results native reduction` 计算，D 同理。Ctrl+O 选择仅有一份 INP 的目录，读取完整模型，打开同主名结果。导入前先保存原生工程。每次只有一份活动分析网格，取消切换保持原结果。导出自身不求解或切换来源。

## 4. 架构决定与兼容性

原工程的单例条件无法表达同面多个自由度或多面压力。保留单部件、材料、截面、实例、静力步和作业的边界，改用可枚举的 Region、Condition 和稳定 ID。MainWindow 协调生命周期，区域、条件、编辑事务、作业、报告、视口分别在独立实现文件处理。有效几何角色来自 OCCT，几何显示三角片与分析网格分离。原生路径是自研网格 → 区域展开和预检 → 内存 FEModel → solveSteps → StepResult。旧 .cspart、多部件、圆柱和球体、旧 INP、静力、模态、显式、材料非线性及原 MeshData 和求解入口均保留。

| 版本 | 迁移行为 |
|---|---|
| v1 | 依据 solidSection 恢复材料、截面和赋予，沿用实例和静力步开关，补默认对象及作业名。 |
| v2 | 保留各独立完成标志、名称、种子、弦高、后端、作业和历史文本。两种旧版的非空 fixed 变为 Initial 固定集合，loaded 按 pressure 标志变为压力表面或静力位移集合。空字段不建对象，未知角色标失效。 |
| v3 | 只存一份区域和条件列表。引用按 ID，区域保留部件、孔特征身份和精确角色，位移数组 null 表示自由。打开旧版不回写，显式保存才升级。旧摘要不充当当前解。无法解析的模型不得替换当前文档。 |

| 变更 | 分析网格 | 结果和历史 |
|---|---|---|
| 基体、孔、种子、弦高改变或删除网格 | 卸载 | 结果过期，需划网复算。删除再新建同名孔不能自动接管旧区域。 |
| 材料、赋予、实例、静力设置、有效成员、BC、压力或后端 | 保留 | 结果过期。撤销物理输入后保守要求复算。 |
| 纯更名、未用区域、显示变化、取消、无变化确认 | 保留 | 保持有效解，取消和无变化不增加修订。选择、相机、保存、求解不进建模撤销栈。 |
| 同输入的复算失败 | 保留 | 标明本次失败，上次有效成功解仍可查看。运行 ID、文档 ID、修订或实际输入不匹配的回调被拒绝。 |
| 工程保存失败、结果文件不匹配 | 原数据保留 | 先写唯一路径的结果，再用 QSaveFile 原子更新工程。旧文件成对保留。无效同伴只阻断场量恢复，可从模型重新提交。 |

- 工程和特征共享一个 40 层撤销栈，Ctrl+Z、Ctrl+Y 每次只动一项。草稿提交由 commitEdit 校验，工程快照和部件保存点分开。后台按值持有模型、设置和运行快照，回调由窗口管理。
- Data Check、提交、导出与恢复共同使用 prepareInput，报告问题时保留对象定位键。相邻面共边时按节点 ID 和自由度合并同值并保留来源，异值指明双方、节点和方向。刚体约束检查采用六维秩。压力按单元 ID 和局部面号去重，同单元 S5、S2 均参与。部分法向冲突要求拆分，完整冲突需确认替换。
- 输入标识覆盖真实节点坐标与 ID、单元 ID、连接、拓扑、类型、材料、实际约束和压力、分析过程、输出及后端。显示名称、文件路径、相机、顺序和时间不参与。相对路径限定同目录合法名称，检查输入、元数据、文件摘要、场量维度与有限性。SHA-256 用于完整性和匹配检查，无来源认证功能。
- 区域查询面量按一致形函数积分。全局 XYZ，以未变形坐标求关于原点的矩。区域汇总包含共享节点，跨区合计请选全模型，避免逐区相加重复计数。RF 只累加实际约束自由度。S/E 分别列关联单元积分点和节点外推平均。缺场显示不可用，CSV 保留空数值。

### 命令与灰显对照

| 原入口 | V3 行为 |
|---|---|
| project.new、open、save、as | 快捷键沿用 Ctrl+Alt+N/O/S 和 Ctrl+Alt+Shift+S。保存升级 v3，当前成功结果需一并保护。 |
| native.fixed、native.displacement、native.pressure 及管理器 | 创建新对象，树中已有对象按 ID 双击、Enter 或右键编辑，管理器可编辑区域、改名和删除。 |
| 直接拾面 | 继续支持，新增 native.set、native.set.manager、native.surface、native.surface.manager。可在工具菜单、工具箱或树中操作。新增 part.back、part.bottom 便于选择 YMax、ZMin。 |
| native.createJob、backend、jobs、submit、monitor、results | 单作业可重复提交，新增 native.dataCheck 和 native.writeInput。 |
| showResults、结果工具栏 | 保留原有云图、图例、剖切和双视口，新增 native.query，支持结果菜单、工具箱及树右键。 |

[逐 ID 差异](build/v3-3981673/12c/actions.tsv) 比对基线 92 个唯一 ID 与最终 101 个。旧 74 个可执行动作均触发，新增 9 个均触发，18 个预留仍为 0 次。预留覆盖模型复制、草图及任意拉伸、旋转成形、扫掠、阵列、定位、动态步、预定义场、局部种子、任意四面体、质量修复、终止、排队、远程、ODB、脚本和插件。未实施的树项与模块同样灰显，预留命令带“暂未实现”提示。缺少前置的已实现命令通过提示或检查定位。详见 [入口与快捷键](build/v3-3981673/12c/views/commands.tsv) 和 [触发计数](build/v3-3981673/12c/views/coverage.tsv)。

## 5. 数值验收

长度 mm，力 N，应力 MPa，矩 N·mm。约化法在原系统上计算 `r = ‖(Ku − F)f‖₂`，`ρ = r / max(1, ‖Ff − Kfc uc‖₂)`。RF 取约束分量 `(Ku − F)c`，包含外力。除相对残差外，下表误差均为绝对值，残差要求 ρ < 1e−9。保留求解收敛阈值与既有回归容差。

### A、B 和原 INP

| 核验 | 实测 | 判据 |
|---|---|---|
| A，100 × 50 × 30，ν = 0，E = 210000，XMax U1 = 0.1 | 20/10 mm 两网格为 72/30、264/150。PCG 最大 ρ = 3.54194e−12。两后端最大位移误差 1.48257e−13、应变误差 6.84219e−15、应力误差 1.43686e−9。 | 解析 U1 = 0.001x、E11 = 0.001、S11 = 210。限值 1e−10、1e−12、1e−6。 |
| A 左右 RF1 | 20 mm PCG 为 −315000.00000009476、314999.9999999993。10 mm 为 −315000.00000005931、314999.99999999884。 | 参考 −315000、+315000。最大误差 9.47621e−8 < 1e−5。 |
| B，中网格 XMax | 面积 1500，平均 U1 = −0.0005612453554422264，参考 −0.00056124535544223。固定端 RF1 = 1499.9999999998。 | 平均值误差 3.69e−18 < 1e−12。RF1 参考 1500，容差 1e−4。 |
| B，三套网格 | F = (−1500, 0, 0)，M = (0, −22500, 37500)，各方向与解析值相符。 | F、M 各 1e−7。正负压方向与零压另测。 |
| job1-static | 936 节点、625 个 C3D8。Eigen 桌面与 CLI 场量文件 616161 字节完全一致，ρ = 8.19426e−12。PCG 70 次，ρ = 6.58655e−12，RF2 = 77999.999999921。 | 与 Eigen 最大 ΔU = 7.056e−15，ΔRF = 3.07919e−8。 |

B 使用 Z 向通孔，孔心 (50,25)，半径 10，ν = 0.3。OCCT 体积约 140575.222039 mm³。下列三套网格最小有符号体积均为正，节点、内部面、外面、孔边和反力通过旧回归。

| 种子/弦高 | 节点/C3D4 | 离散体积 | XMax 平均 U1 | PCG ρ | 回读 Eigen ρ |
|---|---|---:|---:|---:|---:|
| 12.5/0.5 | 272/864 | 140353.829072 | −0.000548440686908377 | 1.19543e−11 | 3.57307e−14 |
| 8/0.2 | 790/3072 | 140452.206366 | −0.000561245355442226 | 9.14314e−12 | 9.57236e−14 |
| 5/0.08 | 2184/9576 | 140535.473048 | −0.000569253513939230 | 1.03920e−11 | 2.32606e−13 |

### C、D 两套独立物理问题

C 由三个正向面面积 1500、3000、5000 与 `F = −pAn` 得合力。用面心位置与面力叉积求矩。由 `εi = [σi − ν(σj + σk)]/E` 求应变，节点位移为对应正应变乘坐标。D 保留双面压力，ε11 = 0.01/100，σ11 = 210000 × 0.0001 + 0.3 × (−2 − 2) = 19.8。剪切应力和应变解析值均为 0。

| 量 | C 参考及 20 mm 原生 PCG 实测 | D 参考及 20 mm 原生 PCG 实测 |
|---|---|---|
| 正应力 | (−1, −2, −2)。单元 1 首积分点 (−1.00000000000126, −2.00000000000344, −2.00000000000201) | (19.8, −2, −2)。首积分点 (19.799999999897, −1.999999999849, −1.999999999900) |
| 正应变 | (0.2, −1.1, −1.1)/210000，实测 (9.52380952383e−7, −5.23809523811e−6, −5.23809523810e−6) | (0.0001, −7.34/210000, −7.34/210000)，实测 (9.99999999992e−5, −3.49523809517e−5, −3.49523809520e−5) |
| 节点 72 实测 U | (9.523809523914e−5, −2.619047619044e−4, −1.571428571432e−4) | (0.01, −0.001747619047602, −0.001048571428597) |
| 压力 F | 参考 (−1500, −6000, −10000)，实测 (−1499.9999999999998, −6000, −10000.000000000002) | 参考与实测均 (0, −6000, −10000) |
| 压力 M | 参考 (−160000, 477500, −262500)，实测 (−160000, 477499.99999999994, −262500) | 参考 (−160000, 500000, −300000)，实测 (−159999.99999999997, 499999.99999999994, −300000) |
| 支承反力 | 负向三面应为 (1500, 6000, 10000)，实测 (1500.0000000021, 5999.9999999980, 9999.9999999986) | 两端应为 −29700、+29700，实测 −29700.000000042786、29699.99999999984。其余应为 6000、10000，实测 5999.9999998527、9999.9999998044。 |
| 反力矩 | 实测 (160000.000000091, −477499.999999927, 262499.999999828) | 实测 (159999.999998282, −499999.999986569, 299999.999992049) |

C 的 Side-YZ 离散面积 7999.999999999999 mm²，与 8000 相差 9.09e−13，合力 (0, −6000, −10000) N。[B 端面](build/v3-3981673/12c/views/B.csv)、[C 双面](build/v3-3981673/12c/views/C.csv)、[D 右端](build/v3-3981673/12c/views/D.csv) 可直接读取。完整结果取自未变形原始帧，20 mm 每例 72 节点、240 个积分点，10 mm 每例 264 节点、1200 个积分点。以下为原生 FEModel 全量比较。

| 工况与后端 | r | ρ | 最大 ΔU | 最大 ΔE | 最大 ΔS |
|---|---:|---:|---:|---:|---:|
| C20 PCG | 6.1342e-9 | 2.2157e-12 | 1.0447e-15 | 4.8329e-17 | 5.5826e-12 |
| C20 Eigen | 2.3193e-12 | 8.3775e-16 | 6.7763e-19 | 3.6846e-20 | 3.5527e-15 |
| D20 PCG | 4.0566e-7 | 5.4588e-12 | 8.6102e-14 | 4.6927e-15 | 7.4154e-10 |
| D20 Eigen | 5.4760e-11 | 7.3689e-16 | 9.5410e-18 | 6.5730e-19 | 7.4607e-14 |
| C10 PCG | 9.3726e-9 | 5.6289e-12 | 2.3341e-15 | 1.0523e-16 | 2.0203e-11 |
| C10 Eigen | 3.5852e-12 | 2.1532e-15 | 5.4210e-19 | 4.5740e-20 | 7.5495e-15 |
| D10 PCG | 8.3970e-7 | 8.6005e-12 | 1.5368e-13 | 9.9596e-15 | 2.3320e-9 |
| D10 Eigen | 9.5941e-11 | 9.8267e-16 | 1.3878e-17 | 1.2875e-18 | 2.5935e-13 |

| 最大误差或指标 | 原生 8 组 | 参考 INP 独立 CLI 8 组 | 限值 |
|---|---:|---:|---:|
| ρ | 8.60054e−12 | 8.60050e−12 | < 1e−9 |
| U | 1.53684e−13 | 1.53683e−13 | 1e−10 |
| 积分点 E | 9.95960e−15 | 9.95965e−15 | 1e−12 |
| 积分点 S | 2.33199e−9 | 2.33198e−9 | 1e−6 |
| 指定面反力 | 4.97341e−7 | 4.97330e−7 | 1e−5 |
| 压力合力 | 1.81899e−12 | 1.81899e−12 | 1e−7 |
| 压力合力矩 | 5.82077e−11 | 5.82077e−11 | 1e−7 |
| 全模型力平衡 | 4.97341e−7 | 4.97330e−7 | 1e−5 |
| 全模型矩平衡 | 7.25590e−5 | 7.25594e−5 | 1e−3 |

完整精度见 [原生数值表](build/v3-3981673/12c/native.tsv) 和 [CLI 数值表](build/v3-3981673/12c/cli.tsv)。数字按工程精度列示，独立输入与原生生成的浮点尾数略有不同。实际桌面导出的 A/B/C/D 同后端回算与各自内存结果比较，节点 U、RF 和积分点 E、S 四场最大差值均为 0。


## 6. 桌面实测和外部对照

Windows Qt 控件在隔离的 `WA_DontShowOnScreen` 窗口中运行，有真实 Qt 菜单、树、工具按钮、参数对话框、按键、提示区、VTK OpenGL 渲染和鼠标拾取。C、D 主路径包含对象树双击、模块下拉列表鼠标事件、工具箱、多面点击、Shift/Ctrl、Enter、中键确认、替换对话框、作业菜单提交与写出、查看结果、另存、重开及 CSV 导出。测试还包含按程序设置输入控件、方向 QAction、信号及内部断言。未进行人工前台逐键测试。

| 主窗口逻辑尺寸 | 树宽 | 几何视口逻辑尺寸 | 提示区 Y | 消息区高 |
|---|---:|---:|---:|---:|
| 920 × 600 | 158 | 682 × 333 | 474 | 95 |
| 1440 × 900 | 230 | 1130 × 503 | 644 | 225 |
| 1920 × 1080 | 307 | 1533 × 638 | 779 | 270 |
| 2548 × 1519 | 408 | 2060 × 967 | 1108 | 380 |

四个尺寸均实测窗口布局。完整建模在 1440 × 900 逻辑尺寸执行。系统缩放为 150%，DPR 1.5，逻辑 DPI 96。另一轮仅对测试进程设置 `QT_SCALE_FACTOR=0.6666666667`，实测 DPR 1.0，逻辑 DPI 96。两轮表中布局一致。见 [150% 日志](build/v3-3981673/12c/smoke.log)、[100% 日志](build/v3-3981673/12c100/smoke.log) 和 [100% 截图目录](build/v3-3981673/12c100/views/)。

| 证据类别 | 实测内容和图像 |
|---|---|
| 选区与编辑 | [多面选择](build/v3-3981673/12c/views/MultiPick.png) · [孔壁选择](build/v3-3981673/12c/views/HolePick.png) · [长名与继承](build/v3-3981673/12c/views/BCManager.png) · [压力与支承](build/v3-3981673/12c/views/CPressure.png) · [两网格视口](build/v3-3981673/12c/views/CPressureDual.png) |
| 作业 | [缺项及双击定位入口](build/v3-3981673/12c/views/DataCheckIssues.png) · [C 检查](build/v3-3981673/12c/views/CDataCheck.png) · [D 检查](build/v3-3981673/12c/views/DDataCheck.png) · [监视器](build/v3-3981673/12c/views/JobMonitor.png) |
| 结果 | [重开 C](build/v3-3981673/12c/views/CRestored.png) · [重开 D](build/v3-3981673/12c/views/DRestored.png) · [区域报表](build/v3-3981673/12c/views/CQuery.png) · [全模型平衡](build/v3-3981673/12c/views/DFullQuery.png) · [双窗 U1 与 S11](build/v3-3981673/12c/views/Dual.png) · [切回 INP](build/v3-3981673/12c/views/SwitchedINP.png) |
| 反例与探针 | [缺失](build/v3-3981673/12c/views/MissingResult.png) · [损坏](build/v3-3981673/12c/views/DamagedResult.png) 使用临时副本。用修订探针令真实后台回调过期，向完成处理函数注入[受控失败](build/v3-3981673/12c/views/FailedRetryProbe.png)，检查前次成功结果保留。未声称实际后端发生故障。 |
| 其他断言 | 运行期间再次触发提交没有新增 worker，关闭监视器不取消计算，运行中关窗被拒绝。关闭未保存结果、切换到 INP 均测试取消。还检查了树 Enter、右键原样确认、清除陈旧高亮、活动视口关闭再创建、相机联动、剖切、模态 5 阶与显式 21 帧播放。 |

**Abaqus/CAE 2024 对照边界**　仅启动本次独立临时会话，脚本创建 Model-1、100 × 50 × 30 长方体、恒等实例、Static-1 和未提交的 PreviewOnly 作业并保存临时模型。确认了会话与演示文件。两次桌面观察均发生 `GetCursorPos` 拒绝访问，错误码 `0x80070005`。核实进程身份后仅终止本次会话，关闭时商业内核记录 IPC 中断和 ABORT。没有操作用户工程或启动商业求解。未收录商业界面截图、许可日志或专有资源。

下表记录本产品实现和已测路径。Abaqus 的相应默认值、范围、鼠标规则、完成与返回行为均待现场核实。参考目录中的既有截图和历史文档只作设计参考，旧 ODB 表只作历史证据。

| 模块和当前对象 | CAEStudio 入口及字段 | 继续、提示、完成与返回 |
|---|---|---|
| Load，当前部件 | 工具 → 集合 / 表面，自动建议 Set-n / Surface-n | 按精确角色选择，多面计数，确认写入树，管理器查看引用。上一步返回草稿，取消恢复先前选区。 |
| Load，恒等实例 | 创建边界条件，固定默认 Initial，位移框默认自由 | 复用集合或拾取，确认后填写分量，管理器列出来源与继承，取消不生成空对象。 |
| Load，Static-1 | 均布面压力，初始建议 +1 MPa | 复用表面或直接拾取，完成后预览正负箭头。回到区域或取消不改提交值。 |
| Job，Job-1 | 默认 Native CSR PCG，数据检查、写出、提交和结果各自独立 | 缺项双击定位，监视期间允许关闭监视器。成功停留在作业模块，查看结果后进入可视化。 |
| Visualization，当前结果 | 默认当前唯一来源、当前步帧、全模型及全部变量 | 选择区域与变量后查看表格，写出新 CSV。关闭不修改模型或场量。 |

## 7. 完整回归、交付包与复验

最终构建、完整 CTest、独立 WorkbenchSmoke、补充 100% 测试、安装、两次正式打包、两次正式独立验证均返回 0。Release CTest 共 24 项，用时 61.78 秒。断言目标用 `/UNDEBUG` 覆盖 `/DNDEBUG`，编译器 D9025 提示系测试目标显式覆盖。C3D8Smoke 若断言被关闭会编译报错。StaticSmoke 与 PlateLoadSmoke 的输出分别放入新的随机目录。无失败测试被删除。

- 原有 16 项均通过，包括 WorkbenchSmoke、NativeSmoke、GeometrySmoke、NonlinearStaticSmoke、C3D8Smoke、AnalysisModelSmoke、ExplicitDynamicsSmoke、DisplacementResultSmoke、ModalSmoke、StepManagerSmoke、BlockSmoke、StaticSmoke、CompareSmoke、PressureSmoke、PlateSmoke、PlateLoadSmoke。
- 新增 8 项均通过，包括 MultiCli、Migration、ConditionSmoke、MultiNative、DeckSmoke、ResultStore、QuerySmoke 和 ProjectRecovery。ProjectRecovery 启动独立程序检查旧版强制复算、v3 直读、同网格交换、缺失、截断和压力变更。直读必须启动 0 次求解且 U/RF/S/E 云图有效，强制复算必须启动 1 次。合法模型无有效结果时直读预期为 15。
- 普通 CTest 的 CompareSmoke 隔离环境未发现 PARDISO。另行指定 MKL 包中的运行库重跑 [CompareSmoke](build/v3-3981673/publish/compare-mkl.log)，退出 0。A20、A10、job1-static 的 PARDISO 相对残差分别为 4.95488e−16、6.71449e−16、2.66258e−12。
- 源码 ZIP 含 229 项，排除本地编辑器设置和开发提示，保留产品、构建脚本、独立测试夹具和工程文档。另行在空目录解压后 [重新配置](build/v3-3981673/publish/source-config.log)、[重新构建](build/v3-3981673/publish/source-build.log)、[CTest 24/24](build/v3-3981673/publish/source-ctest.log)，用时 61.56 秒。源码包 SHA-256 为 `5392D4FC57610E69EA22AF954BEAE13ECEFF642251E2D2AF3D2F3E71EFA94D21`。
- 每个发布 ZIP 各自解压，验证时子进程 PATH 只保留 Windows 系统路径，清除 Qt、QML、OCCT、VTK、Intel、MKL、OpenMP 和 TBB 等相关变量。先运行包内程序与 CLI，再临时复制外部 WorkbenchSmoke 到测试副本。正式 ZIP 均不含该驱动。独立校验 ZIP CRC 和安装目录的全部公共文件字节一致。[独立二进制复核](build/v3-3981673/publish/fields.log) 用 Python 读取两包的同伴、CLI 结果、桌面导出复算及 PARDISO 结果共 14 份，逐节点、逐积分点核对解析值与反力矩，全部通过。

| 包 | SHA-256 | 独立验证 |
|---|---|---|
| 轻量 | `5526FEA4364F2418964FBF9663C8AD7FEFE6C84328790073F77D1DBA5ACE2A67` | [退出 0](build/v3-3981673/publish/verify-light-final.log)，无 Intel DLL。v1/v2 复算、v3 恢复及重算、导出、损坏降级、CSV、两视口和 101 项命令状态通过。[解压测试截图](build/v3-3981673/verify-6b04f8a262b24f1da605549445dd2c4b/views/) |
| MKL | `1B7856D2D31C2F9519B3A264F2560DBC1E2C9A5572E0D92F96E1B1834CC765CA` | [退出 0](build/v3-3981673/publish/verify-mkl-final.log)，完成与轻量版相同的验证，另通过 --check-pardiso 及 C、D 的 PARDISO 复算。[解压测试截图](build/v3-3981673/verify-8d9e1d8daa0f4a9ab188fac96a8287f9/views/) |

MKL 版检查实际进程中 mkl_rt.3.dll、mkl_core.3.dll、mkl_intel_thread.3.dll 和 libiomp5md.dll 的路径均为该解压包的 mkl 子目录。oneMKL 2026.1.0。C20、D20 的 PARDISO 相对残差分别为 5.19205e−16、3.03384e−16，最大积分点应力误差分别为 2.665e−15、5.3291e−14 MPa。

### PowerShell 复测入口

在仓库根目录运行。使用含空格的路径时保留引号。已有验证目录和旧 ZIP 均无需改动。

```powershell
$build = "build/retest-" + [guid]::NewGuid().ToString("N")
cmake -S . -B $build -G "Visual Studio 17 2022" -A x64 -T host=x64
if ($LASTEXITCODE) { throw "Configure" }
cmake --build $build --config Release --target ALL_BUILD -- /m:3 /nr:false
if ($LASTEXITCODE) { throw "Release" }
ctest --test-dir $build -C Release -V --no-tests=error
if ($LASTEXITCODE) { throw "Regression" }
& "$build/Release/WorkbenchSmoke.exe" "$build/views" abaqus/job1-static examples/plate-with-hole.cspart
if ($LASTEXITCODE) { throw "Desktop" }
cmake --install $build --config Release --prefix "$build/CAEStudio"
if ($LASTEXITCODE) { throw "Install" }
.\package.ps1 -BuildDir $build -InstallDir "$build/CAEStudio"
.\package.ps1 -BuildDir $build -InstallDir "$build/CAEStudio" -WithMKL -OneApiRoot 'D:\Program Files (x86)\Intel\oneAPI'
Get-ChildItem -Path "$build/*.zip" | ForEach-Object {
    .\test\VerifyRelease.ps1 -BuildDir $build -Archive $_.FullName
}
```

如仅验证本轮发布物，直接把 `-BuildDir` 设为 `build/v3-3981673`，分别向 `-Archive` 传入开头的两个最终 ZIP 路径。全部实际命令和非零尝试见 [发布日志](build/v3-3981673/publish/run.txt)。证据 ZIP 收录分阶段记录、命令对照、桌面截图、报表、发布验证与原始算例。解压后的 `01/` 至 `12c/` 等目录对应本报告链接中的 `build/v3-3981673/` 下同名目录。另有 [证据校验文件](build/v3-3981673/publish/CAEStudio-v3-evidence.sha256)。本地基线源码备份、未成功安装目录和商业演示文件未装入交付 ZIP。

## 8. 交付边界与风险

1. **通过范围**　限一个三维实体、单恒等实例、一个整体均质截面、各向同性小变形、一个真实静力步和一个可重复提交的作业。支持长方体 C3D8 和单个 Z 向通孔板 C3D4。Initial 只提供初始条件。几何集合限精确面，未开放任意节点手工集。
2. **暂未实施**　原生多步载荷历史、多实例、接触、通用四面体、完整草图约束、非线性压力、面牵引、多作业调度、跨模型同时比较、ODB 直读与远程求解。INP 导出仅核验 CAEStudio 支持的线弹性静力子集。
3. **结果使用**　恢复范围限与输入一致的最近成功解。写入新版本和保存失败均可能留下未引用同伴，不自动清理。用户移动或备份时应携带同伴文件。输入摘要用于一致性检查，不能证明外部文件来源。区域查询只支持当前活动来源，原生静力支持压力与反力平衡。INP 保留模型单位，缺失或不支持的数据标记不可用。表格预览 500 行，CSV 写出全量，超大网格查询和导出耗时未做上限压测。
4. **验证边界**　测试使用本机 Windows 图形环境及隔离的子进程，未在另一台全新安装的 Windows 机器上测试。真实 Qt 事件回归与探针已分别说明。Abaqus 前台逐控件对照仍受环境阻塞，商业求解及商业 INP 导入未运行。旧 ODB 误差不计入本轮结论。未进行代码提交或对外发布。
