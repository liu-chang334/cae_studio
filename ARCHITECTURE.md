# CAEStudio 项目结构
- [1. 后台求解-\>结果持久化](#1-后台求解-结果持久化)
  - [1.1. 时序图](#11-时序图)
  - [1.2. 创建后台任务核心代码](#12-创建后台任务核心代码)
- [2. 结果反序列化-\>显示云图](#2-结果反序列化-显示云图)
  - [2.1. 时序图](#21-时序图)
  - [2.2. 结果反序列化核心代码](#22-结果反序列化核心代码)
- [3. 数据组织关系图](#3-数据组织关系图)
- [4. 求解流程](#4-求解流程)
  - [4.1. 入口与分析步分派](#41-入口与分析步分派)
  - [4.2. 静力分析](#42-静力分析)
  - [4.3. 显式动力分析](#43-显式动力分析)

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
    U->>UI: 求解<br/>调MainWindow::onSolve()
    UI-)W: 后台任务<br/>调QtConcurrent::run()
    W->>S: 调solveSteps(model, ...)
    S-->>W: 返回结果steps
    W->>IO: 调StepResultIO::save(outputPath,...)
    IO-->>W: 保存成功返回true
    W--)UI: 后台任务结束,通知界面
```

### 1.2. 创建后台任务核心代码

登记完成回调 → 提交后台任务 → 监视任务状态:
```cpp
    // 实例化监视器
    auto *watcher = new QFutureWatcher<QString>(this);
    // 登记回调,当watcher发出finished信号时,执行回调函数(lambda)
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher] {
        const auto error = watcher->result();  // 取出后台任务返回的字符串
        watcher->deleteLater();
        // 更新界面和日志
        solving_ = false;
        updateActionStates();
        if (error.isEmpty())
            appendLog(tr("分析步结果已保存到 %1").arg(resultFilePath_));
        else
            appendLog(error);
    });

    // QtConcurrent::run()创建后台任务,将lambda提交给线程池
    // setFuture()让监视器跟踪任务
    watcher->setFuture(QtConcurrent::run([model = currentModel_, outputPath = resultFilePath_, inputHash = inputFingerprint_,
                                          constraintMethod, matrixStorage, sparseMethod]() -> QString {
        try {
            const auto steps = solveSteps(model, constraintMethod, matrixStorage, sparseMethod);
            QString error;
            if (!StepResultIO::save(outputPath, model.mesh, steps, inputHash, error))
                return error;
            return {};
        } catch (const std::exception &error) {
            return QString::fromUtf8(error.what());
        }
    }));
    // 等后台lambda返回后,watcher发出finished信号
    // Qt在界面线程执行完成回调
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
    UI->>UI: 加载已保存的结果<br/>loadSavedResults()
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

## 3. 数据组织关系图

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

## 4. 求解流程

### 4.1. 入口与分析步分派

```mermaid
flowchart TD
    A["AbaqusInpReader::read()<br/>读取模型与分析步"] --> B["MainWindow::onSolve()<br/>选择求解器，核对文件指纹"]
    B --> C["QtConcurrent::run()<br/>启动后台任务"]
    C --> D{"solveSteps()<br/>分析步组合有效？"}
    D -->|否| E["MainWindow::appendLog()<br/>显示错误"]
    D -->|是| F["AnalysisProblemBuilder(model)<br/>构建单元，设置首步条件"]
    F --> G{"solveSteps() · std::get_if()<br/>当前步类型？"}
    G -->|显式动力| H["ExplicitDynamicsSolver::solve()<br/>中心差分积分"]
    G -->|静力| I{"matDatabase.hasPlasticity()<br/>材料库含塑性？"}
    I -->|否| J["LinearStaticSolver::solve()<br/>求解线弹性位移"]
    I -->|是| K["NonlinearStaticSolver::solve()<br/>增量求解静力平衡"]
    H --> L["results.push_back()<br/>汇入本步 StepResult"]
    J --> L
    K --> L
    L --> M{"solveSteps()<br/>还有可求解步？"}
    M -->|是| N["setStepConditions()<br/>更新载荷和边界条件"]
    N --> G
    M -->|否| O["StepResultIO::save()<br/>保存全部分析步结果"]
```

`solveSteps()` 跳过模态步，要求至少一个可求解步。显式动力仅支持单个可求解步，静力扰动要求材料库无塑性。单步异常会附上步名并返回界面。[MainWindow.cpp](ui/src/MainWindow.cpp) · [StepAnalysis.cpp](solver/analysis/src/StepAnalysis.cpp) · [AnalysisProblemBuilder.cpp](solver/analysis/src/AnalysisProblemBuilder.cpp)

### 4.2. 静力分析

#### 4.2.1. 线弹性静力

```mermaid
flowchart TD
    A{"solveSteps()<br/>首次装配？"} -->|是| B["buildLinearStaticSystem()<br/>装配刚度 K，按需投影耦合自由度"]
    A -->|否| C["nodalForces()、prescribedDisplacements()<br/>复用 K，更新载荷和指定位移"]
    B --> D["LinearStaticSolver::solve()<br/>校验算法与约束选项"]
    C --> D
    D --> E["collectConstraintIndices()<br/>划分自由与受约束自由度"]
    E --> F{"solve() · std::get_if()<br/>矩阵存储方式？"}
    F -->|稠密| G{"solve() · constraintMethod<br/>约束方法？"}
    G -->|约化法| H["solveDenseByReduction()<br/>消去指定位移，解约化方程"]
    G -->|乘大数法| I["solveDenseByPenalty()<br/>加入罚项，解修正方程"]
    F -->|稀疏| J["SparseFactorization::solve()<br/>按约化法或乘大数法求解"]
    H --> K["solve()<br/>按需由 Ku − F 求约束反力"]
    I --> K
    J --> K
    K --> L["expandDisplacements()、expandReactions()<br/>有耦合时恢复节点结果"]
    L --> M["updateTrial() → commit() → snapshot()<br/>按需计算应力和应变"]
    M --> N["result.frames.emplace_back()<br/>启用输出时写入一帧"]
```

稠密分支调用 `linalg::solveCholesky()`。稀疏分支用 Eigen Cholesky 或自编 PCG，刚度、约束自由度集合和求解选项一致时复用分解或预处理。反力取自原始方程。普通步记录步末时间，扰动步记录 `0`。[LinearStaticSolver.cpp](solver/analysis/src/LinearStaticSolver.cpp)

#### 4.2.2. 材料非线性静力

```mermaid
flowchart TD
    A["buildNonlinearStaticProblem()<br/>首次建立问题，跨步复用 AnalysisContext"] --> B["NonlinearStaticSolver::solve()<br/>接收目标载荷和指定位移"]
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

- **模型** 显式动力要求线弹性实体、正密度和未约束自由度上的正集中质量。指定位移全程固定，运动耦合仅支持静力分析。
- **步长** 自动取稳定上限的 `0.9` 倍。指定或自动步长先截到分析时长，再做稳定性检查，末次积分截到步末。
- **加速度** `updateAccelerations()` 用 `evaluateSmoothStep()` 更新时变载荷，调用 `assembleInternalForces()` 累加单元内力，逐自由度计算 `a = (外力 − 内力) / 集中质量`。
- **输出** 启用输出时保留首末帧。指定 `FREQUENCY` 时按积分步数采样，否则按时间区间采样，默认 `120` 个区间。`recordFrame()` 调用 `recordMaterialState()` 按需计算应力和应变。[ExplicitDynamicsSolver.cpp](solver/analysis/src/ExplicitDynamicsSolver.cpp)
