#pragma once

#include "DisplacementFrame.h"
#include "MeshData.h"

#include <QByteArray>
#include <QString>

class vtkUnstructuredGrid;

/// @brief 读取位移结果的结构体, 包含各帧的位移相关结果
struct DisplacementReadResult {
    std::vector<DisplacementFrame> frames;
    QString error;
    bool success() const { return !frames.empty() && error.isEmpty(); }
};

class DisplacementResultIO {
public:
    /**
     * @brief 计算指定路径文件的指纹
     * @param path 文件路径
     * @param error 错误信息
     * @return 文件指纹
     * @details 两份文件内容完全相同,即使文件名不同,指纹也相同
     */
    static QByteArray fingerprint(const QString &path, QString &error);

    static bool save(const QString &path, vtkUnstructuredGrid *grid, const QByteArray &inputHash, QString &error);
    static bool save(const QString &path, const MeshData &mesh, const linalg::VectorX &displacements, const QByteArray &inputHash,
                     QString &error);
    static bool saveHistory(const QString &path, const MeshData &mesh, const std::vector<DisplacementFrame> &frames,
                            const QByteArray &inputHash, QString &error);

    // 按当前网格的点顺序读取单帧或多帧位移。
    static DisplacementReadResult load(const QString &path, vtkUnstructuredGrid *modelGrid, const QByteArray &expectedHash);
};
