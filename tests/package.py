"""Check the locally built release and extractor in a private temporary directory."""
import hashlib
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile

archive, cartridge = map(Path, sys.argv[1:])
root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root))
from prepare import read_cart, PACK

cart = read_cart(cartridge)
with tempfile.TemporaryDirectory() as temp, tarfile.open(archive) as package:
    base = Path(temp)
    names = ["LICENSE-pw64.txt", "pilotwings64", "prepare.py"]
    assert sorted(package.getnames()) == names
    for name in names:
        assert package.getmember(name).isfile()
        binary = package.extractfile(name).read()
        if name == "pilotwings64":
            assert binary == (root / "local" / name).read_bytes()
            assert binary[18:20] == b"\x28\x00"
            assert package.getmember(name).mode & 0o111
        else:
            assert binary == (root / name).read_bytes()
            (base / name).write_bytes(binary)
    data = base / "pilotwings64.dat"
    save = base / "pilot-full.eep"
    fixture = bytes(range(130))*4
    save.write_bytes(fixture)
    def run(valid):
        p = subprocess.run([sys.executable, base/"prepare.py", base], capture_output=True)
        assert (p.returncode == 0) == valid, p.stderr
        assert save.read_bytes() == fixture
        if valid:
            assert hashlib.sha256(data.read_bytes()).hexdigest() == PACK
    src = base / "pilotwings64.rom"
    run(False)
    src.write_bytes(cart[:-1])
    run(False)
    src.write_bytes(cart[:512] + bytes([cart[512] ^ 1]) + cart[513:])
    run(False)
    assert not data.exists()
    for width in [1, 2, 4]:
        raw = bytearray(len(cart))
        for i in range(width):
            raw[i::width] = cart[width-1-i::width]
        src.write_bytes(raw)
        data.write_bytes(b"interrupted extraction")
        run(True)
        run(True)
    print("Package, missing, truncated, changed, all byte orders, repair, reuse and save checks passed")
