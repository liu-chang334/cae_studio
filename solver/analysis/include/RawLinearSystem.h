#pragma once

#include "AnalysisElement.h"
#include "SparseMatrix.h"
#include "Csr.h"

#include <memory>
#include <optional>
#include <variant>
#include <vector>

class KinematicDofs;

// 保存施加位移边界条件前的完整线性系统及各自由度的指定位移
struct RawLinearSystem {
    // 稀疏刚度在各线性步之间共享，只读以便安全复用分解。
    using SparseCoefficients = std::shared_ptr<const linalg::SparseMatrixX>;
    using NativeCoefficients = std::shared_ptr<const linalg::Csr>;
    std::variant<linalg::MatrixX, SparseCoefficients, NativeCoefficients> originalCoefficientMatrix;
    linalg::VectorX originalRhs;  // 施加指定位移约束前的完整 b

    std::vector<std::optional<double>> prescribedValues;  // 待施加的位移边界条件
    std::vector<AnalysisElement> elementDefinitions;
    std::shared_ptr<const KinematicDofs> kinematicDofs;
};
