# CAEStudio 项目结构
- [1. 后台求解-\>结果持久化](#1-后台求解-结果持久化)
  - [1.1. 时序图](#11-时序图)
  - [1.2. 创建后台任务核心代码](#12-创建后台任务核心代码)
- [2. 结果反序列化-\>显示云图](#2-结果反序列化-显示云图)
  - [2.1. 时序图](#21-时序图)
  - [2.2. 结果反序列化核心代码](#22-结果反序列化核心代码)
- [3. 计算数据组织关系图](#3-计算数据组织关系图)
- [结果数据组织关系图](#结果数据组织关系图)
- [4. 求解流程](#4-求解流程)
  - [4.1. 入口与分析步分派](#41-入口与分析步分派)
  - [4.2. 静力分析](#42-静力分析)
  - [4.3. 显式动力分析](#43-显式动力分析)
  - [4.4. 线弹性模态分析](#44-线弹性模态分析)

## 工作台与工程状态

| 职责 | 入口与依赖 |
|---|---|
| 布局和对象定位 | `MainWindowLayout.cpp` 管理数据库树、工具箱堆栈、视口页面、分隔比例和提示区。模块用固定枚举，树节点保存对象键及命令键。部件特征继续由 PartModule 和 QUndoStack 管理。 |
| 命令与上下文 | `MainWindowProject.cpp` 管理文档生命周期和模块选择。`WorkbenchCommands.cpp` 让菜单、工具箱和树复用 QAction。模块决定命令，Workspace 决定几何、网格、求解及结果显示。模块切换不会创建对象或提交计算。 |
| 选区和提交 | `WorkbenchPick.cpp` 持有 PickDraft。PartViewport 将显示拾取映射到 OCCT 面角色。确认前只更新草稿和显示，取消恢复原选区。NativeMarks 为各 VTK 窗口分别创建 mapper 和 actor，图元不可拾取。`MainWindowNative.cpp` 处理对象校验、网格和提交。 |
| 作业与结果 | `WorkbenchJobs.cpp` 汇总前置条件、定位失效对象、展示非模态监视器。QtConcurrent 按值捕获 FEModel 和后端，QFutureWatcher 由窗口持有。结果步、帧和变形共享，MainWindowViews 的每个视口独立保存分量与图例，活动视口同步工具栏和设置面板。 |
| 数值边界 | 种子预览与生成调用同一分段设计。几何、显示、MeshData、FEModel 与 StepResult 逐层转换。显示三角片和临时单元下标不作为工程引用。 |

### 原生工程 v3 的所有权与迁移

| 层 | 持有与调用方向 |
|---|---|
| 文档 | `NativeProject` 记录单部件参数、对象完成标志、名称、作业配置和最近一次已保存的结果引用。`Study` 拥有 Region 与 Condition 列表，引用以稳定 ID 连接，名称只用于显示与导出映射。 |
| 交互 | `RegionEditor`、`ConditionEditor` 使用工作副本。`WorkbenchPick` 从精确几何角色构造候选列表。部件 ID 与孔特征 ID 区分删除前后的同名孔，失效区域需重新选择。列表双击、树双击、Enter 和右键以对象 ID 定位。 |
| 事务 | `ProjectEdits` 校验后向 `PartModule` 的一个 40 层 QUndoStack 压入工程定义操作，和特征按时间交错。网格、相机、提交与文件操作不入栈。部件文件保存点与工程快照独立，结果未保存也会触发关闭保护。 |
| 离散 | `resolveRegion` 把集合展开为去重节点，表面展开为单元 ID 和局部面号。`constraints` 合并同值、保留来源，拒绝异值，依据刚体位移矩阵的秩检查支承。`checkPressures` 允许邻面共边，拒绝重复面，检查同面法向驱动。 |
| 输入 | `prepareInput` 返回定位键、诊断、离散计数及可选 FEModel。数据检查、提交和 `NativeDeck` 写出各自重新构建。导出保留单元拓扑、局部面号、材料截面、U/RF/E/S 请求，以编号别名和 JSON 注释映射对象。原生求解不经过文本。 |
| 结果 | `NativeResults` 校验输入和场量。`RegionReport` 从原始帧提取节点、积分点和节点外推值，通过与压力相同的形函数积分计算面权重。`ReportDialog` 只做筛选、预览和文件交互。 |

`ProjectMigration.h` 只在读旧版时调用。v1 用 solidSection 恢复材料、截面和赋予，沿用实例与步标志并补缺省名称。v2 保留各标志、命名、种子、弦高、后端、作业和历史摘要。两版非空 fixed 生成 Initial 固定集合，非空 loaded 按 pressure 生成表面压力或位移集合。空字段不建条件，未知面等待修复。旧文件不自动回写，显式保存统一用 v3。v3 的 u 数组以 null 表示自由，数值 0 表示指定零。旧多部件 .cspart 保留独立格式。

### 失效和失败恢复

| 事件 | 网格 | 当前结果 |
|---|---|---|
| 几何、种子或弦高改变，删除网格 | 卸载 | 清除 |
| 材料、赋予、实例、分析步设置、被引用成员、BC、压力、后端改变 | 保留 | 过期，撤销物理输入后保守复算 |
| 纯改名、未用区域、显示、取消或无变化确认 | 保留 | 保留 |
| 提交失败且输入未改变 | 保留 | 标记本次失败，仍可查看上次成功结果 |
| 文件丢失、损坏、输入不符或未知结果版本 | 重建 | 禁用查看，保留模型并提示重新提交 |

提交冻结模型和后端。窗口持有 QFutureWatcher，工作线程仅持快照。完成时比较文档、运行 ID、修订和当前规范输入标识。运行中禁止重复提交和关窗，成功后停在作业模块。关闭非模态监视器不终止计算。INP 与原生共用一个活动分析网格，导入先验证和确认保存，再卸载旧来源，结果栏和树区分当前计算、已恢复、INP 与旧 CSV。

`inputIdentity` 用固定版本的 QDataStream 写入过程、输出、后端、材料、网格顺序、节点 ID 与坐标、单元 ID、类型、连接及按键排序的实际约束和压力，取 SHA-256。名称、路径与日志不参与。保存先写新同伴，再用 QSaveFile 原子提交带相对文件名、运行摘要与校验值的 JSON。恢复限定同目录的合法文件名，检查输入、摘要和文件内容、步帧及维度。旧摘要本身不能恢复场量。写工程失败可能留下未被引用的同伴，不主动删除历史文件。摘要用于完整性检查，不提供来源认证。

## 原生单部件工程

- `CAEGeometry` 用 OCCT 构造精确实体，给基体平面和孔壁标注几何角色。每次重建后按角色重绑区域。显示三角片、VTK 网格和求解网格分别管理。
- `CAEModel` 的 `blockMesh` 与 `plateMesh` 生成 MeshData、节点集和按 Abaqus 局部面编号记录的边界。单孔板从上下端面的精确直线与圆边读取轮廓，矩形子区和孔周条带独立保留约束边，挤出棱柱按全局节点顺序切分。
- `staticModel` 把材料、区域、边界条件与载荷装入 FEModel。`pressureForces` 对外向定序的单元面计算一致节点力，四边形使用双线性形函数与 2×2 Gauss 积分，平面三角形解析积分。完整外力进入 originalRhs。
- `CAESolver` 为 GUI、CLI 和回归测试提供同一份 INP、单元、装配、solveSteps 和 StepResultIO 实现。`CAENative` 仅用 C++17。单个无耦合线弹性静力步选自研稀疏约化时，装配、约化、矩阵向量乘、IC(0)、PCG 和原系统残差都使用自有 CSR。其他静力组合沿用原装配及适配器，模态路径保持直接法。
- 下文关于输入文件指纹、同名结果和兼容 CSV 的时序适用于 INP 工作目录。原生工程使用上面的相对同伴文件规则。

## 1. 后台求解->结果持久化
### 1.1. 时序图

```mermaid
---
config:
  sequence:
    mirrorActors: true
---
sequenceDiagram
    actor U as user
    participant UI as UI界面<br/>mainWindow
    participant W as 后台任务
    participant S as 求解
    participant IO as 结果持久化
    opt 查看分析步
        U->>UI: Ctrl+I 打开分析步表格
        UI-->>U: 单击表格行查看该步详情
    end
    U->>UI: F5 打开求解设置<br/>调用 MainWindow::onSolve()
    UI-->>U: 展示求解方法和导入提示
    U->>UI: 确认求解全部分析步
    UI->>UI: 校验 INP 文件指纹
    UI-)W: 后台任务<br/>调QtConcurrent::run()
    W->>S: 调solveSteps(model, ...)
    loop 每个分析步完成时
        S-->>W: 步名与耗时
        W--)UI: QPromise 发布日志
    end
    S-->>W: 返回结果steps
    W->>IO: 调StepResultIO::save(outputPath,...)
    IO-->>W: 结果文件保存成功返回true
    W--)UI: 后台任务结束,通知界面
```

### 1.2. 创建后台任务核心代码

[MainWindow::onSolve()](ui/src/MainWindow.cpp) 通过 `QPromise<QString>` 逐条发布日志，界面线程在收到 `resultReadyAt` 时显示对应消息。`finished` 只负责结束求解状态并恢复界面操作。

```cpp
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::resultReadyAt, this,
            [this, watcher](int index) { appendLog(watcher->resultAt(index)); });
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher] {
        watcher->deleteLater();
        solving_ = false;
        updateActionStates();
    });
```

## 2. 结果反序列化->显示云图
### 2.1. 时序图

```mermaid
sequenceDiagram
    actor U as user
    participant UI as UI界面<br/>mainWindow
    participant IO as 结果文件读写<br/>StepResultIO
    participant B as 结果网格更新<br/>vtkBuilder
    participant V as 网格视口<br/>MeshViewport
    U->>UI: 查看结果<br/>MainWindow::showResultOptions()
    UI->>UI: 切换到后处理工作区<br/>switchWorkspace(Workspace::Postprocess)
    UI->>UI: 加载已保存的结果文件<br/>loadSavedResults()
    UI->>IO: 读取并反序列化结果<br/>StepResultIO::load(resultFilePath_, ...)
    IO-->>UI: 返回各分析步结果,存入 resultSteps_
    UI->>UI: 准备显示所选分析步<br/>showResultStep()
    UI->>UI: 更新当前结果帧<br/>showResultFrame(frameCount - 1)
    UI->>B: 将当前帧的各类结果写入结果网格
    UI->>V: 把结果网格交给视口<br/>setMesh(resultGrid_, false, false)
    UI->>UI: 读取当前选中的结果分量<br/>updateResultDisplay()
    UI->>V: 显示所选分量的云图<br/>setContour(...)
```

### 2.2. 结果反序列化核心代码

```cpp
std::vector<StepResult> StepResultIO::load(const QString &path, ...) {
    QFile file(path);  // 创建文件对象, 关联路径
    QDataStream in(&file); // 创建二进制数据流对象
    quint64 nodes{}, elements{}; // 节点总数,单元总数
    quint32 count{}; // 分析步总数
    in >> nodes >> elements >> count; // 依次读取节点总数,单元总数,分析步总数
    
    /// 定义lambda: 读取指定数量的double值,并写入指定数组
    const auto components = [&in](double *values, std::size_t size, bool allowNaN) {
        for (std::size_t i = 0; i < size && in.status() == QDataStream::Ok; ++i) 
            in >> values[i];
    };

    std::vector<StepResult> results;  // 创建结果空数组
    for (quint32 stepIndex = 0; stepIndex < count; ++stepIndex) { // 遍历每个分析步
        quint16 nameSize{};
        in >> nameSize;  // 分析步名称字节长度
        auto name = file.read(nameSize); // 分析步名称
        quint8 flags{}; // 分析步字段位掩码
        quint32 frames{}; // 分析步帧数
        in >> flags >> frames; 

        auto &step = results.emplace_back(); // 新建分析步容器,添加到尾部
        step.name = name.toStdString();  // 写入分析步名称
        step.fields = decode(flags);  // 字段位解码
        const auto &fields = step.fields;

        const quint64 vectorSize = nodes * 3; // 位移,反力相关各物理量的分量数
        const quint64 materialComponents = 6 * (fields.strain + fields.stress); // 应力,应变相关分量总数
        const auto nodalFields = fields.displacement + fields.reaction 
                                + fields.rotation + fields.reactionMoment; // 位移,反力相关物理量启用数量
        const quint64 minimumFrameBytes = sizeof(double) * (1 + vectorSize * nodalFields + nodes * materialComponents) +
                                          (fields.material() ? elements * (sizeof(quint16) + 
                                          materialComponents * sizeof(double)) : 0); // 保存单帧结果所需总字节数
        if (frames > static_cast<quint64>(file.bytesAvailable()) / minimumFrameBytes)
            return invalid();

        double previous = -1.0;
        for (quint32 frameIndex = 0; frameIndex < frames; ++frameIndex) { // 遍历所有帧
            auto &frame = step.frames.emplace_back();  // 新建帧,添加到尾部
            in >> frame.nodal.time;  // 读取当前时间
            previous = frame.nodal.time;
            if (fields.material()) {  // 如果启用应力应变,初始化相关数组
                frame.material.time = frame.nodal.time;
                frame.material.nodes.resize(mesh.nodes.size());
                frame.material.integrationPoints.resize(mesh.elements.size());
            }
            transferFields(
                frame,  // 当前待填充结果帧
                fields,  // 当前分析步启用的字段
                [&](auto &values) {
                    values.resize(static_cast<std::size_t>(vectorSize));
                    components(values.data(), values.size(), false);
                },  // 位移,反力相关物理量
                components,  // 供内部调用
                [&](auto &elementPoints) {
                    quint16 size{};
                    in >> size; 
                    elementPoints.resize(size);
                });  // 积分点向量字段
        }
    }
    return results;
}
```

```cpp
template <typename Frame, typename Vector, typename Components, typename Points>
void transferFields(Frame &frame, const ResultFields &fields, Vector vector, Components components, Points elementPoints) {
    if (fields.displacement)
        vector(frame.nodal.displacements);
    if (fields.reaction)
        vector(frame.nodal.reactions);
    if (fields.rotation)
        vector(frame.nodal.rotations);
    if (fields.reactionMoment)
        vector(frame.nodal.reactionMoments);
    if (!fields.material())
        return;
    for (auto &node : frame.material.nodes) {
        if (fields.strain)
            components(node.data(), 6, true);
        if (fields.stress)
            components(node.data() + 6, 6, true);
    }
    for (auto &element : frame.material.integrationPoints) {
        elementPoints(element);
        for (auto &point : element) {
            if (fields.strain)
                components(point.strain.data(), 6, false);
            if (fields.stress)
                components(point.stress.data(), 6, false);
        }
    }
}
```

## 3. 计算数据组织关系图

```mermaid
classDiagram
    direction LR
    MeshNode : id 节点编号
    MeshNode : coordinates 节点坐标

    MeshElement : id 单元编号
    MeshElement : nodeIds 单元连接表

    MeshData *-- "0..*" MeshNode : nodes
    MeshData *-- "0..*" MeshElement : elements
    MeshData *-- "1" NodeSets : nodeSets 映射表
    MeshData *-- "1" ElemSets : elemSets 映射表

    MaterialDatabase *-- "0..*" MaterialData : materials
    MaterialDatabase *-- "1" ElementMaterialMap : materialNameByElementId 分配表

    AmplitudeMap *-- "0..*" SmoothStepAmplitude : 按幅值名称存储

    StaticStep : bool perturbation 是否线性扰动
    StaticStep : optional~double~ initialIncrement 初始增量步长
    StaticStep : optional~double~ minimumIncrement 最小增量步长
    StaticStep : optional~double~ maximumIncrement 最大增量步长
    ExplicitDynamicsStep : optional~double~ timeIncrement 指定时间步长
    FrequencyStep : optional~size_t~ modeCount 请求模态阶数

    class StepParameters {
        <<variant>>
    }
    StepParameters ..> StaticStep : 静力
    StepParameters ..> ExplicitDynamicsStep : 显式动力
    StepParameters ..> FrequencyStep : 模态

    AnalysisStep : string name 分析步名称
    AnalysisStep : double duration 分析步总时长
    AnalysisStep : +type() AnalysisType
    AnalysisStep : +isPerturbation() bool
    AnalysisStep *-- "1" StepParameters : parameters 分析参数三选一
    AnalysisStep *-- "0..*" NodalLoad : loads 载荷
    AnalysisStep *-- "0..*" NodalBoundary : boundaries 边界
    AnalysisStep *-- "1" OutputRequest : output 输出控制

    FEModel *-- "1" MeshData : mesh 网格数据
    FEModel *-- "1" MaterialDatabase : matDatabase 材料库
    FEModel *-- "1" AmplitudeMap : amplitudes 幅值曲线映射表
    FEModel *-- "0..*" AnalysisStep : steps 分析步
    FEModel *-- "0..*" KinematicCoupling : kinematicCouplings 耦合约束集合
```

## 结果数据组织关系图

`solveSteps()` 按分析步顺序返回 `std::vector<StepResult>`

后处理时，`StepResultIO::load()` 将同一结构的结果读入 `MainWindow::resultSteps_`。

```mermaid
classDiagram
    direction TB
    MainWindow *-- "0..*" StepResult : resultSteps_ 分析步结果
    StepResult : string name 分析步名称
    StepResult *-- "1" ResultFields : fields 输出字段开关
    StepResult *-- "0..*" FieldResultFrame : frames 按步时间或模态阶次排列

    ResultFields : bool displacement 位移
    ResultFields : bool reaction 反力
    ResultFields : bool rotation 转角
    ResultFields : bool reactionMoment 反力矩
    ResultFields : bool strain 应变
    ResultFields : bool stress 应力
    ResultFields : +any() bool
    ResultFields : +material() bool

    FieldResultFrame : 单帧结果
    FieldResultFrame : optional~double~ frequency 固有频率
    FieldResultFrame *-- "1" DisplacementFrame : nodal 节点结果
    FieldResultFrame *-- "1" ElasticResultFrame : material 积分点结果

    DisplacementFrame : double time 步内时间
    DisplacementFrame : VectorX displacements 位移
    DisplacementFrame : VectorX reactions 反力
    DisplacementFrame : VectorX rotations 转角
    DisplacementFrame : VectorX reactionMoments 反力矩

    ElasticResultFrame : double time 步内时间
    ElasticResultFrame *-- "0..*" NodalStressStrainValues : nodes[i] 节点
    ElasticResultFrame *-- "0..*" IntegrationPointState : integrationPoints[e][p] 积分点

    NodalStressStrainValues : double[12] 前六项应变 后六项应力
    IntegrationPointState : double[6] stress 应力
    IntegrationPointState : double[6] strain 应变
```

- **分析步与帧** 启用输出时，线性静力保存一帧，非线性静力和显式动力按输出计划保存多帧。
- **节点结果** 每个启用的节点向量按网格节点顺序存储，每个节点占三个分量。例如，节点索引 `i` 的 X 向位移为 `frame.nodal.displacements[3 * i]`。
- **积分点结果** 请求应变或应力时，`fields.material()` 为真，`material.time` 与 `nodal.time` 一致。`e` 是网格单元索引，`p` 是单元内积分点索引。`ElementStatesManager::snapshot()` 将积分点结果外推到节点，对共享节点取相邻单元贡献的平均值，写入 `nodes[i]`。

## 4. 求解流程

### 4.1. 入口与分析步分派

#### 4.1.1. 从打开模型到保存结果文件

```mermaid
---
config:
  theme: base
  layout: dagre
  htmlLabels: false
  themeVariables:
    fontSize: "14px"
    fontFamily: "Microsoft YaHei, sans-serif"
    lineColor: "#64748b"
    edgeLabelBackground: "#ffffff"
    primaryTextColor: "#24364b"
  flowchart:
    subGraphTitleMargin: { top: 4, bottom: 6 }
    nodeSpacing: 18
    rankSpacing: 21
    padding: 7
    wrappingWidth: 260
    curve: basis
---
flowchart TB
    subgraph OpenFile["MainWindow::onOpenFile()"]
        direction LR
        Open("getItem() 选择模式<br/>getExistingDirectory() 选择目录")
        Read("AbaqusInpReader::read()<br/>读取 INP")
        Store("std::move(readResult.model)<br/>写入 currentModel_")
        Open --> Read
        Read -->|校验并建网格| Store
    end

    subgraph OnSolve["MainWindow::onSolve()"]
        direction TB
        Prepare("fingerprint() 核对指纹<br/>connect() 注册完成回调")
        Prepare --> Submit("QtConcurrent::run()<br/>按值捕获模型、路径和文件指纹")
        subgraph Run["后台任务 · 线程池"]
            direction LR
            Solve("solveSteps()<br/>求解各分析步")
            Save("StepResultIO::save()<br/>保存结果")
            File[("resultFilePath_<br/>同名 .results 文件")]
            Solve -->|steps| Save
            Save -->|成功| File
        end
        Submit -->|提交任务| Run
        Submit -->|返回 QFuture| Track("watcher->setFuture()<br/>界面线程跟踪任务")
    end
    OpenFile -->|点击求解| OnSolve

    classDef model fill:#e3f0ff,stroke:#6094c9,color:#123f6d
    classDef solver fill:#ede9ff,stroke:#9176ce,color:#472a81
    classDef result fill:#dcf5eb,stroke:#40977f,color:#105744
    class Open,Read,Store model
    class Prepare,Track model
    class Submit,Solve solver
    class Save,File result
    style OpenFile fill:#f1f7ff,stroke:#93b6df,color:#183d69
    style OnSolve fill:#f7f9fc,stroke:#aabbd0,color:#203853
    style Run fill:#f7f5ff,stroke:#b0a0dd,color:#48347c
```

#### 4.1.2. solveSteps() 内部流程

```mermaid
---
config:
  theme: base
  layout: dagre
  htmlLabels: false
  themeVariables:
    fontSize: "14px"
    fontFamily: "Microsoft YaHei, sans-serif"
    lineColor: "#64748b"
    edgeLabelBackground: "#ffffff"
    primaryTextColor: "#24364b"
  flowchart:
    subGraphTitleMargin: { top: 4, bottom: 6 }
    nodeSpacing: 18
    rankSpacing: 16
    padding: 7
    wrappingWidth: 280
    curve: basis
---
flowchart TB
    subgraph Steps["solveSteps()"]
        direction TB
        Check("executableSteps(model)<br/>检查分析步组合")
        Check -->|无效| Error("抛出 std::invalid_argument")
        Check -->|有效| Next{{"遍历可求解步"}}
        Next -->|遍历结束| Return(["返回 results"])
        Next -->|取当前步| First{{"if (!builder)<br/>首次构建？"}}
        First -->|是| Build("builder.emplace(model, storage)<br/>创建单元和材料")
        First -->|否| Update("builder.build(*step)<br/>按步参数和材料构建或更新问题")
        Build --> Update
        Update --> Dispatch{{"StepSolver::solve()<br/>std::visit 按问题类型调用求解器"}}

        Dispatch -->|RawLinearSystem| Linear("LinearStaticSolver::solve()<br/>线弹性求解")
        Dispatch -->|NonlinearStaticProblem| Nonlinear("NonlinearStaticSolver::solve()<br/>Newton 增量迭代")
        Dispatch -->|ExplicitDynamicsProblem| Dynamic("ExplicitDynamicsSolver::solve()<br/>中心差分积分")
        Dispatch -->|ModalProblem| Modal("solveModes()<br/>块 Lanczos 提取固有频率和振型")
        Modal --> Collect
        Linear --> Single("result.frames.emplace_back()<br/>按需写入单帧")
        Nonlinear --> History("appendHistory()<br/>按帧合并节点与材料结果")
        Dynamic --> History
        Single --> Collect("results.push_back()<br/>汇入本步 StepResult")
        History --> Collect
        Collect --> Next
    end

    classDef model fill:#e3f0ff,stroke:#6094c9,color:#123f6d
    classDef solver fill:#ede9ff,stroke:#9176ce,color:#472a81
    classDef result fill:#dcf5eb,stroke:#40977f,color:#105744
    classDef decision fill:#fff1cf,stroke:#ce943c,color:#77450c
    classDef failure fill:#ffeaeb,stroke:#d8757c,color:#902c3a
    class Check,Build,Update model
    class Next,First,Dispatch decision
    class Linear,Nonlinear,Dynamic,Modal solver
    class Single,History,Collect,Return result
    class Error failure
    style Steps fill:#f7f9fc,stroke:#aabbd0,color:#203853
```

`solveSteps()` 按输入顺序执行分析步。显式动力仅支持单独执行，静力扰动和模态分析要求材料库无塑性。单步异常会附上步名并返回界面。

每次调用 `solveSteps()` 都创建独立的构建器和求解器，两者在分析步之间复用。

- `AnalysisProblemBuilder::build(step)` 根据步参数和材料选择问题类型，更新载荷与约束。构建器引用原模型，持有当前 `AnalysisProblem`。返回的只读引用只在下一次构建或修改单元前有效。
- `StepSolver` 持有线性求解器的分解缓存和非线性分析的收敛状态。即使某一步关闭输出，也会执行求解并保留历史。
- 扩展分析类型时，为 `StepParameters` 的新成员提供 `buildProblem` 重载。若需要新的问题结构，将它加入 `AnalysisProblem` 并提供对应的 `solveProblem` 重载。两处 `std::visit` 在编译时检查类型覆盖。只有步组合规则变化时才需要调整 `executableSteps()`。

### 4.2. 静力分析

#### 4.2.1. 线弹性静力

```mermaid
---
config:
  theme: base
  layout: dagre
  htmlLabels: false
  themeVariables:
    fontSize: "14px"
    fontFamily: "Microsoft YaHei, sans-serif"
    lineColor: "#64748b"
    edgeLabelBackground: "#ffffff"
    primaryTextColor: "#24364b"
  flowchart:
    subGraphTitleMargin: { top: 4, bottom: 6 }
    nodeSpacing: 18
    rankSpacing: 16
    padding: 7
    wrappingWidth: 280
    curve: basis
---
flowchart TB
    subgraph Steps["AnalysisProblemBuilder · 线弹性静力"]
        direction TB
        First{{"是否需要装配刚度？"}}
        First -->|是| Build("buildElasticSystem()<br/>装配或复用刚度 K，按需投影耦合自由度")
        First -->|否| Update("复用 K，更新载荷和指定位移")

        subgraph Solver["LinearStaticSolver::solve()"]
            direction TB
            Check("校验算法与约束选项<br/>collectConstraintIndices() 划分自由度")
            Check --> Method{{"if (dense) · constraintMethod<br/>按矩阵存储和约束方法分派"}}
            Method -->|稠密 · 约化法| Reduction("solveDenseByReduction()<br/>消去指定位移，解约化方程")
            Method -->|稠密 · 乘大数法| Penalty("solveDenseByPenalty()<br/>加入罚项，解修正方程")
            Method -->|稀疏 · 约化法| SparseReduction("SparseFactorization::solve()<br/>解约化方程，回填自由位移")
            Method -->|稀疏 · 乘大数法| SparsePenalty("SparseFactorization::solve()<br/>求解加罚后的稀疏方程")

            subgraph Recovery["按需恢复结果"]
                direction LR
                Reaction("Ku − F<br/>计算约束反力")
                Expand("expandDisplacements()<br/>expandReactions()<br/>恢复耦合节点结果")
                Material("updateTrial() → commit()<br/>snapshot() 提取应力应变")
                Reaction --> Expand --> Material
            end

            Reduction --> Recovery
            Penalty --> Recovery
            SparseReduction --> Recovery
            SparsePenalty --> Recovery
        end

        Build --> Solver
        Update --> Solver
        Solver -->|"fields.any()"| Frame("result.frames.emplace_back()<br/>写入单帧，设置步内时间")
    end

    classDef model fill:#e3f0ff,stroke:#6094c9,color:#123f6d
    classDef solver fill:#ede9ff,stroke:#9176ce,color:#472a81
    classDef result fill:#dcf5eb,stroke:#40977f,color:#105744
    classDef decision fill:#fff1cf,stroke:#ce943c,color:#77450c
    class First,Method decision
    class Build,Update,Check model
    class Reduction,Penalty,SparseReduction,SparsePenalty solver
    class Reaction,Expand,Material,Frame result
    style Steps fill:#f7f9fc,stroke:#aabbd0,color:#203853
    style Solver fill:#f7f5ff,stroke:#b0a0dd,color:#48347c
    style Recovery fill:#f1faf6,stroke:#91c9b6,color:#105744
```

稠密分支调用 `linalg::solveCholesky()`。线弹性稀疏分支用 Eigen Cholesky、MKL PARDISO 或自编 PCG，刚度、约束自由度集合和求解选项一致时复用分解或预处理。反力取自原始方程。普通步记录步末时间，扰动步记录 `0`。[LinearStaticSolver.cpp](solver/analysis/src/LinearStaticSolver.cpp)

#### 4.2.2. 材料非线性静力

```mermaid
flowchart TD
    A["build(step) → NonlinearStaticProblem<br/>首次建立问题，跨步复用 AnalysisContext"] --> B["NonlinearStaticSolver::solve()<br/>接收目标载荷和指定位移"]
    B --> C["recordFrame()<br/>按需记录初始帧"]
    C --> D["solve()<br/>按加载比例插值载荷和指定位移"]
    D --> E["updateTrial() → assemble()<br/>试算材料状态，组装内力和切线刚度"]
    E --> F{"solve() · residualNorm<br/>残差满足容差？"}
    F -->|否| G{"solve() · maxIterations<br/>达到迭代上限？"}
    G -->|否| H["solveCholesky() 或 SparseSystemSolver::solve()<br/>解约化方程，修正位移"]
    H --> E
    G -->|是| I["elementStates.revert()<br/>回滚试算状态，增量减半"]
    I --> J{"solve() · minimumIncrement<br/>低于最小增量？"}
    J -->|否| D
    J -->|是| K["solve()<br/>保留上次收敛状态并报错"]
    F -->|是| L["elementStates.commit()<br/>提交材料状态，更新位移、力和伪时间"]
    L --> M["recordFrame()<br/>按输出频率或在步末记录"]
    M --> N{"solve() · fraction<br/>加载比例达到 1？"}
    N -->|否| D
    N -->|是| O["appendHistory()<br/>按步内时间汇入结果帧"]
```

小变形 Newton 迭代以未约束自由度上 `外力 − 内力` 的最大绝对值判断收敛。试算或解方程抛出异常时，`revert()` 回滚后直接上报。下一步沿用已收敛的位移、载荷和塑性历史。[NonlinearStaticSolver.cpp](solver/analysis/src/NonlinearStaticSolver.cpp) · [ElementStatesManager.cpp](solver/analysis/src/ElementStatesManager.cpp)

### 4.3. 显式动力分析

```mermaid
flowchart TD
    A["buildExplicitDynamicsProblem()<br/>汇总集中质量，保存单元弹性刚度"] --> B["ExplicitDynamicsSolver::solve()<br/>校验输入，初始化位移和速度"]
    B --> C["stableTimeIncrement()<br/>由刚度绝对行和与质量估算稳定上限"]
    C --> D{"solve() · stabilityLimit<br/>步长严格小于上限？"}
    D -->|否| E["solve()<br/>报告步长超限"]
    D -->|是| F["updateAccelerations(0.0) → recordFrame()<br/>计算初始加速度，按需记录初始帧"]
    F --> G["solve()<br/>更新半步速度，再推进位移"]
    G --> H["updateAccelerations(nextTime)<br/>按新时刻的净力和集中质量求加速度"]
    H --> I["solve()<br/>完成后半步速度更新"]
    I --> J["recordFrame()<br/>按采样计划或在步末记录"]
    J --> K{"solve() · duration<br/>到达分析步末？"}
    K -->|否| G
    K -->|是| L["solve()<br/>计算末态动能和应变能"]
    L --> M["appendHistory()<br/>汇入节点和材料结果帧"]
```

- **模型** 显式动力要求线弹性实体、正密度和未约束自由度上的正集中质量。指定位移全程固定，显式动力暂不支持运动耦合。
- **步长** 自动取稳定上限的 `0.9` 倍。指定或自动步长先截到分析时长，再做稳定性检查，末次积分截到步末。
- **加速度** `updateAccelerations()` 用 `evaluateSmoothStep()` 更新时变载荷，调用 `assembleInternalForces()` 累加单元内力，逐自由度计算 `a = (外力 − 内力) / 集中质量`。
- **输出** 启用输出时保留首末帧。指定 `FREQUENCY` 时按积分步数采样，否则按时间区间采样，默认 `120` 个区间。`recordFrame()` 调用 `recordMaterialState()` 按需计算应力和应变。[ExplicitDynamicsSolver.cpp](solver/analysis/src/ExplicitDynamicsSolver.cpp)

### 4.4. 线弹性模态分析

[ModalSolver.cpp](solver/analysis/src/ModalSolver.cpp) 对弹性刚度和一致质量使用相同的运动耦合投影，再消去约束自由度。质量积分采用 C3D4 解析积分、C3D8 和 C3D8R 的八点积分、C3D10 的 Keast 十五点积分。

独立模态步使用 `K + σM` 的稀疏分解。配有相同约束的线弹性静力步时，稀疏约化直接法先尝试零移位并共用 `K` 的分解。如果刚度不正定，模态步仍可用移位分解，移位矩阵不会用于静力回代。

块 Lanczos 迭代缓存 `MQ`，用质量内积做两遍重正交，每块执行一次多右端项回代。小规模投影特征问题由 Eigen 求解，返回前检查原方程残差。每阶满足 `Kφ = λMφ`、`φᵀMφ = 1`，频率为 `√λ / (2π)`。振型经耦合映射还原到全部物理节点。

含模态帧的结果使用 v3 格式，步标志位 64 表示质量归一化振型。帧按阶次存放，帧首数值为非递减的频率，允许零频和重频。常规分析步仍使用严格递增的步时间。无模态帧时沿用 v1/v2 格式。
