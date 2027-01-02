#pragma once
#include "Study.h"
#include <QString>

struct NativeProject {
    QString name;
    cad::Parameters part;
    cae::Study study;
    bool section = false, instance = false, step = false, meshed = false;
    QString backend = "Native CSR PCG";
    QString lastReport;
    void save(const QString &path) const;
    static NativeProject load(const QString &path);
};
