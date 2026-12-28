CAEStudio · Windows x64 · MKL PARDISO

请完整解压后运行，保留全部子目录。若新机缺少 Microsoft VC++ x64 运行库，
请先运行 bin\vc_redist.x64.exe，然后打开根目录的 CAEStudio.exe。
已附带 oneMKL 和 Intel OpenMP 运行库，无需另装 oneAPI。

在线性静力求解对话框中可选择“稀疏矩阵 · MKL PARDISO（并行）”。
大模型模态分析会自动选择可用的并行后端，可在求解日志中查看实际选择。

如需检查并行运行库，在解压目录的 PowerShell 中执行

(Start-Process .\CAEStudio.exe -ArgumentList '--check-pardiso' -WindowStyle Hidden -PassThru -Wait).ExitCode

返回 0 代表随包运行库已正确加载并通过计算自检。如检查失败，请确认文件解压完整，
并检查是否存在覆盖默认设置的 CAE_MKL_DIR、MKL_INTERFACE_LAYER 或 MKL_THREADING_LAYER。

Intel 组件的许可和第三方声明在 licenses\Intel 目录内。请保留这些文件。
