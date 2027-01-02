#include "StepManagerDialog.h"
#include "MinimalUi.h"

#include <QAbstractTableModel>
#include <QHash>
#include <QHeaderView>
#include <QPainter>
#include <QPainterPath>
#include <QStyledItemDelegate>
#include <QScreen>
#include <QShortcut>
#include <QTableWidget>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace {
QString number(double value) {
    return QString::number(value, 'g', 15);
}

QString procedure(const AnalysisStep &step, bool plastic) {
    if (step.type() == AnalysisType::Frequency)
        return QStringLiteral("频率提取 · 模态");
    if (step.type() == AnalysisType::ExplicitDynamics)
        return QStringLiteral("显式动力");
    if (step.isPerturbation())
        return QStringLiteral("静力 · 线性扰动");
    return plastic ? QStringLiteral("静力 · 材料非线性") : QStringLiteral("静力 · 线性");
}

QString durationOrModes(const AnalysisStep &step) {
    if (const auto *modal = std::get_if<FrequencyStep>(&step.parameters))
        return QStringLiteral("%1 阶").arg(modal->modeCount.value_or(0));
    return step.isPerturbation() ? QStringLiteral("—") : number(step.duration);
}

QStringList nodalFields(const ResultFields &fields) {
    QStringList names;
    if (fields.displacement)
        names << "U";
    if (fields.rotation)
        names << "UR";
    if (fields.reaction)
        names << "RF";
    if (fields.reactionMoment)
        names << "RM";
    return names;
}

QStringList elementFields(const ResultFields &fields) {
    QStringList names;
    if (fields.stress)
        names << "S";
    if (fields.strain)
        names << "E";
    return names;
}

QString schedule(const AnalysisStep &step, bool plastic) {
    const auto &out = step.output;
    if (out.frequency == 0)
        return QStringLiteral("关闭 · FREQUENCY=0");
    if (!out.fields.any())
        return QStringLiteral("无可输出的场变量");
    if (step.type() == AnalysisType::Frequency)
        return QStringLiteral("每阶振型一帧");
    if (step.type() == AnalysisType::Static && !plastic)
        return QStringLiteral("步末一帧");
    if (step.type() == AnalysisType::ExplicitDynamics && !out.frequency)
        return QStringLiteral("%1 个等分时间区间，含初始帧和末帧").arg(out.intervals.value_or(120));
    return QStringLiteral("每 %1 个增量，另保留初始帧和末帧").arg(out.frequency.value_or(1));
}

// 来源图形与解析器合并后的实际数据对应。连线仅在同一列内延伸。
enum class Origin { None, Local, Initial, Inherited, Mixed, Reset, Default };
enum RelationRole { OriginRole = Qt::UserRole + 1, LaneRole, OutgoingRole, ThroughRole };

struct Relation {
    Origin origin;
    QString hint;
    std::string source;
};

Relation conditionRelation(const AbaqusStepInfo &info, std::size_t total, bool loads) {
    const auto local = loads ? info.localLoads : info.localBoundaries;
    const auto inherited = total - local;
    if (loads ? info.replaceLoads : info.replaceBoundaries)
        return {Origin::Reset, QStringLiteral("OP=NEW · 本步重新定义 %1 条").arg(local)};
    if (!total)
        return {Origin::None, loads ? QStringLiteral("无集中荷载") : QStringLiteral("无节点约束")};
    if (!inherited)
        return {Origin::Local, QStringLiteral("本步定义 %1 条").arg(local)};
    const bool initial = info.baseStep.empty();
    const auto source = initial ? QStringLiteral("初始条件") : QString::fromStdString(info.baseStep);
    auto hint = QStringLiteral("%1 → %2 条").arg(source).arg(inherited);
    if (local)
        hint += QStringLiteral("  +  本步定义 %1 条").arg(local);
    return {local ? Origin::Mixed : (initial ? Origin::Initial : Origin::Inherited), hint, info.baseStep};
}

Relation outputRelation(const AbaqusStepInfo &info, const OutputRequest &out) {
    if (!info.inheritedOutputFrom.empty())
        return {Origin::Inherited, QString::fromStdString(info.inheritedOutputFrom), info.inheritedOutputFrom};
    if (!info.fieldCard.empty())
        return {Origin::Local, QString::fromStdString(info.fieldCard)};
    if (info.historyRequested && !out.fields.any())
        return {Origin::Reset, QStringLiteral("历史输出请求已清除场输出")};
    return {Origin::Default, QStringLiteral("默认设置")};
}

