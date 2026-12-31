#!/usr/bin/env python3
"""Build the native ARM program against the exact US decompilation."""
from pathlib import Path
import argparse
import concurrent.futures
import gzip
import hashlib
import io
import os
import subprocess
import sys
import tarfile
from prepare import read_cart, US

ROOT = Path(__file__).resolve().parent
WORK = ROOT / "local"
REV = "4104217140bf8d51d9d5075f97e527a69367261f"
URL = "https://github.com/n64decomp/pw64.git"
VERSION = "0.1.3"


def run(*args, cwd=ROOT, **kwargs):
    subprocess.run(args, check=True, cwd=cwd, **kwargs)


def decomp(args):
    if args.decomp:
        tree = args.decomp.resolve()
    else:
        tree = WORK / "pw64"
        if not tree.exists():
            run("git", "clone", "--no-checkout", URL, tree)
            run("git", "checkout", "--detach", REV, cwd=tree)
        run("git", "submodule", "update", "--init", "--recursive", cwd=tree)
        cart = read_cart(args.rom)
        base = tree / "baserom.us.z64"
        if not base.exists():
            base.write_bytes(cart)
        if base.read_bytes() != cart:
            raise SystemExit("Different base image already present")
        run("make", "dependencies", cwd=tree)
        if not (tree / "build/pilotwings64.us.ld").exists():
            run("make", "extract", "VERSION=us", cwd=tree)
        run("make", "verify", "VERSION=us", "-j" + str(args.jobs), cwd=tree)
    if subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=tree).decode().strip() != REV:
        raise SystemExit("Wrong pw64 commit")
    for name in ("baserom.us.z64", "build/pilotwings64.us.z64"):
        if hashlib.sha256((tree / name).read_bytes()).hexdigest() != US:
            raise SystemExit("The US build must match the cartridge byte for byte")
    if (tree / "LICENSE").read_bytes().replace(b"\r\n", b"\n") != (ROOT / "LICENSE-pw64.txt").read_bytes().replace(b"\r\n", b"\n"):
        raise SystemExit("Unexpected upstream licence")
    return tree


def package(binary):
    if binary[:6] != b"\x7fELF\x01\x01" or binary[18:20] != b"\x28\0":
        raise SystemExit("Expected ARM ELF")
    files = {"pilotwings64": binary, "prepare.py": (ROOT / "prepare.py").read_bytes(),
             "LICENSE-pw64.txt": (ROOT / "LICENSE-pw64.txt").read_bytes()}
    dest = ROOT / "dist" / ("pilotwings64-mister-" + VERSION + ".tar.gz")
    dest.parent.mkdir(exist_ok=True)
    with gzip.GzipFile(filename="", mode="wb", fileobj=dest.open("wb"), mtime=0) as gz:
        with tarfile.open(fileobj=gz, mode="w") as tar:
            for name, content in files.items():
                info = tarfile.TarInfo(name)
                info.mode = 0o755 if name == "pilotwings64" else 0o644
                info.size = len(content)
                tar.addfile(info, io.BytesIO(content))
    with tarfile.open(dest) as tar:
        if {x.name: tar.extractfile(x).read() for x in tar} != files:
            raise SystemExit("Package mismatch")
    print(hashlib.sha256(dest.read_bytes()).hexdigest(), dest)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    src = parser.add_mutually_exclusive_group(required=True)
    src.add_argument("--rom", type=Path, help="US cartridge dump (build pinned pw64)")
    src.add_argument("--decomp", type=Path, help="existing, verified pw64 checkout with US ELF")
    parser.add_argument("--cc", default="arm-linux-gnueabihf-gcc")
    parser.add_argument("--strip", default="arm-linux-gnueabihf-strip")
    parser.add_argument("--nm", default="mips-linux-gnu-nm")
    parser.add_argument("--include", required=True, type=Path)
    parser.add_argument("--libs", required=True, type=Path)
    parser.add_argument("-j", "--jobs", type=int, default=4)
    args = parser.parse_args()
    WORK.mkdir(exist_ok=True)
    tree = decomp(args)
    run(sys.executable, "generate.py", env=dict(os.environ, PW64_DECOMP=str(tree), PW64_NM=args.nm))
    flags = ["-std=gnu11", "-ffp-contract=off", "-fno-strict-aliasing", "-mcpu=cortex-a9",
             "-mfloat-abi=hard", "-mfpu=neon", "-O1", "-I.", "-I" + str(args.include.resolve()), "-pthread"]

    def compile_unit(unit):
        obj = unit.with_suffix(".o")
        run(args.cc, *flags, "-c", unit, "-o", obj)
        return obj

    # Keep the same link order as the MiSTer verification build.
    parts = [WORK / "dispatch.c"] + sorted(WORK.glob("part*.c"))
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        objs = list(pool.map(compile_unit, parts))
    libs = args.libs.resolve()
    run(args.cc, *flags, "-O2", "-Wall", "native.c", *objs, libs / "libGL.so.1",
        libs / "libSDL2-2.0.so.0", "-lm", "-o", WORK / "pilotwings64")
    run(args.strip, "--strip-all", WORK / "pilotwings64")
    package((WORK / "pilotwings64").read_bytes())


if __name__ == "__main__":
    main()
