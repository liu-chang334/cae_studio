#include "DisplacementResultIO.h"
#include <QCryptographicHash>
#include <QFile>

QByteArray DisplacementResultIO::fingerprint(const QString &path, QString &error) {
    error.clear();
    QFile file(path);  // 创建与path关联的文件对象
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("无法读取 %1：%2").arg(path, file.errorString());
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);  // 创建哈希计算对象,使用SHA-256算法
    if (!hash.addData(&file) || file.error() != QFileDevice::NoError) {
        error = QStringLiteral("计算 %1 的指纹失败：%2").arg(path, file.errorString());
        return {};
    }
    return hash.result().toHex();
}