void setOrigin(QTableWidgetItem *item, const Relation &relation) {
    item->setData(OriginRole, static_cast<int>(relation.origin));
    item->setToolTip(relation.hint);
    item->setData(Qt::AccessibleDescriptionRole, relation.hint);
}

void connectSource(QTableWidget *table, int row, int column, const Relation &relation,
                   const QHash<QString, int> &rows, int lane) {
    auto *item = table->item(row, column);
    setOrigin(item, relation);
    if (!item->text().isEmpty())
        item->setToolTip(item->text() + "\n" + relation.hint);
    const int source = rows.value(QString::fromStdString(relation.source), -1);
    if (source < 0)
        return;
    item->setData(StepManagerDialog::SourceRowRole, source);
    item->setData(LaneRole, lane);
    auto *start = table->item(source, column);
    start->setData(OutgoingRole, lane);
    // 多个扰动步可以共用一个基准步。相同的线段只记录一次。
    for (int i = row - 1; i > source; --i) {
        auto *between = table->item(i, column);
        const int mask = between->data(ThroughRole).toInt();
        if (mask & lane)
            break;
        between->setData(ThroughRole, mask | lane);
    }
}

class RelationDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        const auto value = index.data(OriginRole);
        if (!value.isValid()) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        QStyleOptionViewItem style(option);
        initStyleOption(&style, index);
        const auto text = style.text;
        style.text.clear();
        style.widget->style()->drawControl(QStyle::CE_ItemViewItem, &style, painter, style.widget);

        painter->save();
        painter->setClipRect(option.rect, Qt::IntersectClip);
        painter->setRenderHint(QPainter::Antialiasing);
        painter->translate(option.rect.left(), option.rect.top() + option.rect.height() / 2.0);
        const auto origin = static_cast<Origin>(value.toInt());
        const int incoming = index.data(LaneRole).toInt();
        const int outgoing = index.data(OutgoingRole).toInt();
        const int through = index.data(ThroughRole).toInt();
        const qreal half = option.rect.height() / 2.0;
        const QColor teal("#288784"), blue("#4c78ae"), amber("#ba752e");
        const auto stroke = [&](QColor color, qreal width = 1.6) {
            painter->setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        };

        // 普通步可跨过扰动步传递输出，第二条轨道用于扰动步之间的输出。
        for (int lane : {1, 2}) {
            const qreal x = lane == 1 ? 7 : 15;
            stroke(QColor("#62a8a4"), 1.5);
            if (through & lane)
                painter->drawLine(QPointF(x, -half), QPointF(x, half));
            if (outgoing == lane) {
                QPainterPath path(QPointF(19, 5));
                path.cubicTo(16, 8, x, 6, x, 12);
                path.lineTo(x, half);
                painter->drawPath(path);
            }
            if (incoming == lane) {
                QPainterPath path(QPointF(x, -half));
                path.lineTo(x, -5);
                path.quadTo(x, 0, x + 5, 0);
                path.lineTo(23, 0);
                painter->drawPath(path);
            }
        }

        if (origin == Origin::Local) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(blue);
            painter->drawEllipse(QPointF(22, 0), 3.6, 3.6);
        } else if (origin == Origin::Initial || (origin == Origin::Mixed && !incoming)) {
            stroke(teal);
            painter->drawPolygon(QPolygonF{{22, -5}, {27, 0}, {22, 5}, {17, 0}});
        } else if (origin == Origin::Inherited || origin == Origin::Mixed) {
            stroke(teal, 1.8);
            if (!incoming) {
                QPainterPath path(QPointF(12, -8));
                path.quadTo(12, 0, 17, 0);
                path.lineTo(23, 0);
                painter->drawPath(path);
            }
            painter->drawPolyline(QPolygonF{{20, -3.5}, {24, 0}, {20, 3.5}});
        } else if (origin == Origin::Reset) {
            stroke(amber);
            painter->drawArc(QRectF(16.5, -5.5, 11, 11), 195 * 16, 302 * 16);
            painter->drawPolyline(QPolygonF{{17.5, -7.5}, {17.5, -3}, {22, -3}});
        } else if (origin == Origin::Default) {
            stroke(QColor("#8699aa"));
            painter->drawEllipse(QPointF(22, 0), 3.6, 3.6);
        }
        if (origin == Origin::Mixed) {
            stroke(blue);
            painter->drawLine(25, -6, 31, -6);
            painter->drawLine(28, -9, 28, -3);
        }
        const int width = option.rect.width() - 45;
        if (width > 0 && !text.isEmpty()) {
            painter->setFont(style.font);
            painter->setPen(style.palette.color(style.state & QStyle::State_Selected ? QPalette::HighlightedText : QPalette::Text));
            painter->drawText(QRectF(39, -half, width, 2 * half), Qt::AlignVCenter | Qt::AlignLeft,
                              style.fontMetrics.elidedText(text, Qt::ElideRight, width));
        }
        painter->restore();
    }
};

