"""Compare two paired 4:3 and anamorphic runs of the 60 Hz flight probe."""
from pathlib import Path
import argparse
import csv
import math
import statistics
import struct

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("folder", type=Path, help="contains f1, a1, a2, f2 .profile files")
folder = parser.parse_args().folder


def as_float(bits):
    return struct.unpack(">f", bytes.fromhex(bits))[0]


def profile(name):
    timings, path, planes, states = {}, {}, {}, []
    passed = False
    omitted, renders = set(), {}
    for line in (folder / (name + ".profile")).read_text().splitlines():
        v = line.split()
        if not v:
            continue
        if v[0] == "Profile":
            passed = v[-2:] == ["0", "0"]
            end = int(v[1])
        if v[0] == "Frame":
            states.append((int(v[1]), v[2:]))
        if v[0] == "Omitted":
            omitted.add(int(v[1]))
        if v[0] == "Render" and float(v[3]) > 0:
            renders[int(v[1])] = (float(v[3]), int(v[5]))
        if v[0] == "P":
            timings[int(v[1])] = (int(v[2]), float(v[3]), int(v[8]))
        if v[0] == "Path":
            path[int(v[1])] = v[2:5]
            planes[int(v[1])] = tuple(map(as_float, v[5:7]))
    if not passed or not path or end != max(path) or set(path) != set(range(end - 899, end + 1)):
        raise ValueError("Incomplete run or GL error in " + name)
    # The mission screen waits on an audio cue, which may last one extra
    # update. Compare the shared menu prefix and align flights by state age.
    start = min(path)
    if start != states[-1][0] or states[-1][1][1] != "5" or states[-2][0] < 823:
        raise ValueError("Incomplete run or GL error in " + name)
    print(name, "flight starts at", start, "and ends at", end)
    def aligned(data):
        return {825 + i - start: value for i, value in data.items() if i >= start}
    trimmed = {i: value for i, value in timings.items() if i <= 822}
    if omitted:
        # Keep the same 900 updates. Charge the full interval since the
        # previous actual presentation to each draw, including skipped ticks.
        frames = sorted(i for i in renders if i >= start)
        if (not frames or frames[0] != start or set(path) - set(frames) != omitted or
                not set(frames) <= set(path) or end - frames[-1] > 3 or
                any(b - a > 4 for a, b in zip(frames, frames[1:]))):
            raise ValueError("Unexpected presentation gap in " + name)
        for a, b in zip(frames, frames[1:]):
            trimmed[825 + b - start] = (5, 1000 * (renders[b][0] - renders[a][0]), renders[b][1])
    else:
        if not all(i in timings for i in range(start+1, end+1)):
            raise ValueError("Missing presentation in " + name)
        trimmed.update(aligned(timings))
    return trimmed, aligned(path), aligned(planes), (states[:-2], [entry for i, entry in states[-2:]])


runs = {name: profile(name) for name in ("f1", "a1", "a2", "f2")}
base = runs["f1"]
for name, (timings, path, planes, states) in runs.items():
    if (path != base[1] or states != base[3] or
            {i for i in timings if i < 825} != set(range(1, 823))):
        raise ValueError("Flight positions, state transitions or frame indices differ in " + name)
    factor = 4 / 3 if name.startswith("a") else 1
    for i, (x, z) in planes.items():
        x0, z0 = base[2][i]
        if z != z0 or not math.isclose(x, x0 * factor, rel_tol=1e-5):
            raise ValueError(f"Unexpected culling planes in {name} frame {i}")

print("Matched", len(base[1]), "flight positions and channel bounds across all four runs")
sections = {"Title": (1, 281), "Menus": (282, 822), "Flight": (826, 1724),
            "Initial approach": (826, 1125), "Middle": (1126, 1425), "Late": (1426, 1724)}
with (folder / "comparison.csv").open("w", newline="") as f:
    out = csv.writer(f)
    out.writerow(["section", "run", "intervals", "fps", "median_ms", "p95_ms",
                  "max_ms", "over_25_ms", "mean_triangles"])
    for label, (lo, hi) in sections.items():
        for key in (*runs, "4:3", "Anamorphic"):
            names = [key] if key in runs else (["f1", "f2"] if key == "4:3" else ["a1", "a2"])
            samples = [runs[n][0][i] for n in names for i in range(lo, hi + 1)
                       if i < 826 or i in runs[n][0]]
            ms = sorted(t for state, t, tris in samples)
            row = [label, key, len(ms), round(1000 / statistics.mean(ms), 3),
                   round(statistics.median(ms), 3), ms[math.ceil(.95 * len(ms)) - 1],
                   ms[-1], sum(t > 25 for t in ms), round(statistics.mean(x[2] for x in samples), 1)]
            out.writerow(row)
            if key not in runs or label == "Flight":
                print(*row)
