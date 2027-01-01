"""Expand the custom MiSTer art for the native compiler, without cartridge data."""
import json
import struct
import zlib


def generate(directory, target):
    hud = zlib.decompress((directory / "hud.z").read_bytes())
    assert len(hud) == 80*77*4 + 10*10*4 + 30*40*8 + 8*4096*2
    meta, data = zlib.decompress((directory / "panels.z").read_bytes()).split(b"\n", 1)
    meta = json.loads(meta)
    assert len(meta["positions"]) == len(meta["sizes"]) == 7
    offsets, runs, starts, pixels = {}, [], [0], bytearray()
    pos = 0
    for size in meta["sizes"]:
        end = pos + size
        while pos < end:
            start, count = struct.unpack_from("<II", data, pos)
            assert count and start + count <= 640 * 480
            pos += 8
            block = data[pos:pos+4*count]
            if block not in offsets:
                offsets[block] = len(pixels)
                pixels.extend(block)
            runs.append((start, count, offsets[block]))
            pos += 4*count
        assert pos == end
        starts.append(len(runs))
    assert len(data) - pos == (30*136*32 + 128*128)*4
    # Row deduplication keeps the seven identical controllers out of the
    # executable six times. A change of event only needs different callouts.
    with target.open("w", encoding="ascii", newline="\n") as f:
        def blob(name, raw):
            f.write("static const unsigned char %s[] = {\n" % name)
            for i in range(0, len(raw), 64):
                f.write(",".join(map(str, raw[i:i+64])) + ",\n")
            f.write("};\n")

        def row(values):
            return "{" + ",".join(map(str, values)) + "}"

        def table(name, cols, values):
            f.write("static const unsigned %s[][%d] = {\n" % (name, cols))
            for entry in values:
                assert len(entry) == cols
                f.write(row(entry) + ",\n")
            f.write("};\n")

        blob("hud_sprite", hud)
        blob("panel_rgba", pixels)
        blob("eye_rgba", data[pos:-65536])
        blob("ear_rgba", data[-65536:])
        table("panel_runs", 3, runs)
        f.write("static const unsigned panel_first[]=" + row(starts) + ";\n")
        for dest, src in meta["tiles"]:
            assert all(0 <= v < 320*232 and v % 320 <= 312 for v in (dest, src))
        table("bg_tiles", 2, meta["tiles"])
        table("captions", 4, ((i, *label) for i, page in enumerate(meta["positions"]) for label in page))
