#!/usr/bin/env python3
"""Build an isolated D3DMetal API-gate experiment; never edits CrossOver."""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parent
SOURCE = Path("/Applications/CrossOver Preview.app/Contents/SharedSupport/CrossOver/lib/apple_gptk/external/D3DMetal.framework")
EXPECTED = "a64950e8324cec32c9a442daa1fafd03823bd199fdd84fee5c73679b5fe86660"
DEST = ROOT / "experimental" / "D3DMetal.framework"
original = (SOURCE / "Versions/A/D3DMetal").read_bytes()
if hashlib.sha256(original).hexdigest() != EXPECTED:
    raise SystemExit("Source version mismatch")
if DEST.exists():
    raise SystemExit("Experiment directory already exists; inspect it before rebuilding")
# API 1 = D3D11, API 2 = D3D12. Keep the upstream D3DM_MTL4 and OS checks.
# Experiment changes API==2 to API>=1. Not a verified D3D11 Metal 4 implementation.
changes = [(0x5F676, 0x02, 0x01),   # cmp [rbx+0x58], 1
           (0x5F678, 0x94, 0x93),   # sete -> setae
           (0x5F67F, 0x85, 0x82)]   # jne -> jb
modified = bytearray(original)
assert original[0x5F673:0x5F684] == bytes.fromhex("837b58020f94834a0c00000f8596010000")
for offset, before, after in changes:
    assert modified[offset] == before
    modified[offset] = after
shutil.copytree(SOURCE, DEST, symlinks=True)
binary = DEST / "Versions/A/D3DMetal"
binary.write_bytes(modified)
subprocess.run(["codesign", "--force", "--sign", "-", str(DEST)], check=True)
subprocess.run(["codesign", "--verify", str(DEST)], check=True)
manifest = {
    "source": str(SOURCE), "source_sha256": EXPECTED,
    "experimental_binary": str(binary),
    "experimental_sha256": hashlib.sha256(binary.read_bytes()).hexdigest(),
    "changes": [{"offset": hex(o), "before": hex(b), "after": hex(a)} for o, b, a in changes],
    "status": "API gate experiment, rendering not yet verified",
}
(ROOT / "experimental/manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
print(json.dumps(manifest, indent=2))
