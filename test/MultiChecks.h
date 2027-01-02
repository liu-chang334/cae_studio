#pragma once
#include "Pressure.h"
#include "StepAnalysis.h"
#include <cmath>
#include <iomanip>
#include <iostream>

inline void ensure(bool ok, const std::string &msg) {
    if (!ok)
        throw std::runtime_error(msg);
}
struct MaxError {
    double x = 0, y = 0;
    void add(double a, double ref) {
        ensure(std::isfinite(a) && std::isfinite(ref), "nonfinite result");
        if (std::abs(a - ref) >= std::abs(x - y)) {
            x = a;
            y = ref;
        }
    }
    void check(const char *field, double tol) const {
        std::cout << std::setprecision(17) << field << " actual=" << x << " ref=" << y << " abs=" << std::abs(x - y) << " tol=" << tol
                  << std::endl;
        ensure(std::abs(x - y) <= tol, field);
    }
};
inline void compare(const char *label, double actual, double ref, double tol) {
    MaxError e;
    e.add(actual, ref);
    e.check(label, tol);
}
inline void verifyCD(const FEModel &m, const StepResult &r, bool drive, bool fine) {
    const auto &mesh = m.mesh;
    ensure(mesh.nodes.size() == (fine ? 264 : 72) && mesh.elements.size() == (fine ? 150 : 30), "mesh size");
    ensure(m.steps.size() == 1 && r.frames.size() == 1 && r.fields.displacement && r.fields.reaction && r.fields.strain &&
               r.fields.stress,
           "step fields");
    auto &frame = r.frames.at(0);
    auto f = pressureForces(m, m.steps.front());
    Force F{}, M{}, R{}, T{}, lo{};
    Force expectedF{drive ? 0. : -1500., -6000, -10000}, expectedM{-160000, drive ? 500000. : 477500., drive ? -300000. : -262500.};
    Force stress{drive ? 19.8 : -1., -2, -2}, strain{};
    for (int i = 0; i < 3; ++i)
        strain[i] = (stress[i] - .3 * (stress[(i + 1) % 3] + stress[(i + 2) % 3])) / 210000.;
    double right = 0;
    MaxError U, E, S;
    for (size_t a = 0; a < mesh.nodes.size(); ++a) {
        auto &node = mesh.nodes[a];
        auto &x = node.coordinates;
        auto &v = f[node.id];
        auto rf = [&](int d) { return frame.nodal.reactions.at(3 * a + d); };
        for (int i = 0; i < 3; ++i) {
            int j = (i + 1) % 3, k = (i + 2) % 3;
            U.add(frame.nodal.displacements.at(3 * a + i), strain[i] * x[i]);
            F[i] += v[i];
            M[i] += x[j] * v[k] - x[k] * v[j];
            R[i] += rf(i);
            T[i] += x[j] * rf(k) - x[k] * rf(j);
            if (x[i] == 0)
                lo[i] += rf(i);
        }
        if (x[0] == 100)
            right += rf(0);
    }
    for (size_t e = 0; e < mesh.elements.size(); ++e) {
        auto &ip = frame.material.integrationPoints.at(e);
        ensure(ip.size() == 8, "integration points");
        for (auto &p : ip)
            for (int i = 0; i < 6; ++i) {
                E.add(p.strain[i], i < 3 ? strain[i] : 0.);
                S.add(p.stress[i], i < 3 ? stress[i] : 0.);
            }
    }
    U.check("U", 1e-10);
    E.check("E", 1e-12);
    S.check("S", 1e-6);
    for (int i = 0; i < 3; ++i) {
        compare("F", F[i], expectedF[i], 1e-7);
        compare("M", M[i], expectedM[i], 1e-7);
        compare("RFmin", lo[i], i == 0 && drive ? -29700. : -expectedF[i], 1e-5);
        compare("balance F", F[i] + R[i], 0, 1e-5);
        compare("balance M", M[i] + T[i], 0, 1e-3);
    }
    compare("RFmax", right, drive ? 29700. : 0., 1e-5);
}

inline void compareFrames(const FEModel &m, const FieldResultFrame &a, const FieldResultFrame &b) {
    MaxError u, rf, e, s;
    for (size_t j = 0; j < 3 * m.mesh.nodes.size(); ++j) {
        u.add(b.nodal.displacements.at(j), a.nodal.displacements.at(j));
        rf.add(b.nodal.reactions.at(j), a.nodal.reactions.at(j));
    }
    for (size_t j = 0; j < m.mesh.elements.size(); ++j) {
        auto &ips = a.material.integrationPoints.at(j);
        for (size_t k = 0; k < ips.size(); ++k)
            for (int i = 0; i < 6; ++i) {
                auto &ip = b.material.integrationPoints.at(j).at(k);
                s.add(ip.stress[i], ips[k].stress[i]);
                e.add(ip.strain[i], ips[k].strain[i]);
            }
    }
    u.check("U", 1e-10);
    rf.check("RF", 1e-6);
    s.check("S", 1e-7);
    e.check("E", 1e-12);
}