void configureTable(QTableView *table) {
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(true);
    table->setWordWrap(false);
    table->setShowGrid(false);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(28);
    table->horizontalHeader()->setHighlightSections(false);
    table->horizontalHeader()->setMinimumSectionSize(36);
    table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
}

void addRow(QTableWidget *table, const QStringList &cells) {
    const int row = table->rowCount();
    table->insertRow(row);
    for (int col = 0; col < cells.size(); ++col) {
        auto *item = new QTableWidgetItem(cells[col]);
        item->setToolTip(cells[col]);
        table->setItem(row, col, item);
    }
}

QTableWidget *propertyTable() {
    auto *table = new QTableWidget(0, 2);
    configureTable(table);
    table->horizontalHeader()->hide();
    table->setColumnWidth(0, 188);
    table->horizontalHeader()->setStretchLastSection(true);
    return table;
}
}  // namespace

// 大量逐节点荷载只在可见行格式化，切换分析步时不复制条件数组。
class ConditionTableModel : public QAbstractTableModel {
public:
    ConditionTableModel(const FEModel &model, bool loads, QObject *parent)
        : QAbstractTableModel(parent), model_(model), loads_(loads) {}

    void setStep(const AnalysisStep &step, const AbaqusStepInfo &info) {
        beginResetModel();
        step_ = &step;
        info_ = &info;
        endResetModel();
    }

    int rowCount(const QModelIndex &parent = {}) const override {
        if (parent.isValid() || !step_)
            return 0;
        return static_cast<int>(loads_ ? step_->loads.size() + step_->pressures.size() : step_->boundaries.size() + model_.kinematicCouplings.size());
    }

    int columnCount(const QModelIndex &parent = {}) const override {
        return parent.isValid() ? 0 : 6;
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role) const override {
        if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
            return {};
        static const QStringList loads = {"作用对象", "节点数", "方向", "参考值", "幅值曲线", "来源"};
        static const QStringList boundaries = {"作用对象", "节点数", "自由度", "指定位移 / 转角", "类型", "来源"};
        return (loads_ ? loads : boundaries).value(section);
    }

