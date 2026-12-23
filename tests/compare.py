"""Read local probe logs. Print timing stats or compare tick-indexed US runs."""
import math
import struct
from pathlib import Path
from statistics import mean
import sys


def rows(path, tag):
    return [line.split()[1:] for line in Path(path).read_text().splitlines()
            if line.startswith(tag + " ")]


def profile(path):
    frames = [list(map(float, r)) for r in rows(path, "P") if r[1] == "5"]
    summary, = rows(path, "Profile")
    assert summary[2:] == ["0", "0"] and len(frames) == 900, summary
    print(path, "first", frames[0][2], "ms, peak RSS", summary[1], "KiB")
    frames = frames[1:]  # Exclude the setup-to-flight cut, reported above.
    spans = sorted(r[2] for r in frames)
    print("mean p95 p99 max >20ms pre-present draw swap triangles arena")
    print(round(mean(spans), 4),
          *(spans[math.ceil(len(spans)*p)-1] for p in (.95, .99, 1)),
          sum(t > 20 for t in spans),
          *(round(mean(r[i] for r in frames), 4) for i in (3, 5, 6, 7)),
          int(max(r[10] for r in frames)))
    return [int(r[7]) for r in frames]


def value(raw):
    return struct.unpack(">f", bytes.fromhex(raw))[0]


def position(row):
    return [value(x) for x in row[26:29]]


def flight(base, first, repeat):
    old, new, again = [rows(x, "T") for x in (base, first, repeat)]
    assert len(old) == len(new) == 3164 and new == again, "length or repeatability"
    changes = 0
    for a, b in zip(old, new):
        # Only the two recorder write pointers may differ on bonus events.
        if a != b:
            assert a[0] in ("3", "4", "5") and a[:30]+a[32:] == b[:30]+b[32:], (a, b)
            changes += 1
    print(len(new), "ticks, changed recorder pointers on", changes)
    for v in range(7):
        low, high = [[r for r in new if r[:2] == [str(v), hz]] for hz in ("30", "60")]
        assert len(low) == 151 and len(high) == 301
        assert position(low[0]) == position(high[0])
        for group in (low, high):
            assert all(int(r[2]) == i for i, r in enumerate(group))
            assert all(abs(value(r[9]) * int(r[1])-1) < 1e-5 for r in group[1:])
        errors = [math.dist(position(a), position(b)) for a, b in zip(low, high[::2])]
        first = next((i for i, d in enumerate(errors) if d), None)
        print(v, "first nonzero 30Hz tick", first, "5s delta", round(errors[-1], 5),
              "peak", round(max(errors), 5))


if __name__ == "__main__":
    if sys.argv[1] == "flight":
        flight(*sys.argv[2:])
    elif sys.argv[1] == "profile":
        series = [profile(p) for p in sys.argv[2:]]
        assert all(s == series[0] for s in series), "triangle sequences differ"
    else:
        raise SystemExit("flight BASE CANDIDATE REPEAT or profile LOG ...")
