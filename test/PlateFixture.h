#pragma once
#include "PartMesh.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
inline cad::Solid plate(const char *path) {
    QFile file(QString::fromLocal8Bit(path));
    if (!file.open(QIODevice::ReadOnly))
        throw std::runtime_error("Missing plate fixture");
    auto p = QJsonDocument::fromJson(file.readAll()).object()["parts"].toArray().first().toObject();
    auto h = p["holes"].toArray().first().toArray();
    cad::Parameters a;
    a.length = p["length"].toDouble();
    a.width = p["width"].toDouble();
    a.height = p["height"].toDouble();
    a.holes.push_back({h[0].toDouble(), h[1].toDouble(), h[2].toDouble()});
    return cad::build(a);
}
inline constexpr double sizes[][2] = {{12.5, .5}, {8, .2}, {5, .08}};