    QVariant data(const QModelIndex &index, int role) const override {
        if (!index.isValid())
            return {};
        const auto row = static_cast<std::size_t>(index.row());
        const int col = index.column();
        if (col == 5) {
            const bool coupling = !loads_ && row >= step_->boundaries.size();
            const bool local = loads_ ? (row >= step_->loads.size() || row + step_->pressures.size() < info_->localLoads)
                                      : row < info_->localBoundaries;
            if (role == OriginRole) {
                if (coupling)
                    return static_cast<int>(Origin::Default);
                if (local)
                    return static_cast<int>((loads_ ? info_->replaceLoads : info_->replaceBoundaries)
                                                ? Origin::Reset : Origin::Local);
                return static_cast<int>(info_->baseStep.empty() ? Origin::Initial : Origin::Inherited);
            }
            if (role == Qt::ToolTipRole || role == Qt::AccessibleDescriptionRole) {
                if (coupling)
                    return tr("模型定义");
                if (local)
                    return tr("本步定义");
                return info_->baseStep.empty() ? tr("初始条件") : QString::fromStdString(info_->baseStep);
            }
            return {};
        }
        if (role != Qt::DisplayRole && role != Qt::ToolTipRole)
            return {};
        if (!loads_ && row >= step_->boundaries.size()) {
            const auto &coupling = model_.kinematicCouplings[row - step_->boundaries.size()];
            return QStringList{QString::fromStdString(coupling.name), QString::number(coupling.surfaceNodes.size()),
                               "1–6", tr("参考点 %1").arg(coupling.referenceNode), tr("运动耦合")}.at(col);
        }
        if (loads_ && row >= step_->loads.size()) {
            const auto &pressure = step_->pressures[row - step_->loads.size()];
            return QStringList{QString::fromStdString(pressure.surface),
                               tr("%1 个面").arg(model_.surfaces.at(pressure.surface).size()),
                               tr("压力 · 向内为正"), number(pressure.value), tr("恒定")}.at(col);
        }
        const auto &target = loads_ ? step_->loads[row].target : step_->boundaries[row].target;
        const int dof = loads_ ? step_->loads[row].degreeOfFreedom : step_->boundaries[row].degreeOfFreedom;
        if (col == 0) {
            if (const auto *id = std::get_if<MeshId>(&target))
                return tr("节点 %1").arg(*id);
            return tr("节点集 %1").arg(QString::fromStdString(std::get<std::string>(target)));
        }
        if (col == 1) {
            if (const auto *name = std::get_if<std::string>(&target))
                return QString::number(model_.mesh.nodeSets.at(*name).size());
            return QStringLiteral("1");
        }
        if (col == 2) {
            static const QStringList force = {"F1 · X", "F2 · Y", "F3 · Z", "M1 · X", "M2 · Y", "M3 · Z"};
            static const QStringList displacement = {"U1", "U2", "U3", "UR1", "UR2", "UR3"};
            return (loads_ ? force : displacement).value(dof - 1);
        }
        if (col == 3)
            return number(loads_ ? step_->loads[row].magnitude : step_->boundaries[row].displacement);
        if (col == 4) {
            if (!loads_)
                return dof <= 3 ? tr("位移") : tr("转角");
            const auto &name = step_->loads[row].amplitudeName;
            if (name.empty())
                return QStringLiteral("—");
            if (role == Qt::ToolTipRole) {
                QStringList points{tr("Smooth Step · 时间 / 幅值")};
                for (const auto &point : model_.amplitudes.at(name))
                    points << number(point.time) + " / " + number(point.value);
                return points.join('\n');
            }
            return QString::fromStdString(name);
        }
        return {};
    }

private:
    const FEModel &model_;
    bool loads_;
    const AnalysisStep *step_ = nullptr;
    const AbaqusStepInfo *info_ = nullptr;
};

