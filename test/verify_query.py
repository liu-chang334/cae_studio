"""Independently aggregate raw rows, ignoring displayed precision and view state."""
import csv
import math
import sys
from pathlib import Path

def read(name):
    with (Path(sys.argv[1]) / (name + ".csv")).open(encoding="utf-8", newline="") as f:
        data = list(csv.DictReader(f))
    if not data or data[0]["工况"] != '计算, "一"':
        raise ValueError("UTF-8 or CSV quoting")
    return data

def values(data, var, d, position):
    rows = [r for r in data if r["变量"] == var and r["分量"] == d and r["采样位置"] == position]
    result = {r["节点ID"]: float(r["数值"]) for r in rows}
    if len(rows) != len(result) or not result:
        raise ValueError((var, d, position))
    return result

def check(name, a, ref, tol):
    print(name, "actual", a, "ref", ref, "abs", abs(a-ref), "tol", tol)
    if not math.isfinite(a) or abs(a-ref) > tol:
        raise ValueError(name)

for name in ("B", "C", "D"):
    side = read(name + "side")
    weights = values(side, "dA", "", "节点面积权重")
    area = math.fsum(weights.values())
    check(name+" area", area, 1500 if name=="B" else 8000, 1e-7)
    u = values(side, "U", "1", "节点")
    mean = math.fsum(w * u[i] for i,w in weights.items()) / area
    check("Umean", mean, values(side, "Umean", "1", "面积加权")[""], 1e-12)
    if name == "B":
        check("B U1", mean, -0.00056124535544223, 1e-12)
    full = read(name + "all")
    xyz = [values(full,"X",d,"未变形坐标") for d in "123"]
    for key, pos in (("F", "一致节点力"), ("RF", "约束节点")):
        loads = [values(full,key,d,pos) for d in "123"]
        ref_m = {"B": (0,-22500,37500), "C": (-160000,477500,-262500), "D": (-160000,500000,-300000)}[name]
        for i, ref in enumerate(ref_m):
            j, k = (i + 1) % 3, (i + 2) % 3
            m = math.fsum(xyz[j][n]*loads[k].get(n,0)-xyz[k][n]*loads[j].get(n,0) for n in xyz[0])
            check(name+key+" moment "+str(i+1),m,ref if key=="F" else -ref,1e-7 if key=="F" else 1e-3)
            check("CSV moment",m,values(full,"M" if key=="F" else "RM",str(i+1),"压力矩 / 原点" if key=="F" else "反力矩 / 原点")[""],1e-7)
    for d, ref in zip("123", (-1500,0,0) if name=="B" else (0,-6000,-10000)):
        check(name+" F"+d, math.fsum(values(side,"F",d,"一致节点力").values()), ref, 1e-7)
        check("balance", math.fsum(values(full,"F",d,"一致节点力").values()) + math.fsum(values(full,"RF",d,"约束节点").values()), 0, 1e-5)
        check("moment", values(full,"M+RM",d,"全模型平衡")[""], 0, 1e-3)
for name,ref in (("Dleft",-29700),("Dright",29700)):
    check(name, math.fsum(values(read(name),"RF","1","约束节点").values()), ref, 1e-5)
