#pragma once
#include "Study.h"
inline cae::Study fixtureStudy(bool pressure = false, QString end = "XMax", double magnitude = 1) {
    cae::Study s;
    auto a = s.makeRegion("Set-1", false, {"XMin"}), b = s.makeRegion("End", pressure, {end});
    s.regions = {a, b};
    cae::Condition fixed{"fix", "BC-Fixed", a.id, "fixed", true, {0., 0., 0.}};
    cae::Condition drive{"drive", "Drive", b.id, pressure ? "pressure" : "displacement"};
    if (pressure)
        drive.pressure = magnitude;
    else
        drive.u[0] = .1;
    s.conditions = {fixed, drive};
    return s;
}