StepManagerDialog::StepManagerDialog(const FEModel &model, const std::vector<AbaqusStepInfo> &info,
                                     int currentStep, QWidget *parent)
    : QDialog(parent), model_(model), info_(info) {
    setWindowTitle(tr("分析步管理器"));
    setWindowIcon(loadUiIcon(":/icons/analysis-steps.svg"));
    setStyleSheet(QStringLiteral(R"(
        QDialog { background: white; }
        QTableView { background: white; alternate-background-color: #f5f9fa;
            color: #304f5d; border: none; selection-background-color: #d6edee; selection-color: #174f58; }
        QTableView::item { padding: 0 7px; border: none; }
        QTableView::item:selected { background: #d6edee; color: #174f58; }
        QTableView::item:hover:!selected { background: #eaf4f5; }
        QHeaderView::section { background: #e8f0f3; color: #506d7b; border: none;
            padding: 6px 8px; font-weight: 600; }
        QTabWidget::pane { border: none; }
        QTabBar::tab { color: #526e7b; padding: 8px 14px; border-bottom: 2px solid transparent; }
        QTabBar::tab:selected { color: #226c72; border-bottom-color: #388c91; font-weight: 600; }
        QTabBar::tab:hover { background: #e8f2f4; }
    )"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *steps = new QTableWidget(0, 7, this);
    steps->ensurePolished();
    steps->setMinimumHeight(48);
    steps->setObjectName("stepList");
    steps->setAccessibleName(tr("分析步顺序"));
    configureTable(steps);
    steps->setHorizontalHeaderLabels({tr("序号"), tr("名称"), tr("分析类型"), tr("时长 / 阶数"), tr("荷载"), tr("约束"), tr("场输出")});
    steps->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    steps->setColumnWidth(0, 52);
    steps->setColumnWidth(2, 145);
    steps->setColumnWidth(3, 106);
    steps->setColumnWidth(4, 83);
    steps->setColumnWidth(5, 83);
    steps->setColumnWidth(6, 190);
    for (int col : {4, 5, 6})
        steps->setItemDelegateForColumn(col, new RelationDelegate(steps));
    steps->horizontalHeader()->setStretchLastSection(true);
    const bool plastic = model.matDatabase.hasPlasticity();
    QHash<QString, int> rows;
    for (const auto &step : model.steps) {
        const int row = steps->rowCount();
        const auto &source = info[row];
        const auto &out = step.output;
        const auto fields = nodalFields(out.fields) + elementFields(out.fields);
        addRow(steps, {QString::number(steps->rowCount() + 1), QString::fromStdString(step.name),
                       procedure(step, plastic), durationOrModes(step), QString::number(step.loads.size() + step.pressures.size()),
                       QString::number(step.boundaries.size() + model.kinematicCouplings.size()),
                       out.frequency == 0 || fields.isEmpty() ? tr("关闭") : fields.join(", ")});
        connectSource(steps, row, 4, conditionRelation(source, step.loads.size() + step.pressures.size(), true), rows, 1);
        auto boundaries = conditionRelation(source, step.boundaries.size(), false);
        if (!model.kinematicCouplings.empty()) {
            if (boundaries.origin == Origin::None)
                boundaries.origin = Origin::Default;
            boundaries.hint += tr("\n模型定义的运动耦合 %1 组").arg(model.kinematicCouplings.size());
        }
        connectSource(steps, row, 5, boundaries, rows, 1);
        connectSource(steps, row, 6, outputRelation(source, out), rows, step.isPerturbation() ? 2 : 1);
        rows.insert(QString::fromStdString(step.name), row);
    }
    steps->resizeColumnToContents(1);
    steps->setColumnWidth(1, std::clamp(steps->columnWidth(1) + 24, 142, 320));
    steps->viewport()->setCursor(Qt::PointingHandCursor);
    layout->addWidget(steps);
    const int width = steps->horizontalHeader()->length() + 20;
    const int height = steps->horizontalHeader()->sizeHint().height() +
                       steps->verticalHeader()->defaultSectionSize() * std::min(steps->rowCount(), 12);
    const auto available = screen()->availableGeometry().size() - QSize(48, 90);
    resize(QSize(width, height + (width > available.width() ? 20 : 0)).boundedTo(available));

    details_ = new QDialog(this);
    details_->setObjectName("stepDetails");
    details_->setWindowIcon(windowIcon());
    auto *detailLayout = new QVBoxLayout(details_);
    detailLayout->setContentsMargins(0, 0, 0, 0);
    tabs_ = new QTabWidget;
    detailLayout->addWidget(tabs_);
    settings_ = propertyTable();
    output_ = propertyTable();
    output_->setItemDelegateForColumn(1, new RelationDelegate(output_));
    tabs_->addTab(settings_, tr("分析参数"));
    tabs_->addTab(output_, tr("输出"));
    const auto conditionPage = [&](bool loads) {
        auto *view = new QTableView;
        auto *data = new ConditionTableModel(model, loads, view);
        view->setModel(data);
        view->setItemDelegateForColumn(5, new RelationDelegate(view));
        configureTable(view);
        view->setObjectName(loads ? "loadTable" : "boundaryTable");
        view->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        view->setColumnWidth(0, 185);
        view->setColumnWidth(1, 75);
        view->setColumnWidth(2, 82);
        view->setColumnWidth(3, 165);
        view->setColumnWidth(4, 160);
        view->setColumnWidth(5, 135);
        view->horizontalHeader()->setStretchLastSection(true);
        tabs_->addTab(view, QString{});
        return data;
    };
    loads_ = conditionPage(true);
    boundaries_ = conditionPage(false);
    details_->resize(QSize(840, 305).boundedTo(available));

    connect(steps, &QTableWidget::currentCellChanged, this, [this](int row, int, int previous, int) {
        if (row >= 0 && row != previous) {
            showStep(row);
            emit stepSelected(row);
        }
    });
    const auto openDetails = [this, steps] {
        if (steps->currentRow() >= 0)
            details_->open();
    };
    connect(steps, &QTableWidget::cellClicked, this, openDetails);
    new QShortcut(QKeySequence(Qt::Key_Return), this, openDetails);
    new QShortcut(QKeySequence(Qt::Key_Enter), this, openDetails);
    steps->setCurrentCell(std::max(currentStep, 0), 0);
}

void StepManagerDialog::showStep(int index) {
    const auto &step = model_.steps[index];
    const auto &info = info_[index];
    const bool plastic = model_.matDatabase.hasPlasticity();
    settings_->setRowCount(0);
    details_->setWindowTitle(QString::fromStdString(step.name));
    addRow(settings_, {tr("分析类型"), procedure(step, plastic)});
    addRow(settings_, {tr("几何非线性"), tr("关闭 · 当前求解器按小变形处理")});
    if (const auto *stat = std::get_if<StaticStep>(&step.parameters)) {
        if (stat->perturbation) {
            addRow(settings_, {tr("求解方式"), tr("线性扰动 · 不推进时间，荷载在本步单独定义")});
        } else {
            addRow(settings_, {tr("步时长"), number(step.duration)});
            addRow(settings_, {tr("求解方式"), plastic ? tr("Newton 迭代 · 约化法 · 不收敛时减小增量")
                                                       : tr("线性静力 · 一次求解，不按增量分步")});
            const auto increment = [](const std::optional<double> &value) {
                return value ? number(*value) : tr("未指定");
            };
            addRow(settings_, {tr("INP 初始 / 最小 / 最大增量"),
                               QStringList{increment(stat->initialIncrement), increment(stat->minimumIncrement),
                                           increment(stat->maximumIncrement)}.join("  /  ")});
        }
    } else if (const auto *dynamic = std::get_if<ExplicitDynamicsStep>(&step.parameters)) {
        addRow(settings_, {tr("时间积分"), tr("显式中心差分法")});
        addRow(settings_, {tr("步时长"), number(step.duration)});
        addRow(settings_, {tr("时间增量"), dynamic->timeIncrement ? tr("指定值 %1").arg(number(*dynamic->timeIncrement))
                                                                : tr("自动 · 稳定时间增量的 90%")});
    } else {
        addRow(settings_, {tr("求解方式"), tr("Lanczos · 质量归一化")});
        addRow(settings_, {tr("提取阶数"), durationOrModes(step)});
        addRow(settings_, {tr("基准状态"), tr("初始弹性刚度，不含预应力效应")});
    }
    if (info.line)
        addRow(settings_, {tr("INP 第 %1 行").arg(info.line), QString::fromStdString(info.stepCard)});
    else
        addRow(settings_, {tr("来源"), tr("未定义 *STEP，自动生成静力步")});
    settings_->scrollToTop();

    const auto &out = step.output;
    output_->setRowCount(0);
    addRow(output_, {tr("场输出来源"), QString::fromStdString(info.fieldCard)});
    setOrigin(output_->item(0, 1), outputRelation(info, out));
    addRow(output_, {tr("实际保存频率"), schedule(step, plastic)});
    addRow(output_, {tr("输出区域"), tr("全模型")});
    const auto nodes = nodalFields(out.fields);
    const auto elements = elementFields(out.fields);
    addRow(output_, {tr("请求的节点变量"), nodes.isEmpty() ? tr("无") : nodes.join(", ")});
    addRow(output_, {tr("单元变量 · 积分点"), elements.isEmpty() ? tr("无") : elements.join(", ")});
    output_->item(3, 1)->setToolTip(tr("U 位移 / 振型，UR 转角，RF 反力，RM 反力矩"));
    output_->item(4, 1)->setToolTip(tr("S 应力，E 应变"));
    addRow(output_, {tr("历史输出"), info.historyRequested ? tr("已请求，当前求解器不支持，已跳过") : tr("本步未请求")});
    output_->scrollToTop();

    loads_->setStep(step, info);
    boundaries_->setStep(step, info);
    tabs_->setTabText(2, tr("荷载 (%1)").arg(loads_->rowCount()));
    tabs_->setTabText(3, tr("边界与耦合 (%1)").arg(boundaries_->rowCount()));
    tabs_->setTabToolTip(2, tr("参考值按单个节点列出。悬停在曲线名上查看时间和幅值。"));
    tabs_->setTabToolTip(3, tr("仅运动耦合参考点的转角约束参与计算。扰动步继承约束的增量为零。"));
}
