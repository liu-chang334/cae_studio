#pragma once
#include "Study.h"
#include <QJsonObject>
#include <QString>

struct NativeProject {
    QString name;
    cad::Parameters part;
    cae::Study study;
    // Each supported singleton has a fixed identity. Names are editable display labels.
    bool material = false, assigned = false;
    QString materialName = "Material-1", sectionName = "Section-1", instanceName = "Instance-1", stepName = "Static-1";
    bool section = false, instance = false, step = false, meshed = false;
    QJsonObject json() const;
    QString jobName;
    QString backend = "Native CSR PCG";
    QString lastReport;
    QJsonObject result;
    void save(const QString &path, const QJsonObject &ref = {}) const;
    static NativeProject load(const QString &path);
};
