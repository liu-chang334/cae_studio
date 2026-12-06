#pragma once

#include <cstddef>
#include <optional>

/**
 * @brief 结果字段开关
 */
struct ResultFields {
    bool displacement = false;  // 是否输出位移
    bool reaction = false;  // 是否输出节点反力
    bool strain = false;  // 是否输出应变
    bool stress = false;  // 是否输出应力
    bool rotation = false;  // 是否输出节点转角
    bool reactionMoment = false;  // 是否输出节点反力矩

    ///@brief 是否输出积分点应力应变
    ///@details 当输出节点应力应变时, 自动输出积分点结果
    bool material() const { return strain || stress; }
    /// @brief 当前帧或时间步是否有结果输出
    bool any() const { return displacement || reaction || material() || rotation || reactionMoment; }
};

struct OutputRequest {
    ResultFields fields{true, false, true, true};
    std::optional<std::size_t> frequency;
    std::optional<std::size_t> intervals;
};
