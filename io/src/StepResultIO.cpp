#include "StepResultIO.h"

#include <QDataStream>
#include <QFile>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
constexpr char MagicV1[] = "CAEStudio fields v1\n";
constexpr char MagicV2[] = "CAEStudio fields v2\n";
constexpr int HashSize = 64;
constexpr int MaximumStepNameSize = 4096;

quint8 encode(const ResultFields &fields) {
    return static_cast<quint8>((fields.displacement ? 1 : 0) | (fields.reaction ? 2 : 0) | (fields.strain ? 4 : 0) |
                               (fields.stress ? 8 : 0) | (fields.rotation ? 16 : 0) | (fields.reactionMoment ? 32 : 0));
}

ResultFields decode(quint8 flags) {
    return {(flags & 1) != 0, (flags & 2) != 0, (flags & 4) != 0, (flags & 8) != 0, (flags & 16) != 0, (flags & 32) != 0};
}

// 字段顺序固定为U,RF,UR,RM,节点E/S,积分点E/S, 只传输标记为存在的分量
template <typename Frame, typename Vector, typename Components, typename Points>
void transferFields(Frame &frame, const ResultFields &fields, Vector vector, Components components, Points elementPoints) {
    if (fields.displacement)
        vector(frame.nodal.displacements);
    if (fields.reaction)
        vector(frame.nodal.reactions);
    if (fields.rotation)
        vector(frame.nodal.rotations);
    if (fields.reactionMoment)
        vector(frame.nodal.reactionMoments);
    if (!fields.material())
        return;
    for (auto &node : frame.material.nodes) {
        if (fields.strain)
            components(node.data(), 6, true);
        if (fields.stress)
            components(node.data() + 6, 6, true);
    }
    for (auto &element : frame.material.integrationPoints) {
        elementPoints(element);
        for (auto &point : element) {
            if (fields.strain)
                components(point.strain.data(), 6, false);
            if (fields.stress)
                components(point.stress.data(), 6, false);
        }
    }
}

bool validValue(double value, bool allowNaN) { return std::isfinite(value) || (allowNaN && std::isnan(value)); }
}  // namespace

bool StepResultIO::save(const QString &path, const MeshData &mesh, const std::vector<StepResult> &steps, const QByteArray &inputHash,
                        QString &error) {
    error.clear();
    if (inputHash.size() != HashSize || steps.empty() || steps.size() > std::numeric_limits<quint32>::max()) {
        error = QStringLiteral("缺少有效的 INP 指纹或分析步");
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = file.errorString();
        return false;
    }
    QDataStream out(&file);
    out.setVersion(QDataStream::Qt_6_0);
    const bool hasRotationalResults = std::any_of(
        steps.begin(), steps.end(), [](const StepResult &step) { return step.fields.rotation || step.fields.reactionMoment; });
    out.writeRawData(hasRotationalResults ? MagicV2 : MagicV1, sizeof(MagicV1) - 1);
    out.writeRawData(inputHash.constData(), HashSize);
    out << quint64(mesh.nodes.size()) << quint64(mesh.elements.size()) << quint32(steps.size());
    const auto invalid = [&] {
        error = QStringLiteral("分析步结果的时间、尺寸或数值无效");
        return false;
    };
    const auto components = [&](const double *values, std::size_t count, bool allowNaN) {
        for (std::size_t i = 0; i < count; ++i) {
            if (!validValue(values[i], allowNaN))
                out.setStatus(QDataStream::WriteFailed);
            out << values[i];
        }
    };
    for (const auto &step : steps) {
        const bool hasFrames = !step.frames.empty();
        if (step.name.empty() || step.name.size() > MaximumStepNameSize || step.frames.size() > std::numeric_limits<quint32>::max() ||
            hasFrames != step.fields.any())
            return invalid();
        out << quint16(step.name.size());
        out.writeRawData(step.name.data(), static_cast<int>(step.name.size()));
        out << encode(step.fields) << quint32(step.frames.size());
        double previous = -1.0;
        for (const auto &frame : step.frames) {
            const auto time = frame.nodal.time;
            if (!std::isfinite(time) || time < 0.0 || time <= previous ||
                (step.fields.material() && (frame.material.time != time || frame.material.nodes.size() != mesh.nodes.size() ||
                                            frame.material.integrationPoints.size() != mesh.elements.size())))
                return invalid();
            previous = time;
            out << time;
            transferFields(
                frame, step.fields,
                [&](const auto &values) {
                    if (values.size() != 3 * mesh.nodes.size())
                        out.setStatus(QDataStream::WriteFailed);
                    else
                        components(values.data(), values.size(), false);
                },
                components,
                [&](const auto &points) {
                    if (points.empty() || points.size() > std::numeric_limits<quint16>::max())
                        out.setStatus(QDataStream::WriteFailed);
                    else
                        out << quint16(points.size());
                });
        }
    }
    if (out.status() != QDataStream::Ok || !file.commit()) {
        error = QStringLiteral("无法保存分析步结果：%1").arg(file.errorString());
        return false;
    }
    return true;
}

