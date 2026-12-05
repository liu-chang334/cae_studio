# CAEStudio 项目结构
- [1. 后台求解-\>结果持久化(时序图)](#1-后台求解-结果持久化时序图)
  - [1.1. Qt创建后台任务](#11-qt创建后台任务)

## 1. 后台求解->结果持久化(时序图)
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
    U->>UI: 点击求解<br/>MainWindow::onSolve()
    UI-)W: 启动后台任务<br/>QtConcurrent::run()
    W->>S: 分步求解<br/>solveSteps(model, ...)
    S-->>W: 返回分析步结果steps
    W->>IO: save(outputPath, model.mesh, steps, inputHash, error)
```
### 1.1. Qt创建后台任务
登记回调->创建后台任务->跟踪回调:
```cpp
    // 实例化监视器
    auto *watcher = new QFutureWatcher<QString>(this);
    // 登记回调, 当watcher发出finished信号时, 执行回调函数(lambda)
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
    // 后台任务结束, watcher发出finished信号
    // Qt根据登记的回调函数, 执行回调
```