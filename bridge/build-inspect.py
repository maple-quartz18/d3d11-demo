#!/usr/bin/env python3
"""Prepare a separately loadable diagnostic bridge framework."""
import hashlib
from pathlib import Path
import shutil
import struct
import subprocess

root = Path(__file__).resolve().parents[1]
src = root / "experimental/D3DMetal.framework"
dest = root / "experimental-bridge/D3DMetal.framework"
if dest.exists():
    raise SystemExit("Destination exists; inspect before rebuilding")
binary = (src / "Versions/A/D3DMetal").read_bytes()
if hashlib.sha256(binary).hexdigest() != "787acf7965b678a606575265ea6307009292841ff0a2ff538b2851361b61298d":
    raise SystemExit("API-gate framework hash mismatch")
helper = root / "bridge/libinspect.dylib"
subprocess.run(["clang", "-arch", "x86_64", "-dynamiclib", "-O1", "-g", "-Wall", "-Wextra",
                str(root / "bridge/inspect.c"), str(root / "bridge/compute.m"),
                "-framework", "Foundation", "-framework", "Metal", "-o", str(helper)], check=True)
subprocess.run(["codesign", "--force", "--sign", "-", str(helper)], check=True)
data = bytearray(binary)
ncmds, sizeofcmds = struct.unpack_from("<II", data, 16)
offset = 32
first_section = len(data)
for _ in range(ncmds):
    cmd, size = struct.unpack_from("<II", data, offset)
    if cmd == 0x19:  # LC_SEGMENT_64
        nsects = struct.unpack_from("<I", data, offset+64)[0]
        for k in range(nsects):
            at = offset + 72 + k*80
            fileoff = struct.unpack_from("<I", data, at+48)[0]
            if fileoff: first_section = min(first_section, fileoff)
    offset += size
assert offset == 32+sizeofcmds
name = str(helper).encode()+b"\0"
newsize = (24+len(name)+7)&~7
if offset+newsize > first_section or any(data[offset:offset+newsize]):
    raise SystemExit("Not enough Mach-O header padding")
load = struct.pack("<IIIIII", 0xc, newsize, 24, 0, 0x10000, 0x10000) + name
data[offset:offset+newsize] = load.ljust(newsize, b"\0")
struct.pack_into("<II", data, 16, ncmds+1, sizeofcmds+newsize)
shutil.copytree(src, dest, symlinks=True)
(dest / "Versions/A/D3DMetal").write_bytes(data)
subprocess.run(["codesign", "--force", "--sign", "-", str(dest)], check=True)
subprocess.run(["codesign", "--verify", str(dest)], check=True)
print(dest)
