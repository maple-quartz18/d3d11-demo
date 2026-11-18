#!/usr/bin/env python3
"""Export every slot of this build's EncodeCommandMap; never modify the framework."""
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess

ROOT = Path(__file__).resolve().parent
SOURCE = Path("/Applications/CrossOver Preview.app/Contents/SharedSupport/CrossOver/lib/apple_gptk/external/D3DMetal.framework/Versions/A/D3DMetal")
EXPECTED = "a64950e8324cec32c9a442daa1fafd03823bd199fdd84fee5c73679b5fe86660"
data = SOURCE.read_bytes()
digest = hashlib.sha256(data).hexdigest()
if digest != EXPECTED:
    raise SystemExit("Framework hash differs; do not reuse this build's offsets")
segments = []
offset = 32
for _ in range(struct.unpack_from("<I", data, 16)[0]):
    cmd, size = struct.unpack_from("<II", data, offset)
    if cmd == 0x19:
        vmaddr, _, fileoff, filesize = struct.unpack_from("<QQQQ", data, offset + 24)
        segments.append((vmaddr, fileoff, filesize))
    offset += size

table = next(fileoff + 0x52D980 - vmaddr for vmaddr, fileoff, filesize in segments
             if vmaddr <= 0x52D980 < vmaddr + filesize)
symbols = {}
for line in subprocess.check_output(["nm", "-n", str(SOURCE)], text=True).splitlines():
    fields = line.split(maxsplit=2)
    if len(fields) == 3 and fields[1] in ("T", "t"):
        symbols[int(fields[0], 16)] = fields[2]
addresses = [struct.unpack_from("<Q", data, table + i*8)[0] & 0xffffffff for i in range(180)]
names = subprocess.check_output(["c++filt", *[symbols.get(a, "?") for a in addresses]],
                                text=True).splitlines()
if len(names) != 180 or "?" in names:
    raise SystemExit("Incomplete decoder symbol inventory; refusing a partial command table")
# Top-level numeric switch labels: supported means at least one implemented variant,
# never complete API conformance. Detailed conditions live in source and README.
supported = set(map(int, re.findall(r"case (\d+):", (ROOT / "compute.m").read_text())))
scopes = {
    0: "空命令", 1: "viewport 数组", 2: "scissor 数组", 3: "stencil reference",
    4: "blend factors", 5: "状态重置／保留附件", 6: "颜色 MRT／深度／模板附件",
    7: "仅空 SO 绑定", 8: "颜色 RTV clear", 9: "单样本深度／模板 clear",
    10: "同值 buffer UAV clear", 11: "普通拓扑／HS-DS patch list（细分验证至3/4控制点）",
    12: "16/32-bit index buffer", 13: "通用 vertex 描述记录",
    14: "普通 VS/PS 或无GS的HS/DS mesh模拟PSO", 15: "普通 compute PSO", 16: "buffer copy",
    17: "纹理复制及窄范围深度整纹理回读", 20: "普通／HS-DS 非索引直接实例化",
    21: "普通／HS-DS 索引直接实例化，含 signed baseVertex", 22: "已跟踪 UAV 的直接 dispatch",
    25: "texture/buffer transition → 保守 MPL 全阶段屏障",
    26: "保守内部屏障", 131: "VS/HS/DS/PS/CS 参数缓冲区，draw时映射stage",
    132: "D3D11 vertex table", 133: "D3D11 raster state",
    134: "D3D11 depth/stencil state", 135: "颜色／BC／buffer 上传",
}
layouts = {
    0: "8", 1: "align8(12+24*count)", 2: "align8(12+16*count)",
    3: "16", 4: "24", 5: "24", 6: "align8(56+18*colorCount)",
    7: "16+32*count；bridge 仅 count=4", 8: "48+16*rectCount",
    9: "40+16*rectCount", 10: "64", 11: "16", 12: "32",
    13: "16+24*count", 14: "24", 15: "24", 16: "48", 17: "104",
    20: "24", 21: "32", 22: "24", 25: "48", 26: "16", 131: "32",
    132: "16+24*popcount(mask)", 133: "16", 134: "24", 135: "88",
}
rows = []
for i, (addr, name) in enumerate(zip(addresses, names)):
    group = ("共用 native 命令" if i <= 39 else "D3D12 native 命令" if i <= 62 else
             "D3D12 bundle recorder" if i <= 130 else
             "D3D11 native 命令" if i <= 136 else "D3D11 deferred recorder")
    # Other numeric switches (formats/type enums) can contain small integers:
    # only this explicit scope list identifies the bridge dispatch cases.
    active = i in supported and i in scopes
    rows.append(dict(opcode=i, address=f"0x{addr:X}", name=name, group=group,
                     bridge="有限支持" if active else "未适配",
                     command_bytes=layouts.get(i, "未解析"),
                     scope=scopes[i] if active else "bridge 明确拒绝；语义／所处层次未适配"))
payload = dict(source=str(SOURCE), sha256=digest, map_address="0x52D980",
               entries=180, notes="180 slots include D3D12 and deferred recorders, not 180 D3D11 GPU opcodes.",
               commands=rows)
(ROOT / "command-table.json").write_text(json.dumps(payload, ensure_ascii=False, indent=2)+"\n")
lines = [
    "# D3DMetal 4.0b3 完整旧命令表",
    "",
    "由 `export-command-table.py` 从安装目录原框架只读导出。SHA-256：`"+digest+"`。",
    "",
    "`EncodeCommandMap` 位于 `0x52D980`，共 **180 个槽位**。包含共用 native 命令、D3D12/bundle 和 D3D11 deferred recorder，不能将其误称为 180 条待适配的 D3D11 GPU 命令。",
    "",
    "“有限支持”仅表示 bridge 有对应分支；参数、格式及功能边界见 `README.md` 和 `graphics-batch.md`。未适配命令不跳过、不回退。",
    "本表的完整性是全部槽位的地址／符号清单；不是宣称已解析所有 180 个命令的 payload ABI。未知大小明确记为“未解析”。",
    "",
    "| opcode | 原 decoder 地址 | 符号 | 类别 | bridge | 命令字节数 | 范围 |",
    "| --- | --- | --- | --- | --- | --- | --- |",
]
for row in rows:
    lines.append(f"| {row['opcode']} | `{row['address']}` | `{row['name']}` | {row['group']} | {row['bridge']} | {row['command_bytes']} | {row['scope']} |")
(ROOT / "command-table.md").write_text("\n".join(lines)+"\n")
print(f"Exported {len(rows)} slots; bridge has {sum(r['bridge']=='有限支持' for r in rows)} finite-scope handlers")
