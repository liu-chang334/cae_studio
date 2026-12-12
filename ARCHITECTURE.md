# CAEStudio 项目结构
- [1. 后台求解-\>结果持久化](#1-后台求解-结果持久化)
  - [1.1. 时序图](#11-时序图)
  - [1.2. 创建后台任务核心代码](#12-创建后台任务核心代码)
- [2. 结果反序列化-\>显示云图](#2-结果反序列化-显示云图)
  - [2.1. 时序图](#21-时序图)
  - [2.2. 结果反序列化核心代码](#22-结果反序列化核心代码)
- [数据组织关系图](#数据组织关系图)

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

## 数据组织关系图

```mermaid
classDiagram
    direction LR
    MeshNode : id 节点编号
    MeshNode : coordinates 节点坐标
    MeshElement : id 单元编号
    MeshElement : nodeIds 单元连接表
    MeshData *-- "0..*" MeshNode : nodes 节点数组
    MeshData *-- "0..*" MeshElement : elements 单元数组
    MeshData *-- "1" NodeSets : nodeSets 节点集映射表
    MeshData *-- "1" ElemSets : elemSets 单元集映射表

    ElementMaterialMap : 原始单元号对应材料名称
    MaterialDatabase *-- "0..*" MaterialData : materials 材料定义
    MaterialDatabase *-- "1" ElementMaterialMap : materialNameByElementId 单元材料分配表
    AmplitudeMap *-- "0..*" SmoothStepAmplitude : 按幅值名称存储

    StaticStep : bool perturbation 是否为线性扰动分析步
    StaticStep : optional~double~ initialIncrement 初始增量步长
    StaticStep : optional~double~ minimumIncrement 最小增量步长
    StaticStep : optional~double~ maximumIncrement 最大增量步长
    ExplicitDynamicsStep : optional~double~ timeIncrement 指定时间步长
    FrequencyStep : optional~size_t~ modeCount 请求模态阶数
    class StepParameters {
        <<variant>>
    }
    StepParameters ..> StaticStep : 静力分析
    StepParameters ..> ExplicitDynamicsStep : 显式动力分析
    StepParameters ..> FrequencyStep : 模态分析

    AnalysisStep : string name 分析步名称
    AnalysisStep : double duration 分析步总时长
    AnalysisStep : +type() AnalysisType
    AnalysisStep : +isPerturbation() bool
    AnalysisStep *-- "1" StepParameters : parameters 分析参数三选一
    AnalysisStep *-- "0..*" NodalLoad : loads 节点载荷
    AnalysisStep *-- "0..*" NodalBoundary : boundaries 边界条件
    AnalysisStep *-- "1" OutputRequest : output 输出控制

    FEModel *-- "1" MeshData : mesh 网格数据
    FEModel *-- "1" MaterialDatabase : materialDatabase 材料数据库
    FEModel *-- "1" AmplitudeMap : smoothStepAmplitudes 幅值曲线映射表
    FEModel *-- "0..*" AnalysisStep : steps 分析步
    FEModel *-- "0..*" KinematicCoupling : kinematicCouplings 运动耦合约束集合
```