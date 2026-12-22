#!/usr/bin/env python3
"""Import the player's own US cartridge. Only data is needed on the MiSTer."""
import hashlib
import os
from pathlib import Path
import sys
import tempfile

US = "32e3056e854bda2e1d79ce5d050548ffcdef51003aacb0a0fd0328c70eff31b2"
PACK = "eecbf9c00aba23d68eedb4a788eb588a18b8b16d9e8f8e684f64d29b302745b5"
SIZE = 8 * 1024 * 1024


def read_cart(path):
    if path.stat().st_size != SIZE:
        raise ValueError("Expected an uncompressed 8 MiB US Pilotwings 64 cartridge")
    data = path.read_bytes()
    width = {b"\x80\x37\x12\x40": 1, b"\x37\x80\x40\x12": 2,
             b"\x40\x12\x37\x80": 4}.get(data[:4])
    if width and width > 1:
        swapped = bytearray(SIZE)
        for i in range(width):
            swapped[i::width] = data[width - 1 - i::width]
        data = bytes(swapped)
    if hashlib.sha256(data).hexdigest() != US:
        raise ValueError("Wrong cartridge or damaged dump. Use unmodified Pilotwings 64 (USA).")
    return data


def extract(cart, dest):
    # US symbol map, kernel data, app data, UV file table, filesystem and audio.
    # Leave out the boot block and both text segments.
    packed = b"PW64US01" + cart[0x49C30:0x51E30] + cart[0xD5C40:]
    if hashlib.sha256(packed).hexdigest() != PACK:
        raise ValueError("The data doesn't match this port")
    if dest.is_file() and dest.stat().st_size == len(packed) and dest.read_bytes() == packed:
        return
    with tempfile.NamedTemporaryFile(dir=dest.parent, delete=False) as f:
        tmp = Path(f.name)
    try:
        tmp.write_bytes(packed)
        if hashlib.sha256(tmp.read_bytes()).hexdigest() != PACK:
            raise ValueError("Could not verify extracted data on disk")
        os.replace(tmp, dest)
    finally:
        if tmp.exists():
            tmp.unlink()


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("Usage: prepare.py DATA_FOLDER")
    folder = Path(sys.argv[1])
    try:
        print("Verifying Pilotwings 64 (USA)", flush=True)
        cart = read_cart(folder / "pilotwings64.rom")
        print("Preparing graphics, levels and sound", flush=True)
        extract(cart, folder / "pilotwings64.dat")
    except (OSError, ValueError) as err:
        print(str(err), flush=True)
        sys.exit(1)
