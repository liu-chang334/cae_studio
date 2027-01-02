#pragma once
#include "NativeProject.h"
inline NativeProject compression(double seed = 20) {
    NativeProject p;
    p.name = "Block";
    p.material = p.section = p.assigned = p.instance = p.step = p.meshed = true;
    p.jobName = "Compression";
    auto &s = p.study;
    s.elastic.poissonRatio = .3;
    s.seed = seed;
    for (int d = 0; d < 3; ++d) {
        auto axis = QString("XYZ").mid(d, 1);
        auto r = s.makeRegion("Set-" + axis + "0", false, {cae::sides[2 * d]});
        s.regions << r;
        cae::Condition c{cae::newId(), "BC-" + axis, r.id, "displacement", true};
        c.u[d] = 0.;
        s.conditions << c;
    }
    auto x = s.makeRegion("End-X", true, {"XMax"}), yz = s.makeRegion("Side-YZ", true, {"YMax", "ZMax"});
    s.regions << x << yz;
    s.conditions << cae::Condition{cae::newId(), "P-X", x.id, "pressure", false, {}, 1}
                 << cae::Condition{cae::newId(), "P-YZ", yz.id, "pressure", false, {}, 2};
    return p;
}
inline void driveEnd(NativeProject &p) {
    auto &s = p.study;
    s.conditions.removeAt(3);
    auto x = s.makeRegion("Set-X1", false, {"XMax"});
    s.regions << x;
    cae::Condition c{cae::newId(), "BC-Drive", x.id, "displacement"};
    c.u[0] = .01;
    s.conditions << c;
}
