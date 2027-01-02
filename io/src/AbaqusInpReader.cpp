#include "AbaqusInpReader.h"
#include "Pressure.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <vector>

enum Section {
    None,  // 跳过数据行
    Node,  // *NODE节点编号和坐标
    Element,  // *ELEMENT单元编号和节点连接表
    NodeSet,  // *NSET节点集成员编号
    Load,  // 旧版*LOAD，以节点集名称指定集中载荷目标
    ConcentratedLoad,  // *CLOAD，以节点编号或节点集名称指定集中载荷目标
    Boundary,  // *BOUNDARY约束数据
    Elastic,  // *ELASTIC弹性模量和泊松比
    Plastic,  // *PLASTIC塑性材料
    Density,  // *DENSITY材料密度
    ExplicitTime,  // *DYNAMIC, EXPLICIT总时间和可选固定时间步长
    StaticTime,
    FrequencyData,
    SmoothAmplitude,  // SMOOTH STEP幅值的时间和值对
    NodeOutput,
    ElementOutput,
    NodeSurface,
    ElementSurface,
    SurfacePressure,
    Kinematic,
};

enum class StepState {
    ModelData,  // 尚未读到*STEP, 正在读取模型数据
    NeedsProcedure,  // 已读到*STEP, 等待分析过程卡片
    InStep,  // 已读到分析过程卡片, 正在读取分析步内容
    Ended,  // 已读到*END STEP, 分析步结束
};

struct SectionAssignment {
    std::string setName;
    std::string materialName;
    std::size_t lineNumber;
};

struct BoundaryRow {
    std::vector<std::string> fields;
    std::size_t lineNumber;
    std::optional<std::size_t> step;
};

struct CouplingDefinition {
    std::string name;
    NodeTarget reference;
    std::string surface;
    std::size_t line;
};

struct StepKeywords {
    std::optional<bool> replaceLoads;
    std::optional<bool> replaceBoundaries;
    bool fieldOutput = false;
    bool clearsFieldOutput = false;
    bool hasTimeData = false;
};

std::string trim(const std::string &text) {
    const char *whitespace = " \t\r\n";
    const std::size_t first = text.find_first_not_of(whitespace);
    if (first == std::string::npos)
        return {};
    const std::size_t last = text.find_last_not_of(whitespace);
    return text.substr(first, last - first + 1);
}

std::string toUpperAscii(std::string text) {
    for (char &ch : text) {
        if (ch >= 'a' && ch <= 'z')
            ch = static_cast<char>(ch - 'a' + 'A');
    }
    return text;
}

std::vector<std::string> splitComma(const std::string &line) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t comma = line.find(',', start);
        if (comma == std::string::npos) {
            fields.push_back(trim(line.substr(start)));
            return fields;
        }
        fields.push_back(trim(line.substr(start, comma - start)));
        start = comma + 1;
    }
}

/// @brief 从 INP 卡片的字段中查找指定参数, 返回它在 = 右边的值
std::string keywordValue(const std::vector<std::string> &fields, const std::string &name) {
    for (std::size_t i = 1; i < fields.size(); ++i) {
        const std::size_t equal = fields[i].find('=');
        if (equal == std::string::npos)
            continue;
        const std::string key = toUpperAscii(trim(fields[i].substr(0, equal)));
        if (key == name)
            return trim(fields[i].substr(equal + 1));
    }
    return {};
}

bool hasKeywordFlag(const std::vector<std::string> &fields, const std::string &flag) {
    for (std::size_t i = 1; i < fields.size(); ++i) {
        if (toUpperAscii(fields[i]) == flag)
            return true;
    }
    return false;
}

bool parseId(const std::string &field, MeshId &value) {
    std::istringstream stream(field);
    stream.imbue(std::locale::classic());
    return (stream >> value) && stream.eof();
}

bool parseDouble(const std::string &field, double &value) {
    std::istringstream stream(field);
    stream.imbue(std::locale::classic());
    return (stream >> value) && stream.eof() && std::isfinite(value);
}

bool parseDof(const std::string &field, int &dof, int maximum = 3) {
    MeshId value{};
    if (!parseId(field, value) || value < 1 || value > maximum)
        return false;
    dof = static_cast<int>(value);
    return true;
}

NodeTarget parseNodeTarget(const std::string &field) {
    MeshId nodeId{};
    if (parseId(field, nodeId))
        return nodeId;
    return field;
}

bool appendBoundary(const std::vector<std::string> &fields, bool legacyFormat, std::vector<NodalBoundary> &boundaries,
                    bool &hasRotations) {
    int firstDof{};
    if (fields.size() < 2 || fields.size() > 4 || fields[0].empty() || !parseDof(fields[1], firstDof, NodalBoundary::dofCount))
        return false;

    double displacement = 0.0;
    if (legacyFormat && firstDof <= NodalBoundary::translationDofCount &&
        (fields.size() == 3 || (fields.size() == 4 && fields[3].empty()))) {
        if (!parseDouble(fields[2], displacement))
            return false;
        boundaries.push_back({fields[0], firstDof, displacement});
        return true;
    }

    int lastDof = firstDof;
    if (fields.size() >= 3 && !fields[2].empty() && (!parseDof(fields[2], lastDof, NodalBoundary::dofCount) || lastDof < firstDof))
        return false;
    if (fields.size() == 4 && !fields[3].empty() && !parseDouble(fields[3], displacement))
        return false;

    const auto target = parseNodeTarget(fields[0]);
    hasRotations = lastDof > NodalBoundary::translationDofCount;
    for (int dof = firstDof; dof <= lastDof; ++dof)
        boundaries.push_back({target, dof, displacement});
    return true;
}

std::string lineMessage(std::size_t lineNumber, const std::string &message) {
    return "第 " + std::to_string(lineNumber) + " 行：" + message;
}

bool readOperation(const std::vector<std::string> &fields, std::optional<bool> &previous) {
    const auto op = toUpperAscii(keywordValue(fields, "OP"));
    const bool replace = op == "NEW";
    if ((!op.empty() && !replace && op != "MOD") || (previous && *previous != replace))
        return false;
    previous = replace;
    return true;
}

