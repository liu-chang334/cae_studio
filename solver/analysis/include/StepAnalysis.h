#pragma once

#include "DisplacementFrame.h"
#include "ElasticResultFrame.h"
#include "LinearStaticSolver.h"

#include <string>
#include <vector>

struct FEModel;

struct FieldResultFrame {
    DisplacementFrame nodal;
    ElasticResultFrame material;
};

struct StepResult {
    std::string name;
    ResultFields fields;
    std::vector<FieldResultFrame> frames;
};

std::vector<StepResult> solveSteps(const FEModel &model, LinearStaticConstraintMethod constraintMethod,
                                  linalg::MatrixStorage storage = linalg::MatrixStorage::Sparse,
                                  linalg::SparseSolverMethod sparseMethod = linalg::SparseSolverMethod::EigenCholesky);
