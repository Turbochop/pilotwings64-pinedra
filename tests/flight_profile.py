"""Compare MiSTer flight traces by flight age, including 30 fps runs."""
from pathlib import Path
import argparse
import csv
import math
import statistics
import struct

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("folder", type=Path, help="folder of .profile logs")
parser.add_argument("reference", type=Path, help="matched stock 4:3 flight probe log")
parser.add_argument("--msaa", type=int, choices=[0, 2], help="expected samples for an explicit override")
args = parser.parse_args()


def lines(path):
    return [line.split() for line in path.read_text().splitlines() if line.strip()]


def path_points(data):
    if not any(v[0] == "Profile" and v[-2:] == ["0", "0"] for v in data):
        raise ValueError("Incomplete run or renderer error")
    points = [v[1:] for v in data if v[0] == "Path"]
    if len(points) != 900 or any(int(v[0]) != int(points[0][0]) + i for i, v in enumerate(points)):
        raise ValueError("Missing guest update")
    return points


def as_float(bits):
    return struct.unpack(">f", bytes.fromhex(bits))[0]


def compare(path, ref):
    data = lines(path)
    points = path_points(data)
    wide = any("1280x720" in row for row in data)
    xga = any("1024x768" in row for row in data)
    if xga and ["Viewport", "0", "0", "1024", "768"] not in data:
        raise ValueError(f"Unexpected 4:3 viewport in {path}")
    samples = args.msaa if args.msaa is not None else (0 if wide or xga else None)
    if samples is not None and not any(
        v == ["MSAA", "enabled", str(int(samples > 0)), "samples", str(samples)] or
        (v[0] == "Display" and f"MSAA {samples} samples" in " ".join(v)) for v in data):
        raise ValueError(f"Check multisampling in {path}")
    for i, (point, base) in enumerate(zip(points, ref)):
        if point[1:4] != base[1:4] or point[5] != base[5] or not math.isclose(
            as_float(point[4]), as_float(base[4]) * (4/3 if wide else 1), rel_tol=1e-5
        ):
            raise ValueError(f"Unexpected flight position or frustum in {path}, update {i}")

    step = 2 if any(v[:2] == ["720p", "30"] or
                    (v[0] == "Display" and v[3] == "30") for v in data) else 1
    start = int(points[0][0])
    draws = [v for v in data if v[0] == "Render" and int(v[1]) >= start and float(v[3])]
    omitted = [int(v[1]) - start for v in data if v[0] == "Omitted"]
    if omitted and (step != 1 or min(omitted) <= 0 or max(omitted) >= 900 or
                    omitted != sorted(set(omitted)) or
                    any(b - a == 3 for a, b in zip(omitted, omitted[3:]))):
        raise ValueError(f"Invalid skipped flight images in {path}")
    expected = [i for i in range(0, 900, step) if i not in omitted]
    if [int(v[1]) - start for v in draws] != expected or any(v[2] != "5" for v in draws):
        raise ValueError(f"Unexpected presentation cadence in {path}")
    opening = [v for v in draws if int(v[1]) - start < 300]
    for section, records in (("flight", draws), ("opening", opening), ("later", draws[len(opening):])):
        times = [float(v[3]) for v in records]
        ms = sorted((b-a)*1000 for a, b in zip(times, times[1:]))
        yield [path.stem, section, len(records), round(1000/statistics.mean(ms), 3),
               round(statistics.median(ms), 3), round(ms[math.ceil(.95*len(ms))-1], 3),
               round(ms[-1], 3), sum(t > 25 * step for t in ms), sum(t > 40 for t in ms),
               round(statistics.mean(int(v[5]) for v in records), 1), max(int(v[4]) for v in records)]


reference = path_points(lines(args.reference))
rows = [row for p in sorted(args.folder.glob("*.profile")) for row in compare(p, reference)]
if not rows:
    raise ValueError("No flight logs")
with (args.folder / "flight.csv").open("w", newline="") as fp:
    out = csv.writer(fp)
    out.writerow(["run", "section", "draws", "fps", "median_ms", "p95_ms", "max_ms",
                  "over_1.5_periods", "over_40_ms", "mean_triangles", "max_list"])
    out.writerows(rows)
print(len(rows)//3, "runs matched all 900 positions and culling bounds")
