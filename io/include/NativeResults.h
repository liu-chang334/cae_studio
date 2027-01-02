#pragma once
#include "NativeInput.h"
#include "StepResultIO.h"
namespace cae {
QByteArray inputIdentity(const FEModel &m, const QString &backend);
struct NativeRun {
    QString id;
    QByteArray input;
    quint64 revision = 0;
};
void validateNativeFields(const std::vector<StepResult> &steps, const FEModel &model);
void saveResults(const QString &path, const NativeProject &p, const PartMesh &grid, const NativeRun &run,
                 const std::vector<StepResult> &steps);
struct Recovery {
    QString status;
    NativeRun run;
    std::optional<FEModel> model;
    std::vector<StepResult> steps;
};
Recovery recoverResults(const QString &path, const NativeProject &p, const PartMesh &grid);
}  // namespace cae