template <typename Condition>
void inheritConditions(std::vector<Condition> &current, const std::vector<Condition> &previous, bool replace) {
    if (replace)
        return;
    std::map<NodeTarget, std::unordered_set<int>> redefined;
    for (const auto &condition : current)
        redefined[condition.target].insert(condition.degreeOfFreedom);
    for (const auto &condition : previous) {
        const auto target = redefined.find(condition.target);
        if (target == redefined.end() || target->second.count(condition.degreeOfFreedom) == 0)
            current.push_back(condition);
    }
}

AbaqusReadResult AbaqusInpReader::read(const std::filesystem::path &path, AbaqusReadMode mode) const {
    AbaqusReadResult result;
    auto &model = result.model;
    auto &materials = model.matDatabase.materials;
    auto &nodeSets = model.mesh.nodeSets;
    auto &elemSets = model.mesh.elemSets;
    std::ifstream input(path);
    if (!input) {
        result.error = "无法打开文件: " + path.u8string();
        return result;
    }
    Section section = Section::None;
    ElementSectionInfo currentElement;
    std::string currentNodeSetName;
    std::string currentElementSet;
    std::string currentLoadAmplitude;
    SmoothStepAmplitude *currentAmplitude = nullptr;
    std::vector<SectionAssignment> sectionAssignments;
    std::vector<BoundaryRow> boundaryRows;
    std::unordered_map<std::string, std::vector<NodeTarget>> nodeSurfaces;
    std::string currentSurface;
    std::size_t pressureLine = 0, emptyPressure = 0;
    std::map<std::pair<MeshId,int>, std::size_t> faceLines;
    std::vector<CouplingDefinition> couplingDefinitions;
    std::optional<CouplingDefinition> pendingCoupling;
    std::unordered_map<std::string, std::string> nodeSetNames;
    StepState stepState = StepState::ModelData;
    AnalysisStep initialConditions;
    std::size_t stepLine = 0;
    std::vector<StepKeywords> stepKeywords;
    std::vector<std::string> instances;
    std::unordered_set<std::string> stepNames;
    bool fieldOutput = false;
    bool perturbationFlag = false;
    bool directExplicitTime = false;
    std::string unsupportedExplicitFeature;
    bool hasConcentratedLoad = false;
    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(input, line)) {  // 从输入流input逐行读取, 将内容存入字符串line
        ++lineNumber;
        if (lineNumber == 1 && line.compare(0, 3, "\xEF\xBB\xBF") == 0)
            line.erase(0, 3);  // 去掉文件开头可能存在的UTF-8 BOM
        line = trim(line);  // 去掉line开头和末尾的空白
        if (line.empty() || line.compare(0, 2, "**") == 0)
            continue;  // 跳过空行和注释行
        if (line.front() == '*') {
            const std::vector<std::string> fields = splitComma(line);  // 按逗号拆成多个字符串
            const std::string keyword = toUpperAscii(fields[0]);  // 取首字段并转大写
            if (mode == AbaqusReadMode::MeshOnly && keyword != "*NODE" && keyword != "*ELEMENT") {
                section = Section::None;  // 只读网格模式下跳过非节点和单元片段
                continue;
            }
            if (pendingCoupling && keyword != "*KINEMATIC") {
                result.error = lineMessage(pendingCoupling->line, "*COUPLING 后需要 *KINEMATIC，目前支持全自由度运动耦合");
                return result;
            }
            if (unsupportedExplicitFeature.empty() && (keyword == "*PLASTIC" || keyword == "*DLOAD" || keyword == "*DSLOAD" ||
                                                       keyword == "*INITIAL CONDITIONS" || keyword == "*BULK VISCOSITY"))
                unsupportedExplicitFeature = lineMessage(lineNumber, "显式动力分析暂不支持 " + keyword);
            if (emptyPressure) {
                result.error = lineMessage(emptyPressure, "*DSLOAD 缺少压力数据");
                return result;
            }
            section = Section::None;
            currentNodeSetName.clear();
            currentElementSet.clear();
            currentLoadAmplitude.clear();
            currentAmplitude = nullptr;
            if (stepState == StepState::NeedsProcedure) {  // 已读到*STEP, 等待分析过程卡片
                auto &step = model.steps.back();
                if (keyword == "*STATIC") {
                    if (fields.size() != 1) {
                        result.error = lineMessage(lineNumber, "暂不支持该 *STATIC 选项");
                        return result;
                    }
                    std::get<StaticStep>(step.parameters).perturbation = perturbationFlag;
                    if (!perturbationFlag)
                        section = Section::StaticTime;
                } else if (keyword == "*FREQUENCY" && perturbationFlag) {
                    const auto solver = toUpperAscii(keywordValue(fields, "EIGENSOLVER"));
                    const auto normalization = toUpperAscii(keywordValue(fields, "NORMALIZATION"));
                    if (fields.size() != 1u + !solver.empty() + !normalization.empty() ||
                        (!solver.empty() && solver != "LANCZOS") || (!normalization.empty() && normalization != "MASS")) {
                        result.error = lineMessage(lineNumber, "*FREQUENCY 仅支持 EIGENSOLVER=LANCZOS, NORMALIZATION=MASS");
                        return result;
                    }
                    step.parameters.emplace<FrequencyStep>();
                    step.output.fields = {true};
                    section = Section::FrequencyData;
                } else if (keyword == "*DYNAMIC" && hasKeywordFlag(fields, "EXPLICIT")) {
                    directExplicitTime = hasKeywordFlag(fields, "DIRECT USER CONTROL");
                    if (perturbationFlag || fields.size() != (directExplicitTime ? 3u : 2u)) {
                        result.error = lineMessage(lineNumber, "当前仅支持小变形显式动力分析及 DIRECT USER CONTROL 步长选项");
                        return result;
                    }
                    step.parameters.emplace<ExplicitDynamicsStep>();
                    section = Section::ExplicitTime;
                } else {
                    result.error = lineMessage(lineNumber, "不支持的分析过程：" + keyword);
                    return result;
                }
                stepState = StepState::InStep;
            } else if (keyword == "*STEP") {
                if (stepState != StepState::ModelData && stepState != StepState::Ended) {
                    result.error = lineMessage(lineNumber, "前一个 *STEP 缺少 *END STEP");
                    return result;
                }
                stepLine = lineNumber;
                stepState = StepState::NeedsProcedure;  // 进入分析过程卡片状态
                auto &step = model.steps.emplace_back();
                auto &info = result.stepInfo.emplace_back();
                info.line = lineNumber;
                info.stepCard = line;
                step.name = keywordValue(fields, "NAME");
                if (step.name.empty())
                    step.name = "Step-" + std::to_string(model.steps.size());
                if (!stepNames.insert(toUpperAscii(step.name)).second) {
                    result.error = lineMessage(lineNumber, "分析步名称重复：" + step.name);
                    return result;
                }
                perturbationFlag = hasKeywordFlag(fields, "PERTURBATION");
                if (hasKeywordFlag(fields, "NLGEOM") || toUpperAscii(keywordValue(fields, "NLGEOM")) == "YES")
                    result.warnings.push_back(lineMessage(lineNumber, "NLGEOM=YES 已忽略，按小变形处理"));
                stepKeywords.emplace_back();
                fieldOutput = false;
            } else if (keyword == "*END STEP") {
                if (stepState != StepState::InStep) {
                    result.error = lineMessage(lineNumber, "*END STEP 缺少对应的 *STEP");
                    return result;
                }
                const auto *frequency = std::get_if<FrequencyStep>(&model.steps.back().parameters);
                if (frequency && !frequency->modeCount) {
                    result.error = lineMessage(stepLine, "*FREQUENCY 缺少模态阶数");
                    return result;
                }
                if (model.steps.back().type() == AnalysisType::ExplicitDynamics && !stepKeywords.back().hasTimeData) {
                    result.error = lineMessage(stepLine, "*DYNAMIC, EXPLICIT 缺少总时间数据行");
                    return result;
                }
                stepState = StepState::Ended;
            } else if (keyword == "*STATIC" || keyword == "*DYNAMIC" || keyword == "*FREQUENCY") {
                result.error = lineMessage(lineNumber, "分析过程卡片必须紧跟 *STEP, 每个分析步只能定义一次分析过程");
                return result;
            } else if (keyword == "*NODE") {
                section = Section::Node;
            } else if (keyword == "*INSTANCE") {
                instances.push_back(toUpperAscii(keywordValue(fields, "NAME")));
            } else if (keyword == "*ELEMENT") {
                const std::string type = toUpperAscii(keywordValue(fields, "TYPE"));
                if (type.empty()) {
                    result.error = lineMessage(lineNumber, "*ELEMENT 缺少 TYPE");
                    return result;
                }
                if (type == "C3D8")
                    currentElement = {CellTopology::HEXAHEDRON, ElementFormulation::C3D8, 8};
                else if (type == "C3D8R")
                    currentElement = {CellTopology::HEXAHEDRON, ElementFormulation::C3D8R, 8};
                else if (type == "C3D4")
                    currentElement = {CellTopology::TETRAHEDRON, ElementFormulation::C3D4, 4};
                else if (type == "C3D10")
                    currentElement = {CellTopology::QUADRATIC_TETRAHEDRON, ElementFormulation::C3D10, 10};
                else {
                    result.warnings.push_back(lineMessage(lineNumber, "暂不支持单元 TYPE=" + type + "，已跳过该段"));
                    continue;
                }
                currentElementSet = toUpperAscii(keywordValue(fields, "ELSET"));
                section = Section::Element;
            } else if (keyword == "*NSET") {
                for (std::size_t i = 1; i < fields.size(); ++i) {
                    if (toUpperAscii(fields[i]) == "GENERATE") {
                        result.error = lineMessage(lineNumber, "暂不支持节点集 GENERATE");
                        return result;
                    }
                }
                currentNodeSetName = keywordValue(fields, "NSET");
                if (currentNodeSetName.empty()) {
                    result.error = lineMessage(lineNumber, "*NSET 缺少 NSET 名称");
                    return result;
                }
                currentNodeSetName = nodeSetNames.try_emplace(toUpperAscii(currentNodeSetName), currentNodeSetName).first->second;
                nodeSets.try_emplace(currentNodeSetName);
                section = Section::NodeSet;
            } else if (keyword == "*SURFACE" && toUpperAscii(keywordValue(fields, "TYPE")) == "NODE") {
                currentSurface = toUpperAscii(keywordValue(fields, "NAME"));
                if (currentSurface.empty() || !nodeSurfaces.try_emplace(currentSurface).second) {
                    result.error = lineMessage(lineNumber, "节点面 *SURFACE 需要唯一的 NAME");
                    return result;
                }
                section = Section::NodeSurface;
            } else if (keyword == "*SURFACE" && toUpperAscii(keywordValue(fields, "TYPE")) == "ELEMENT") {
                currentSurface = toUpperAscii(keywordValue(fields, "NAME"));
                if (fields.size()!=3 || currentSurface.empty() || !model.surfaces.try_emplace(currentSurface).second) {
                    result.error = lineMessage(lineNumber,"单元面需要唯一 NAME 和 TYPE=ELEMENT");
                    return result;
                }
                section=Section::ElementSurface;
            } else if (keyword == "*COUPLING") {
                const auto name = keywordValue(fields, "CONSTRAINT NAME");
                const auto reference = keywordValue(fields, "REF NODE");
                const auto surface = toUpperAscii(keywordValue(fields, "SURFACE"));
                if (stepState != StepState::ModelData || name.empty() || reference.empty() || surface.empty() || fields.size() != 4) {
                    result.error = lineMessage(lineNumber, "*COUPLING 需要 CONSTRAINT NAME、REF NODE 和节点 SURFACE");
                    return result;
                }
                pendingCoupling = CouplingDefinition{name, parseNodeTarget(reference), surface, lineNumber};
            } else if (keyword == "*KINEMATIC") {
                if (!pendingCoupling || fields.size() != 1) {
                    result.error = lineMessage(lineNumber, "*KINEMATIC 需要对应的 *COUPLING，目前支持全自由度运动耦合");
                    return result;
                }
                couplingDefinitions.push_back(std::move(*pendingCoupling));
                pendingCoupling.reset();
                section = Section::Kinematic;
            } else if (keyword == "*LOAD") {
                if (stepState == StepState::Ended) {
                    result.error = lineMessage(lineNumber, "*LOAD 必须位于分析步内");
                    return result;
                }
                section = Section::Load;
            } else if (keyword == "*DLOAD" || keyword == "*DSLOAD") {
                if (keyword!="*DSLOAD" || fields.size()!=1 || stepState!=StepState::InStep ||
                    model.steps.back().type()!=AnalysisType::Static || model.steps.size()!=1 ||
                    toUpperAscii(keywordValue(splitComma(result.stepInfo.back().stepCard),"NLGEOM"))=="YES") {
                    result.error = lineMessage(lineNumber,"仅支持单个小变形静力步中的 *DSLOAD 均布压力");
                    return result;
                }
                section=Section::SurfacePressure;
                pressureLine=emptyPressure=lineNumber;
            } else if (keyword == "*CLOAD") {
                currentLoadAmplitude = toUpperAscii(keywordValue(fields, "AMPLITUDE"));
                const auto op = keywordValue(fields, "OP");
                const bool inStep = stepState == StepState::InStep;
                if (stepState == StepState::Ended || fields.size() != 1u + !currentLoadAmplitude.empty() + !op.empty() ||
                    (!op.empty() && !inStep) || (inStep && !readOperation(fields, stepKeywords.back().replaceLoads)) ||
                    (!currentLoadAmplitude.empty() && (!inStep || model.steps.back().type() != AnalysisType::ExplicitDynamics))) {
                    result.error = lineMessage(lineNumber, "*CLOAD 支持一致的 OP=NEW/MOD，AMPLITUDE 仅用于显式动力步");
                    return result;
                }
                hasConcentratedLoad = true;
                section = Section::ConcentratedLoad;
            } else if (keyword == "*AMPLITUDE" && toUpperAscii(keywordValue(fields, "DEFINITION")) == "SMOOTH STEP") {
                const auto name = toUpperAscii(keywordValue(fields, "NAME"));
                const auto time = toUpperAscii(keywordValue(fields, "TIME"));
                const auto value = toUpperAscii(keywordValue(fields, "VALUE"));
                const std::size_t expectedFieldCount = 3 + !time.empty() + !value.empty();
                if (name.empty() || fields.size() != expectedFieldCount ||
                    (!time.empty() && time != "STEP TIME" && time != "TOTAL TIME") || (!value.empty() && value != "RELATIVE")) {
                    result.error = lineMessage(lineNumber, "SMOOTH STEP 幅值需要 NAME 且使用相对幅值和分析步时间或总时间");
                    return result;
                }
                const auto [amplitude, inserted] = model.amplitudes.try_emplace(name);
                if (!inserted) {
                    result.error = lineMessage(lineNumber, "SMOOTH STEP 幅值名称重复：" + name);
                    return result;
                }
                currentAmplitude = &amplitude->second;
                section = Section::SmoothAmplitude;
            } else if (keyword == "*BOUNDARY") {
                const auto op = keywordValue(fields, "OP");
                const bool inStep = stepState == StepState::InStep;
                if (stepState == StepState::Ended || fields.size() != 1u + !op.empty() || (!op.empty() && !inStep) ||
                    (inStep && !readOperation(fields, stepKeywords.back().replaceBoundaries))) {
                    result.error = lineMessage(lineNumber, "*BOUNDARY 支持一致的 OP=NEW/MOD");
                    return result;
                }
                section = Section::Boundary;
            } else if (keyword == "*OUTPUT" && stepState == StepState::InStep) {
                fieldOutput = hasKeywordFlag(fields, "FIELD");
                auto &stepData = stepKeywords.back();
                const auto op = toUpperAscii(keywordValue(fields, "OP"));
                if (!fieldOutput) {
                    if (hasKeywordFlag(fields, "HISTORY"))
                        result.stepInfo.back().historyRequested = true;
                    if (hasKeywordFlag(fields, "HISTORY") && (op.empty() || op == "NEW"))
                        stepData.clearsFieldOutput = true;
                    result.warnings.push_back(lineMessage(lineNumber, "仅支持 *OUTPUT, FIELD，已跳过该输出请求"));
                    continue;
                }
                auto &output = model.steps.back().output;
                const auto frequency = keywordValue(fields, "FREQUENCY");
                const auto intervals = keywordValue(fields, "NUMBER INTERVAL");
                const auto variable = toUpperAscii(keywordValue(fields, "VARIABLE"));
                const auto name = keywordValue(fields, "NAME");
                MeshId value{};
                if (stepData.fieldOutput || (!op.empty() && op != "NEW") ||
                    fields.size() != 2u + !op.empty() + !frequency.empty() + !intervals.empty() + !variable.empty() + !name.empty() ||
                    (!frequency.empty() && !intervals.empty()) || (!frequency.empty() && (!parseId(frequency, value) || value < 0)) ||
                    (!intervals.empty() &&
                     (!parseId(intervals, value) || value <= 0 || model.steps.back().type() != AnalysisType::ExplicitDynamics)) ||
                    (!variable.empty() && variable != "PRESELECT" && variable != "ALL")) {
                    result.error = lineMessage(lineNumber, "每步支持一组全域 FIELD 输出（OP=NEW、FREQUENCY 或显式 NUMBER INTERVAL）");
                    return result;
                }
                stepData.fieldOutput = true;
                result.stepInfo.back().fieldCard = line;
                output.fields = {};
                if (!variable.empty())
                    output.fields = {true, true, true, true};
                if (!frequency.empty())
                    output.frequency = static_cast<std::size_t>(value);
                if (!intervals.empty())
                    output.intervals = static_cast<std::size_t>(value);
            } else if ((keyword == "*NODE OUTPUT" || keyword == "*ELEMENT OUTPUT") && stepState == StepState::InStep && fieldOutput) {
                const bool nodeOutput = keyword == "*NODE OUTPUT";
                const auto directions = toUpperAscii(keywordValue(fields, "DIRECTIONS"));
                const auto position = toUpperAscii(keywordValue(fields, "POSITION"));
                if (fields.size() == 1 || (!nodeOutput && fields.size() == 1u + !directions.empty() + !position.empty() &&
                                           (directions.empty() || directions == "YES" || directions == "NO") &&
                                           (position.empty() || position == "INTEGRATION POINTS"))) {
                    section = nodeOutput ? Section::NodeOutput : Section::ElementOutput;
                } else {
                    result.warnings.push_back(lineMessage(lineNumber, "暂不支持带区域或位置参数的 " + keyword + "，已跳过该请求"));
                }
            } else if (keyword == "*SOLID SECTION") {
                const std::string setName = keywordValue(fields, "ELSET");
                const std::string materialName = keywordValue(fields, "MATERIAL");
                if (setName.empty() || materialName.empty()) {
                    result.error = lineMessage(lineNumber, "*SOLID SECTION 需要 ELSET 和 MATERIAL");
                    return result;
                }
                sectionAssignments.push_back({setName, materialName, lineNumber});
            } else if (keyword == "*MATERIAL") {
                MaterialData material;
                material.name = keywordValue(fields, "NAME");
                if (material.name.empty()) {
                    result.error = lineMessage(lineNumber, "*MATERIAL 缺少 NAME");
                    return result;
                }
                materials.push_back(std::move(material));
            } else if (keyword == "*ELASTIC") {
                if (materials.empty()) {
                    result.error = lineMessage(lineNumber, "*ELASTIC 前缺少 *MATERIAL");
                    return result;
                }
                section = Section::Elastic;
            } else if (keyword == "*PLASTIC") {
                if (materials.empty() || fields.size() != 1 || materials.back().plasticity) {
                    result.error = lineMessage(lineNumber, "*PLASTIC仅支持默认各向同性硬化,且每种材料只定义一次");
                    return result;
                }
                materials.back().plasticity = MisesPlasticityData{};
                section = Section::Plastic;
            } else if (keyword == "*DENSITY") {
                if (materials.empty() || fields.size() != 1) {
                    result.error = lineMessage(lineNumber, "*DENSITY 需要所属的 *MATERIAL，且仅支持常量密度");
                    return result;
                }
                section = Section::Density;
            }
            continue;
        }
        if (section == Section::None)
            continue;
        std::vector<std::string> parts = splitComma(line);

        if (section == Section::Node) {
            MeshNode node{};
            if (parts.size() < 4 || !parseId(parts[0], node.id) || !parseDouble(parts[1], node.coordinates[0]) ||
                !parseDouble(parts[2], node.coordinates[1]) || !parseDouble(parts[3], node.coordinates[2])) {
                result.error = lineMessage(lineNumber, "节点数据应为 nid, x, y, z");
                return result;
            }
            model.mesh.nodes.push_back(node);
        } else if (section == Section::Element) {
            MeshElement element{};
            if (parts.size() != 1 + currentElement.nodeCount || !parseId(parts[0], element.id)) {
                result.error = lineMessage(lineNumber, "单元编号或连接表字段数量有误");
                return result;
            }
            element.topology = currentElement.topology;
            element.formulation = currentElement.formulation;
            element.nodeIds.reserve(currentElement.nodeCount);
            for (std::size_t i = 0; i < currentElement.nodeCount; ++i) {
                MeshId nodeId{};
                if (!parseId(parts[i + 1], nodeId)) {
                    result.error = lineMessage(lineNumber, "单元 " + std::to_string(element.id) + " 的第 " + std::to_string(i + 1) +
                                                               " 个节点编号无效");
                    return result;
                }
                element.nodeIds.push_back(nodeId);
            }
            if (!currentElementSet.empty())
                elemSets[currentElementSet].push_back(element.id);
            model.mesh.elements.push_back(std::move(element));
        } else if (section == Section::NodeSet) {
            if (parts.back().empty())
                parts.pop_back();
            std::vector<MeshId> &nodeIds = nodeSets.at(currentNodeSetName);
            for (const std::string &field : parts) {
                MeshId nodeId{};
                if (!parseId(field, nodeId)) {
                    result.error = lineMessage(lineNumber, "节点集 " + currentNodeSetName + " 中的节点编号无效");
                    return result;
                }
                nodeIds.push_back(nodeId);
            }
        } else if (section == Section::ElementSurface) {
            MeshId id{};
            if(parts.size()!=2 || !parseId(parts[0],id) || parts[1].size()!=2 || toUpperAscii(parts[1])[0]!='S' ||
               parts[1][1]<'1' || parts[1][1]>'6'){
                result.error=lineMessage(lineNumber,"单元面需要单元编号和 S1–S6");return result;
            }
            int face=parts[1][1]-'0';
            model.surfaces.at(currentSurface).push_back({id,face});
            faceLines[{id,face}]=lineNumber;
        } else if (section == Section::SurfacePressure) {
            double value{};
            auto name=toUpperAscii(parts[0]);
            if(parts.size()!=3 || toUpperAscii(parts[1])!="P" || !parseDouble(parts[2],value) ||
               !model.surfaces.count(name) || model.surfaces.at(name).empty()){
                result.error=lineMessage(lineNumber,"*DSLOAD 需要非空单元面名称, P, 压力值");return result;
            }
            model.steps.back().pressures.push_back({name,value});emptyPressure=0;
        } else if (section == Section::NodeSurface) {
            double area{};
            if (parts.size() > 2 || parts[0].empty() ||
                (parts.size() == 2 && !parts[1].empty() && (!parseDouble(parts[1], area) || area < 0.0))) {
                result.error = lineMessage(lineNumber, "节点面需要节点编号或节点集名称，以及可选的非负面积");
                return result;
            }
            nodeSurfaces.at(currentSurface).push_back(parseNodeTarget(parts[0]));
        } else if (section == Section::Kinematic) {
            while (!parts.empty() && parts.back().empty())
                parts.pop_back();
            int first{}, last{};
            if (!parts.empty() &&
                (parts.size() != 2 || !parseDof(parts[0], first, 6) || !parseDof(parts[1], last, 6) || first != 1 || last != 6)) {
                result.error = lineMessage(lineNumber, "*KINEMATIC 目前支持 1, 6 或省略数据行");
                return result;
            }
        } else if (section == Section::Load || section == Section::ConcentratedLoad) {
            if (parts.back().empty())
                parts.pop_back();
            int dof{};
            double value{};
            if (parts.size() != 3 || parts[0].empty() || !parseDof(parts[1], dof, NodalBoundary::dofCount) ||
                !parseDouble(parts[2], value)) {
                result.error = lineMessage(lineNumber, "集中载荷应为 节点编号或节点集名称, 自由度(1–6), 有限数值");
                return result;
            }
            auto target = section == Section::Load ? NodeTarget{parts[0]} : parseNodeTarget(parts[0]);
            auto &loads = stepState == StepState::InStep ? model.steps.back().loads : initialConditions.loads;
            loads.push_back({std::move(target), dof, value, currentLoadAmplitude});
        } else if (section == Section::SmoothAmplitude) {
            while (!parts.empty() && parts.back().empty())
                parts.pop_back();
            if (parts.empty() || parts.size() % 2 != 0) {
                result.error = lineMessage(lineNumber, "SMOOTH STEP 幅值数据需要成对的时间和值");
                return result;
            }
            for (std::size_t i = 0; i < parts.size(); i += 2) {
                AmplitudePoint point{};
                if (!parseDouble(parts[i], point.time) || !parseDouble(parts[i + 1], point.value) || point.time < 0.0 ||
                    (!currentAmplitude->empty() && point.time <= currentAmplitude->back().time)) {
                    result.error = lineMessage(lineNumber, "SMOOTH STEP 幅值需要严格递增的非负时间和有限幅值");
                    return result;
                }
                currentAmplitude->push_back(point);
            }
        } else if (section == Section::Boundary) {
            boundaryRows.push_back(
                {std::move(parts), lineNumber,
                 stepState == StepState::InStep ? std::optional<std::size_t>{model.steps.size() - 1} : std::nullopt});
        } else if (section == Section::NodeOutput || section == Section::ElementOutput) {
            auto &output = model.steps.back().output.fields;
            for (const auto &part : parts) {
                const auto name = toUpperAscii(part);
                if (name.empty())
                    continue;
                if (section == Section::NodeOutput && name == "U")
                    output.displacement = true;
                else if (section == Section::NodeOutput && name == "RF")
                    output.reaction = true;
                else if (section == Section::NodeOutput && name == "UR")
                    output.rotation = true;
                else if (section == Section::NodeOutput && name == "RM")
                    output.reactionMoment = true;
                else if (section == Section::ElementOutput && name == "S")
                    output.stress = true;
                else if (section == Section::ElementOutput && name == "E")
                    output.strain = true;
                else
                    result.warnings.push_back(lineMessage(lineNumber, "暂不支持输出变量 " + name));
            }
        } else if (section == Section::Elastic) {
            IsotropicElasticData elastic;
            if (parts.size() < 2 || !parseDouble(parts[0], elastic.youngModulus) || !parseDouble(parts[1], elastic.poissonRatio)) {
                result.error = lineMessage(lineNumber, "*ELASTIC 需要有限的 E 和泊松比");
                return result;
            }
            materials.back().elastic = elastic;
        } else if (section == Section::Plastic) {
            while (!parts.empty() && parts.back().empty())
                parts.pop_back();
            PlasticHardeningPoint point;
            auto &curve = materials.back().plasticity->hardeningCurve;
            if (parts.size() != 2 || !parseDouble(parts[0], point.yieldStress) ||
                !parseDouble(parts[1], point.equivalentPlasticStrain) || point.yieldStress <= 0.0 ||
                (curve.empty() ? point.equivalentPlasticStrain != 0.0
                               : point.equivalentPlasticStrain <= curve.back().equivalentPlasticStrain ||
                                     point.yieldStress < curve.back().yieldStress)) {
                result.error = lineMessage(
                    lineNumber, "*PLASTIC需要屈服应力和等效塑性应变; 首点塑性应变为零, 随后严格递增, 暂不支持应力存在软化段");
                return result;
            }
            curve.push_back(point);
        } else if (section == Section::Density) {
            while (!parts.empty() && parts.back().empty())
                parts.pop_back();
            double density{};
            auto &materialDensity = materials.back().density;
            if (materialDensity || parts.size() != 1 || !parseDouble(parts[0], density) || density <= 0.0) {
                result.error = lineMessage(lineNumber, "每种材料的 *DENSITY 需要一条有限正密度数据");
                return result;
            }
            materialDensity = density;
        } else if (section == Section::FrequencyData) {
            while (!parts.empty() && parts.back().empty())
                parts.pop_back();
            MeshId modeCount{};
            auto &frequency = std::get<FrequencyStep>(model.steps.back().parameters);
            if (frequency.modeCount || parts.size() != 1 || !parseId(parts.front(), modeCount) || modeCount <= 0) {
                result.error = lineMessage(lineNumber, "*FREQUENCY 需要一行正整数模态阶数，暂不支持频率范围等附加参数");
                return result;
            }
            frequency.modeCount = static_cast<std::size_t>(modeCount);
        } else if (section == Section::ExplicitTime) {
            while (!parts.empty() && parts.back().empty())
                parts.pop_back();
            double duration{};
            double increment{};
            auto &step = model.steps.back();
            if (stepKeywords.back().hasTimeData || parts.size() != 2 || !parseDouble(parts[1], duration) || duration <= 0.0 ||
                (directExplicitTime ? (!parseDouble(parts[0], increment) || increment <= 0.0) : !parts[0].empty())) {
                result.error = lineMessage(lineNumber,
                                           "*DYNAMIC, EXPLICIT 需要正的总时间。首列在 DIRECT USER CONTROL 下填写正步长，其余情况留空");
                return result;
            }
            step.duration = duration;
            stepKeywords.back().hasTimeData = true;
            if (directExplicitTime)
                std::get<ExplicitDynamicsStep>(step.parameters).timeIncrement = increment;
        } else if (section == Section::StaticTime) {
            auto &step = model.steps.back();
            auto &stepData = stepKeywords.back();
            double initial{}, minimum{}, maximum{};
            if (stepData.hasTimeData || parts.size() > 4 ||
                (!parts[0].empty() && (!parseDouble(parts[0], initial) || initial <= 0.0)) ||
                (parts.size() > 1 && !parts[1].empty() && (!parseDouble(parts[1], step.duration) || step.duration <= 0.0)) ||
                (parts.size() > 2 && !parts[2].empty() && (!parseDouble(parts[2], minimum) || minimum <= 0.0)) ||
                (parts.size() > 3 && !parts[3].empty() && (!parseDouble(parts[3], maximum) || maximum <= 0.0))) {
                result.error = lineMessage(lineNumber, "*STATIC 需要有效的初始增量、步时长、最小和最大增量");
                return result;
            }
            stepData.hasTimeData = true;
            auto &parameters = std::get<StaticStep>(step.parameters);
            if (initial > 0.0)
                parameters.initialIncrement = initial;
            if (minimum > 0.0)
                parameters.minimumIncrement = minimum;
            if (maximum > 0.0)
                parameters.maximumIncrement = maximum;
        }
    }
    if (input.bad() || !input.eof()) {
        result.error = "读取文件失败：" + path.u8string();
        return result;
    }
    if (mode == AbaqusReadMode::MeshOnly) {
        if (model.mesh.nodes.empty() || model.mesh.elements.empty())
            result.error = "未读取到有效网格";
        return result;
    }
    if (stepState == StepState::NeedsProcedure || stepState == StepState::InStep) {
        result.error =
            lineMessage(stepLine, stepState == StepState::NeedsProcedure ? "*STEP 缺少分析过程卡片" : "*STEP 缺少 *END STEP");
        return result;
    }
    const bool hasExplicit = std::any_of(model.steps.begin(), model.steps.end(),
                                         [](const AnalysisStep &step) { return step.type() == AnalysisType::ExplicitDynamics; });
    if (hasExplicit && !unsupportedExplicitFeature.empty()) {
        result.error = unsupportedExplicitFeature;
        return result;
    }
    if (model.mesh.nodes.empty() || model.mesh.elements.empty()) {
        result.error = "未读取到有效网格";
        return result;
    }
    if (pendingCoupling) {
        result.error = lineMessage(pendingCoupling->line, "*COUPLING 后缺少 *KINEMATIC");
        return result;
    }
    const bool legacyBoundaryFormat = stepLine == 0 && !hasConcentratedLoad && couplingDefinitions.empty();
    for (const auto &row : boundaryRows) {
        auto &boundaries = row.step ? model.steps[*row.step].boundaries : initialConditions.boundaries;
        bool hasRotations = false;
        if (!appendBoundary(row.fields, legacyBoundaryFormat, boundaries, hasRotations)) {
            result.error = lineMessage(row.lineNumber, "*BOUNDARY 需要 节点编号或节点集名称, 起始自由度, 结束自由度, 位移值");
            return result;
        }
        if (hasRotations && couplingDefinitions.empty())
            result.warnings.push_back(lineMessage(row.lineNumber, "转动约束已保留供显示，当前实体求解器只处理平动自由度 1–3"));
    }

    std::unordered_set<MeshId> nodeIds;
    nodeIds.reserve(model.mesh.nodes.size());
    for (const auto &node : model.mesh.nodes)
        nodeIds.insert(node.id);

    const auto validateTarget = [&](NodeTarget &target, const std::string &conditionName) {
        if (const auto *nodeId = std::get_if<MeshId>(&target)) {
            if (*nodeId > 0 && nodeIds.find(*nodeId) != nodeIds.end())
                return true;
            result.error = conditionName + "引用的节点不存在：" + std::to_string(*nodeId);
            return false;
        }
        auto &name = std::get<std::string>(target);
        auto lookup = toUpperAscii(name);
        auto setName = nodeSetNames.find(lookup);
        if (setName == nodeSetNames.end() && instances.size() == 1 && !instances.front().empty()) {
            const auto prefix = instances.front() + '.';
            if (lookup.compare(0, prefix.size(), prefix) == 0) {
                lookup.erase(0, prefix.size());
                MeshId nodeId{};
                if (parseId(lookup, nodeId)) {
                    if (nodeIds.count(nodeId) == 0) {
                        result.error = conditionName + "引用的节点不存在：" + name;
                        return false;
                    }
                    target = nodeId;
                    return true;
                }
                setName = nodeSetNames.find(lookup);
            }
        }
        if (setName == nodeSetNames.end() || nodeSets.at(setName->second).empty()) {
            result.error = conditionName + "引用的节点集不存在或为空：" + name;
            return false;
        }
        name = setName->second;
        return true;
    };
    std::unordered_set<std::string> couplingNames;
    std::unordered_set<MeshId> couplingReferences;
    std::unordered_set<MeshId> couplingNodes;
    for (auto &definition : couplingDefinitions) {
        if (!couplingNames.insert(toUpperAscii(definition.name)).second) {
            result.error = lineMessage(definition.line, "重复的运动耦合名称：" + definition.name);
            return result;
        }
        if (!validateTarget(definition.reference, "*COUPLING 参考点"))
            return result;
        std::unordered_set<MeshId> reference;
        forEachTargetNode(nodeSets, definition.reference, [&](MeshId id) { reference.insert(id); });
        if (reference.size() != 1 || !couplingReferences.insert(*reference.begin()).second) {
            result.error = lineMessage(definition.line, "每个运动耦合需要一个独立的参考点");
            return result;
        }
        const auto surface = nodeSurfaces.find(definition.surface);
        if (surface == nodeSurfaces.end() || surface->second.empty()) {
            result.error = lineMessage(definition.line, "运动耦合引用的节点面不存在或为空：" + definition.surface);
            return result;
        }
        KinematicCoupling coupling{definition.name, *reference.begin(), {}};
        for (auto &target : surface->second) {
            if (!validateTarget(target, "*SURFACE"))
                return result;
            forEachTargetNode(nodeSets, target, [&](MeshId id) { coupling.surfaceNodes.push_back(id); });
        }
        std::sort(coupling.surfaceNodes.begin(), coupling.surfaceNodes.end());
        coupling.surfaceNodes.erase(std::unique(coupling.surfaceNodes.begin(), coupling.surfaceNodes.end()),
                                    coupling.surfaceNodes.end());
        for (const auto id : coupling.surfaceNodes) {
            if (nodeIds.count(id) == 0 || !couplingNodes.insert(id).second) {
                result.error = lineMessage(definition.line, "节点面包含不存在的节点或同一节点参与了多个运动耦合");
                return result;
            }
        }
        model.kinematicCouplings.push_back(std::move(coupling));
    }
    for (const auto id : couplingReferences) {
        if (couplingNodes.count(id) != 0) {
            result.error = "*COUPLING 参考点不能同时是耦合面从节点：" + std::to_string(id);
            return result;
        }
    }
    bool ignoredSolidRotation = false;
    const auto validateConditions = [&](auto &loads, auto &boundaries) {
        for (auto &load : loads) {
            if (!validateTarget(load.target, "载荷"))
                return false;
            if (load.degreeOfFreedom > NodalBoundary::translationDofCount) {
                bool reference = true;
                forEachTargetNode(nodeSets, load.target, [&](MeshId id) { reference = reference && couplingReferences.count(id); });
                if (!reference) {
                    result.error = "*CLOAD 的转动自由度 4–6 只适用于运动耦合参考点";
                    return false;
                }
            }
            if (!load.amplitudeName.empty()) {
                const auto amplitude = model.amplitudes.find(load.amplitudeName);
                if (amplitude == model.amplitudes.end() || amplitude->second.empty()) {
                    result.error = "*CLOAD引用的SMOOTH STEP幅值不存在, 缺少数据或定义类型不受支持: " + load.amplitudeName;
                    return false;
                }
            }
        }
        for (auto &boundary : boundaries) {
            if (!validateTarget(boundary.target, "边界条件"))
                return false;
            if (!couplingReferences.empty() && boundary.degreeOfFreedom > NodalBoundary::translationDofCount) {
                forEachTargetNode(nodeSets, boundary.target, [&](MeshId id) {
                    ignoredSolidRotation = ignoredSolidRotation || couplingReferences.count(id) == 0;
                });
            }
        }
        return true;
    };
    if (!validateConditions(initialConditions.loads, initialConditions.boundaries))
        return result;
    const AnalysisStep *general = nullptr;
    const AnalysisStep *perturbation = nullptr;
    for (std::size_t i = 0; i < model.steps.size(); ++i) {
        auto &step = model.steps[i];
        const auto &keywords = stepKeywords[i];
        if (!validateConditions(step.loads, step.boundaries))
            return result;
        const auto &previous = general ? *general : initialConditions;
        auto &info = result.stepInfo[i];
        info.baseStep = previous.name;
        info.localLoads = step.loads.size() + step.pressures.size();
        info.localBoundaries = step.boundaries.size();
        info.replaceLoads = keywords.replaceLoads.value_or(false);
        info.replaceBoundaries = keywords.replaceBoundaries.value_or(false);
        const bool isPerturbation = step.isPerturbation();
        if (!isPerturbation)
            inheritConditions(step.loads, previous.loads, info.replaceLoads);
        // 扰动荷载单独定义，约束位置沿用基准状态，约束值表示相对基准的位移变化。
        inheritConditions(step.boundaries, previous.boundaries, info.replaceBoundaries);
        if (isPerturbation)
            for (std::size_t j = info.localBoundaries; j < step.boundaries.size(); ++j)
                step.boundaries[j].displacement = 0.0;
        const auto *previousOutput = isPerturbation ? perturbation : general;
        if (!keywords.fieldOutput) {
            if (keywords.clearsFieldOutput)
                step.output.fields = {};
            else if (previousOutput && previousOutput->type() == step.type()) {
                step.output = previousOutput->output;
                info.inheritedOutputFrom = previousOutput->name;
            }
        }
        if (step.type() == AnalysisType::Frequency) {
            const auto &fields = step.output.fields;
            if (fields.material() || fields.reaction || fields.rotation || fields.reactionMoment)
                result.warnings.push_back("模态步 " + step.name + " 仅输出节点振型 U");
            step.output.fields = {fields.displacement};
        }
        if (isPerturbation) {
            perturbation = &step;
        } else {
            general = &step;
            perturbation = nullptr;
        }
    }
    if (model.steps.empty()) {
        result.stepInfo.emplace_back();
        initialConditions.name = "Step-1";
        model.steps.push_back(std::move(initialConditions));
    }
    if (ignoredSolidRotation)
        result.warnings.push_back("普通实体节点的转动约束仅供显示，运动耦合参考点的转动约束参与计算");
    std::unordered_map<std::string, std::string> materialNames;
    for (const MaterialData &material : materials) {
        if (material.plasticity && material.plasticity->hardeningCurve.empty()) {
            result.error = "塑性材料缺少硬化曲线: " + material.name;
            return result;
        }
        if (!materialNames.emplace(toUpperAscii(material.name), material.name).second) {
            result.error = "材料名称重复: " + material.name;
            return result;
        }
    }
    for (const SectionAssignment &assignment : sectionAssignments) {
        const auto set = elemSets.find(toUpperAscii(assignment.setName));
        if (set == elemSets.end() || set->second.empty()) {
            result.error = lineMessage(assignment.lineNumber, "单元集不存在或为空：" + assignment.setName);
            return result;
        }
        const auto material = materialNames.find(toUpperAscii(assignment.materialName));
        if (material == materialNames.end()) {
            result.error = lineMessage(assignment.lineNumber, "材料未定义：" + assignment.materialName);
            return result;
        }
        for (MeshId elementId : set->second) {
            if (!model.matDatabase.assignMaterial(elementId, material->second)) {
                result.error = lineMessage(assignment.lineNumber, "单元 " + std::to_string(elementId) + " 被分配了不同的材料");
                return result;
            }
        }
    }
    if (pressureLine) {
        std::unordered_map<MeshId,ElementFormulation> formulations;
        for (const auto &e : model.mesh.elements) formulations[e.id]=e.formulation;
        for (const auto &[key, line] : faceLines) {
            auto [id,face]=key;
            if (!formulations.count(id) || (formulations.at(id)==ElementFormulation::C3D4 && face>4)) {
                result.error=lineMessage(line,"无效单元或局部面号");return result;
            }
        }
        try { pressureForces(model,model.steps.front()); }
        catch(const std::exception &e){result.error=lineMessage(pressureLine,e.what());}
    }
    return result;
}
