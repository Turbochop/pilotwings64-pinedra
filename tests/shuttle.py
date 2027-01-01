"""Exercise only the actual translated shuttle update on a range of time steps."""
import os
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
local = root / "local"
code = (local / "part20.c").read_text()
start = code.index("void pw_803358d4(void){")
stop = code.index("void pw_80335ae0(void){", start)
(local / "shuttle_step.inc").write_text(code[start:stop])
test = local / ("shuttle-test.exe" if os.name == "nt" else "shuttle-test")
subprocess.run([os.getenv("HOST_CC", "cc"), "-O2", "-std=gnu11", "-I", root, "-I", local,
                "-ffp-contract=off", Path(__file__).with_suffix(".c"), "-lm", "-o", test], check=True)
subprocess.run([test], check=True)