std::vector<StepResult> StepResultIO::load(const QString &path, const MeshData &mesh, const QByteArray &inputHash, QString &error) {
    error.clear();
    QFile file(path);  // 创建文件对象, 关联路径
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return {};
    }
    const auto magic = file.read(sizeof(MagicV1) - 1);
    if ((magic != MagicV1 && magic != MagicV2) || inputHash.size() != HashSize || file.read(HashSize) != inputHash) {
        error = QStringLiteral("分析步结果版本不兼容或与当前 INP 不匹配，请重新求解");
        return {};
    }
    QDataStream in(&file);  // 创建二进制数据流对象
    in.setVersion(QDataStream::Qt_6_0);
    const auto invalid = [&]() -> std::vector<StepResult> {
        error = QStringLiteral("分析步结果不完整或与网格尺寸不一致");
        return {};
    };
    quint64 nodes{}, elements{};  // 节点总数,单元总数
    quint32 count{};  // 分析步总数
    in >> nodes >> elements >> count;  // 依次读取节点总数,单元总数,分析步总数
    if (in.status() != QDataStream::Ok || nodes != mesh.nodes.size() || elements != mesh.elements.size() || count == 0 ||
        count > static_cast<quint64>(file.bytesAvailable()) / 8)
        return invalid();

    /// 定义lambda: 读取指定数量的double值,并写入指定数组
    const auto components = [&in](double *values, std::size_t size, bool allowNaN) {
        for (std::size_t i = 0; i < size && in.status() == QDataStream::Ok; ++i) {
            in >> values[i];  // 每轮读一个数
            if (!validValue(values[i], allowNaN))
                in.setStatus(QDataStream::ReadCorruptData);
        }
    };

    std::vector<StepResult> results;  // 创建结果空数组
    for (quint32 stepIndex = 0; stepIndex < count; ++stepIndex) {  // 遍历每个分析步
        quint16 nameSize{};
        in >> nameSize;  // 分析步名称字节长度
        if (nameSize == 0 || nameSize > MaximumStepNameSize)
            return invalid();
        auto name = file.read(nameSize);  // 分析步名称
        quint8 flags{};  // 分析步字段位掩码
        quint32 frames{};  // 分析步帧数
        in >> flags >> frames;
        if (name.size() != nameSize || flags > (magic == MagicV2 ? 63 : 15) || (frames == 0) != (flags == 0) ||
            in.status() != QDataStream::Ok)
            return invalid();
        auto &step = results.emplace_back();  // 新建分析步容器,添加到尾部
        step.name = name.toStdString();  // 写入分析步名称
        step.fields = decode(flags);  // 字段位解码
        const auto &fields = step.fields;
        const quint64 vectorSize = nodes * 3;  // 位移,反力相关各物理量的分量数
        const quint64 materialComponents = 6 * (fields.strain + fields.stress);  // 应力,应变相关分量总数
        const auto nodalFields =
            fields.displacement + fields.reaction + fields.rotation + fields.reactionMoment;  // 位移,反力相关物理量启用数量
        const quint64 minimumFrameBytes =
            sizeof(double) * (1 + vectorSize * nodalFields + nodes * materialComponents) +
            (fields.material() ? elements * (sizeof(quint16) + materialComponents * sizeof(double)) : 0);  // 保存单帧结果所需总字节数
        if (frames > static_cast<quint64>(file.bytesAvailable()) / minimumFrameBytes)
            return invalid();

        double previous = -1.0;
        for (quint32 frameIndex = 0; frameIndex < frames; ++frameIndex) {  // 遍历所有帧
            auto &frame = step.frames.emplace_back();  // 新建帧,添加到尾部
            in >> frame.nodal.time;  // 读取当前帧的时间
            if (in.status() != QDataStream::Ok || !std::isfinite(frame.nodal.time) || frame.nodal.time < 0.0 ||
                frame.nodal.time <= previous)
                return invalid();
            previous = frame.nodal.time;  // 把当前帧时间记到previous
            if (fields.material()) {  // 如果启用应力应变,初始化相关数组
                frame.material.time = frame.nodal.time;
                frame.material.nodes.resize(mesh.nodes.size());
                frame.material.integrationPoints.resize(mesh.elements.size());
            }
            transferFields(
                frame,  // 当前待填充结果帧
                fields,  // 当前分析步启用的字段
                [&](auto &values) {
                    values.resize(static_cast<std::size_t>(vectorSize));
                    components(values.data(), values.size(), false);
                },  // 位移,反力相关物理量
                components,  // 供内部调用
                [&](auto &elementPoints) {
                    quint16 size{};
                    in >> size;  // 读取积分点数量
                    if (!size || size > static_cast<quint64>(file.bytesAvailable()) / (materialComponents * sizeof(double)))
                        in.setStatus(QDataStream::ReadCorruptData);
                    else
                        elementPoints.resize(size);
                });  // 积分点向量字段
            if (in.status() != QDataStream::Ok)
                return invalid();
        }
    }
    if (!in.atEnd() || file.error() != QFileDevice::NoError)
        return invalid();
    return results;
}
