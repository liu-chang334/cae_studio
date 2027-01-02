"""Exercise the actual desktop executable in a new process for each operation."""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

exe, examples, fixtures = map(Path, sys.argv[1:])


def check(path, code, force=False):
    mode = "--check-project" if force else "--check-recovery"
    before = path.read_bytes()
    result = subprocess.run([exe, mode, path], cwd=path.parent, timeout=75)
    print(mode, path.name, "actual", result.returncode, "expected", code, flush=True)
    if result.returncode != code or before != path.read_bytes():
        raise RuntimeError(f"Unexpected status or write for {mode} {path}")


with tempfile.TemporaryDirectory(prefix="study-") as temp:
    root = Path(temp)
    for name in "AB":
        for path, version in [(examples / f"{name}.caeproj", 1), (fixtures / f"{name}-v2.caeproj", 2)]:
            if json.loads(path.read_bytes())["version"] != version:
                raise ValueError("wrong historical fixture")
            copy = Path(shutil.copyfile(path, root / path.name))
            check(copy, 15)
            check(copy, 0, True)
    results = {}
    for name in "CD":
        src = examples / name / f"{name}.caeproj"
        project = json.loads(src.read_bytes())
        if project["version"] != 3:
            raise ValueError("expected a v3 example")
        result = src.parent / project["result"]["file"]
        results[name] = result
        path = Path(shutil.copyfile(src, root / src.name))
        check(path, 15)
        shutil.copyfile(result, root / result.name)
        check(path, 0)
        check(path, 0, True)
        if (root / result.name).read_bytes() != result.read_bytes():
            raise RuntimeError("self-check changed saved result")

    path = root / "C.caeproj"
    companion = root / results["C"].name
    for data in (results["D"].read_bytes(), b"truncated"):
        companion.write_bytes(data)
        check(path, 15)
        check(path, 0, True)
    shutil.copyfile(results["C"], companion)
    project = json.loads(path.read_bytes())
    next(c for c in project["conditions"] if c["name"] == "P-X")["pressure"] += 0.5
    path.write_text(json.dumps(project), encoding="utf-8")
    check(path, 15)
    check(path, 0, True)
    print("Separate processes verified v1/v2/v3, missing, swapped, truncated and stale results")
