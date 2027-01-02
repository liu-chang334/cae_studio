#pragma once
#include "NativeProject.h"
#include "StepAnalysis.h"
namespace cae {
struct ReportRequest {
    const FEModel &model;
    const StepResult &step;
    int frame;
    QString source, region, variable;
    const Study *study = nullptr;
    const PartMesh *grid = nullptr;
};
struct Report {
    QStringList header;
    QList<QStringList> rows;
    qint64 count = 0;
};
// Empty region selects the whole model. Empty variable exports all fields.
Report regionReport(const ReportRequest &request, const QString &csv = {});
}  // namespace cae