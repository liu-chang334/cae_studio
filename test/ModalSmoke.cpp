#include "AbaqusInpReader.h"
#include "AnalysisProblemBuilder.h"
#include "FEModel.h"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void checkTetrahedron(const std::vector<NaturalMode> &modes) {
    // 单位直角四面体仅保留 3x,3y,4x,4y,4z。自由块 K 为对角阵，
    // 同方向的一致质量子块为 [2,1;1,2]/20，z 方向只保留一个自由度。
    const double expected[] = {2000.0 / 3, 2000 * (1 - 1 / std::sqrt(3.0)), 2000, 2000, 2000 * (1 + 1 / std::sqrt(3.0))};
    const double stiffness[] = {100, 200, 100, 100, 200};
    const int dofs[] = {6, 7, 9, 10, 11};
    for (std::size_t i = 0; i < modes.size(); ++i) {
        const auto &u = modes[i].displacements;
        const double omega = modes[i].frequency * 2 * std::acos(-1.0);
        const double lambda = omega * omega;
        if (u.size() != 12 || !std::isfinite(lambda) || std::abs(lambda - expected[i]) > 1e-8)
            throw std::runtime_error("Incorrect analytical frequency");
        for (int d : {0, 1, 2, 3, 4, 5, 8})
            if (u[d] != 0.0)
                throw std::runtime_error("Constrained DOF moved");
        const double mu[] = {(2 * u[6] + u[9]) / 20, (2 * u[7] + u[10]) / 20, (u[6] + 2 * u[9]) / 20,
                             (u[7] + 2 * u[10]) / 20, u[11] / 10};
        for (int d = 0; d < 5; ++d)
            if (std::abs(stiffness[d] * u[dofs[d]] - lambda * mu[d]) > 1e-8)
                throw std::runtime_error("Large eigenpair residual");
        for (std::size_t j = 0; j <= i; ++j) {
            double dot = 0.0;
            for (int d = 0; d < 5; ++d)
                dot += modes[j].displacements[dofs[d]] * mu[d];
            if (std::abs(dot - (i == j ? 1.0 : 0.0)) > 1e-10)
                throw std::runtime_error("Mode shapes are not mass orthonormal");
        }
    }
}
}  // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::invalid_argument("Expected modal INP path");
        const auto input = AbaqusInpReader{}.read(argv[1]);
        if (!input.success())
            throw std::runtime_error(input.error);
        const auto &step = input.model.steps.at(0);
        AnalysisProblemBuilder builder(input.model);
        const auto &problem = std::get<ModalProblem>(builder.build(step));
        const auto modes = solveModes(problem);
        if (modes.size() != 5 || !step.output.fields.displacement || step.output.fields.material() || step.name != "MODES")
            throw std::runtime_error("Expected five mode shapes");
        if (input.model.mesh.nodes.size() == 4) {
            checkTetrahedron(modes);
            auto partial = problem;
            for (std::size_t count = 1; count < modes.size(); ++count) {
                partial.modeCount = count;
                const auto subset = solveModes(partial);
                if (subset.size() != count)
                    throw std::runtime_error("Wrong number of low modes");
                checkTetrahedron(subset);
            }
        }
        for (const auto &mode : modes)
            std::cout << mode.frequency << " Hz\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
