#include "NonlinearStaticSolver.h"
#include "KinematicDofs.h"
#include "SparseSystemSolver.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

AnalysisContext::AnalysisContext(const NonlinearStaticProblem &problem)
    : elementStates(problem.elements, problem.kinematicDofs ? problem.kinematicDofs->physicalSize() : problem.loads.size()),
      kinematicDofs(problem.kinematicDofs), displacements(problem.loads.size(), 0.0),
      appliedLoads(problem.loads.size(), 0.0), internalForces(problem.loads.size(), 0.0),
      prescribedDisplacements(problem.prescribedDisplacements) {
    if (problem.elements.empty() || problem.loads.empty() || prescribedDisplacements.size() != problem.loads.size() ||
        (kinematicDofs && kinematicDofs->independentSize() != problem.loads.size()))
        throw std::invalid_argument("Invalid nonlinear static problem");
    // 初始约束为零, 目标非零位移随首个历程施加
    for (auto &value : prescribedDisplacements)
        if (value)
            value = 0.0;
}

NonlinearStaticResult NonlinearStaticSolver::solve(AnalysisContext &context, const linalg::VectorX &targetLoads,
                                                   const std::vector<std::optional<double>> &targetDisplacements,
                                                   const NonlinearStaticOptions &options) const {
    const auto &kinematic = context.kinematicDofs;
    const auto n = kinematic ? kinematic->independentSize() : context.elementStates.dofCount();
    if (targetLoads.size() != n || targetDisplacements.size() != n || context.displacements.size() != n ||
        context.appliedLoads.size() != n || context.internalForces.size() != n || context.prescribedDisplacements.size() != n ||
        !std::isfinite(options.duration) ||
        options.duration <= 0.0 || !std::isfinite(options.initialIncrement) || options.initialIncrement <= 0.0 ||
        options.initialIncrement > 1.0 || !std::isfinite(options.minimumIncrement) || options.minimumIncrement <= 0.0 ||
        options.minimumIncrement > options.initialIncrement || options.maxIterations == 0 ||
        !std::isfinite(options.relativeTolerance) || options.relativeTolerance < 0.0 || !std::isfinite(options.absoluteTolerance) ||
        options.absoluteTolerance <= 0.0 || !std::isfinite(context.time) || !std::isfinite(context.time + options.duration) ||
        context.time + options.duration <= context.time)
        throw std::invalid_argument("Invalid nonlinear solver dimensions or options");
    std::vector<std::size_t> free;
    auto startLoads = context.appliedLoads;
    auto startBoundary = context.prescribedDisplacements;
    for (std::size_t i = 0; i < n; ++i) {
        if (!std::isfinite(targetLoads[i]) || !std::isfinite(context.appliedLoads[i]) || !std::isfinite(context.displacements[i]) ||
            (targetDisplacements[i] && !std::isfinite(*targetDisplacements[i])) ||
            (context.prescribedDisplacements[i] && !std::isfinite(*context.prescribedDisplacements[i])))
            throw std::invalid_argument("Invalid loading or prescribed displacement");
        if (!targetDisplacements[i]) {
            free.push_back(i);
            // 解除约束时，先用旧反力维持平衡，再随本步增量卸除。
            if (startBoundary[i])
                startLoads[i] = context.internalForces[i];
            startBoundary[i].reset();
        } else if (!startBoundary[i]) {
            startBoundary[i] = context.displacements[i];
        }
    }
    const double startTime = context.time;
    NonlinearStaticResult result;
    const auto recordFrame = [&] {
        DisplacementFrame frame{context.time, {}};
        if (options.fields.displacement)
            frame.displacements = kinematic ? kinematic->expandDisplacements(context.displacements) : context.displacements;
        if (options.fields.rotation)
            frame.rotations = kinematic ? kinematic->referenceRotations(context.displacements, false) : linalg::VectorX(n, 0.0);
        if (options.fields.reaction || options.fields.reactionMoment) {
            linalg::VectorX reactions(n, 0.0);
            for (std::size_t i = 0; i < n; ++i)
                if (context.prescribedDisplacements[i])
                    reactions[i] = context.internalForces[i] - context.appliedLoads[i];
            if (options.fields.reactionMoment)
                frame.reactionMoments = kinematic ? kinematic->referenceRotations(reactions, true) : linalg::VectorX(n, 0.0);
            if (options.fields.reaction)
                frame.reactions = kinematic ? kinematic->expandReactions(reactions) : std::move(reactions);
        }
        if (options.fields.material())
            result.materialFrames.push_back(context.elementStates.snapshot(context.time, options.fields));
        result.frames.push_back(std::move(frame));
    };
    const bool outputEnabled = options.outputFrequency != 0 && options.fields.any();
    if (outputEnabled)
        recordFrame();
    std::size_t incrementNumber = 0;
    const bool useSparse = options.matrixStorage == linalg::MatrixStorage::Sparse;
    linalg::MatrixX denseTangent(0, 0);
    auto sparseTangent = useSparse ? context.elementStates.makeSparseTangent() : linalg::SparseMatrixX{};
    std::optional<linalg::SparseSystemSolver> sparseFactor;
    double fraction = 0.0, increment = options.initialIncrement;
    while (fraction < 1.0) {
        double next = std::min(1.0, fraction + increment);
        if (1.0 - next < 32.0 * std::numeric_limits<double>::epsilon())
            next = 1.0;
        if (next <= fraction)
            throw std::runtime_error("Nonlinear increment cannot advance");
        if (startTime + next * options.duration <= context.time)
            throw std::runtime_error("Nonlinear pseudo time increment cannot advance");
        auto u = context.displacements;
        auto loads = startLoads;
        auto boundary = startBoundary;
        for (std::size_t i = 0; i < n; ++i) {
            loads[i] += next * (targetLoads[i] - startLoads[i]);
            if (boundary[i]) {
                boundary[i] = *startBoundary[i] + next * (*targetDisplacements[i] - *startBoundary[i]);
                u[i] = *boundary[i];
            }
        }
        linalg::VectorX internal;
        bool converged = false;
        try {
            for (std::size_t iteration = 0; iteration <= options.maxIterations; ++iteration) {
                if (kinematic)
                    context.elementStates.updateTrial(kinematic->expandDisplacements(u), (next - fraction) * options.duration);
                else
                    context.elementStates.updateTrial(u, (next - fraction) * options.duration);
                if (useSparse)
                    context.elementStates.assemble(internal, sparseTangent);
                else
                    context.elementStates.assemble(internal, denseTangent);
                if (kinematic)
                    internal = kinematic->projectForces(internal);
                double residualNorm = 0.0, scale = 0.0;
                for (auto i : free) {
                    if (!std::isfinite(internal[i]))
                        throw std::runtime_error("Non-finite internal force");
                    residualNorm = std::max(residualNorm, std::abs(loads[i] - internal[i]));
                    scale = std::max({scale, std::abs(loads[i]), std::abs(internal[i])});
                }
                if (residualNorm <= options.absoluteTolerance + options.relativeTolerance * scale) {
                    converged = true;
                    break;
                }
                if (iteration == options.maxIterations)
                    break;
                linalg::VectorX residual(free.size());
                for (std::size_t i = 0; i < free.size(); ++i)
                    residual[i] = loads[free[i]] - internal[free[i]];
                linalg::VectorX correction;
                if (useSparse) {
                    const auto reduced = kinematic
                        ? linalg::principalSubmatrix(kinematic->projectStiffness(sparseTangent), free)
                        : linalg::principalSubmatrix(sparseTangent, free);
                    if (!sparseFactor)
                        sparseFactor.emplace(reduced, options.sparseMethod);
                    sparseFactor->factorize(reduced);
                    correction = sparseFactor->solve(residual);
                } else {
                    std::optional<linalg::MatrixX> projected;
                    if (kinematic)
                        projected = kinematic->projectStiffness(denseTangent);
                    const auto &tangent = projected ? *projected : denseTangent;
                    linalg::MatrixX reduced(free.size(), free.size());
                    for (std::size_t i = 0; i < free.size(); ++i)
                        for (std::size_t j = 0; j < free.size(); ++j)
                            reduced(i, j) = tangent(free[i], free[j]);
                    correction = linalg::solveCholesky(reduced, residual);
                }
                for (std::size_t i = 0; i < free.size(); ++i)
                    u[free[i]] += correction[i];
            }
        } catch (...) {
            context.elementStates.revert();
            throw;
        }
        if (!converged) {
            context.elementStates.revert();
            increment *= 0.5;
            ++result.cutbacks;
            if (increment < options.minimumIncrement)
                throw std::runtime_error("Nonlinear increment failed to converge at minimum increment; last converged state retained");
            continue;
        }
        context.elementStates.commit();
        context.displacements = std::move(u);
        context.appliedLoads = std::move(loads);
        context.internalForces = std::move(internal);
        context.prescribedDisplacements = std::move(boundary);
        context.time = startTime + next * options.duration;
        fraction = next;
        ++incrementNumber;
        if (outputEnabled && (incrementNumber % options.outputFrequency == 0 || fraction == 1.0))
            recordFrame();
    }
    if (!result.frames.empty() && options.fields.reaction)
        result.reactions = result.frames.back().reactions;
    return result;
}
