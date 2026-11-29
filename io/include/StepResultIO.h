#pragma once

#include "MeshData.h"
#include "StepAnalysis.h"

#include <QByteArray>
#include <QString>

class StepResultIO {
public:
    static bool save(const QString &path, const MeshData &mesh, const std::vector<StepResult> &steps,
                     const QByteArray &inputHash, QString &error);
    static std::vector<StepResult> load(const QString &path, const MeshData &mesh, const QByteArray &inputHash, QString &error);
};
