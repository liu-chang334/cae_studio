#pragma once
#include "NativeProject.h"
namespace cae {
struct NativeInput {
    QList<QPair<QString, QString>> issues;
    std::optional<FEModel> model;
    size_t prescribed = 0, faces = 0;
    QString description() const;
};
NativeInput prepareInput(const NativeProject &p, const cad::Parameters *part, const PartMesh *grid, bool requireBackend = true);
}  // namespace cae