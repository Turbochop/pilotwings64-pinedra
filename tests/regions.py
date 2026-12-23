"""Compare decompressed data and audio in two user-supplied cartridges. No extraction."""
import collections
import hashlib
import sys
from pathlib import Path
from struct import iter_unpack, unpack_from
from crunch64 import mio0


def u32(data, offset):
    return unpack_from(">I", data, offset)[0]


def chunks(data):
    end = u32(data, 4) + 8
    p = 12
    while p < end:
        kind, n = unpack_from(">4sI", data, p)
        buf = data[p+8:p+8+n]
        assert len(buf) == n
        if kind == b"GZIP":
            kind, size = unpack_from(">4sI", buf)
            buf = bytes(mio0.decompress(buf[8:]))
            assert len(buf) == size
        if kind != b"PAD ":
            yield kind, buf
        p += n+8
    assert p == end


def scan(path, digest, table, start, seq, ctl, tbl):
    data = Path(path).read_bytes()
    assert hashlib.sha1(data).hexdigest() == digest
    archive = collections.defaultdict(list)
    (tag, directory), = chunks(data[table:start])
    assert tag == b"TABL"
    for kind, n in iter_unpack(">4sI", directory):
        raw = data[start:start+n]
        assert raw[:4] == b"FORM" and raw[8:12] == kind and u32(raw, 4)+8 == n
        archive[kind].append(tuple(chunks(raw)))
        start += n
    assert start <= seq
    assert data[seq:seq+2] == b"S1"
    archive[b"SONG"] = []
    for i in range(int.from_bytes(data[seq+2:seq+4], "big")):
        off, n = unpack_from(">II", data, seq+4+i*8)
        assert seq+off+n <= ctl
        archive[b"SONG"].append(((b"data", data[seq+off:seq+off+n]),))
    archive[b"BANK"] = [((b"data", data[ctl:tbl]),)]
    archive[b"WAVE"] = [((b"data", data[tbl:].rstrip(b"\xff")),)]
    return archive


def compare(us, jp):
    a = scan(us, "ec771aedf54ee1b214c25404fb4ec51cfd43191a", 0xde720, 0xdf5b0, 0x618b70, 0x62d460, 0x6314d0)
    b = scan(jp, "892a5472d9a6811b881d093020de81f72baeeec9", 0xdec30, 0xdfac0, 0x612bb0, 0x6274a0, 0x62b510)
    print("Type US JP same-index same-anywhere")
    for key in sorted(a.keys() | b.keys()):
        x, y = a[key], b[key]
        same = sum(p == q for p, q in zip(x, y))
        matches = sum((collections.Counter(x) & collections.Counter(y)).values())
        print(key.decode(), len(x), len(y), same, matches)
    return a, b


def details(a, b):
    for k in (b"UVMD", b"UVTX", b"UVCT", b"UPWL"):
        print(k.decode(), "changed IDs", [i for i, (x, y) in enumerate(zip(a[k], b[k])) if x != y])
    # UVAN PART consists of two words followed by 20-byte keys. The
    # final byte of each is pad12_8 (include/kernel/uv_filesystem.h).
    count = pad = 0
    for x, y in zip(a[b"UVAN"], b[b"UVAN"]):
        assert len(x) == len(y)
        for (tag, m), (tag2, n) in zip(x, y):
            assert tag == tag2 and len(m) == len(n)
            if tag == b"PART":
                count += u32(m, 0)
            for i, (p, q) in enumerate(zip(m, n)):
                if p != q:
                    assert tag == b"PART" and i >= 8 and (i-8) % 20 == 19 and i < 8+20*u32(m, 0)
                    pad += 1
    print(count, "animation keys,", pad, "different padding bytes")
    for i, (x, y) in enumerate(zip(a[b"UPWL"], b[b"UPWL"])):
        if x == y:
            continue
        assert [(t, buf) for t, buf in x if t not in (b"LEVL", b"ESND")] == [
            (t, buf) for t, buf in y if t not in (b"LEVL", b"ESND")]
        assert x[0][1][1:] == y[0][1][1:]
        def emitters(records):
            buf = dict(records)[b"ESND"]
            assert len(buf) == records[0][1][0]*120
            return collections.Counter((buf[o+88], *[round(p, 1) for p in unpack_from(">fff", buf, o+48)])
                                       for o in range(0, len(buf), 120))
        us, jp = emitters(x), emitters(y)
        print("Island", i, "emitters", sum(us.values()), sum(jp.values()),
              "JP extra (type, x, y, z) rounded to 0.1", list((jp-us).elements()))
    for kind in (b"UPWT", b"PDAT", b"SONG", b"BANK", b"WAVE"):
        assert a[kind] == b[kind], kind


if __name__ == "__main__":
    details(*compare(*sys.argv[1:]))
