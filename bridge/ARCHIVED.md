# D3D11 → Metal 4 实验桥：已暂停封存

封存日期：2026-11-18。

本实验桥已暂停，不再作为日常运行后端。现有源码、实验框架、helper、日志、回读证据和 REA bundle 均保留，未删除。

- `experimental/`：仅放开 API gate 的失败实验副本。
- `experimental-bridge/`：gate copy + `inspect.c` hook 的实验框架副本。
- `bridge/compute.m`、`bridge/inspect.c`、`bridge/libinspect.dylib` 及全部测试产物。

CrossOver 共用框架未改动，原框架 SHA-256：

```text
a64950e8324cec32c9a442daa1fafd03823bd199fdd84fee5c73679b5fe86660
```

封存时未运行游戏或 demo；未发现 `BeastSaga.exe`、`d3d11-demo.exe` 残留进程。

## 已知结果

- 普通图形、资源复制／上传、同步、深度清除和基础 HS/DS 独立 GPU 回读通过。
- 基础 HS/DS：176 个用例、2,469,300 次像素检查通过。
- fast/quiet 只降低诊断成本；微基准仍显著慢于原版，真实游戏 FPS 未解决。
- `D3DM_MTL4=1` 本身不能把原版 D3D11 自动切换到 Metal 4；成功路径依赖 gate copy、旧命令 hook 和有限 MDE/MPL 转译。
- 只读同步审计见 `synchronization-audit-20261118.md`；没有实施屏障优化。

恢复前需重新确认 framework/helper hash、SDK、隔离测试进程和独立 API Validation 回归；不得直接替换 CrossOver 共用框架。
