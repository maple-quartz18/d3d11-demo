#!/bin/sh
# Normal low-overhead launch only; no timeout, DLL overrides, or bottle changes.
set -eu
cd "$(dirname "$0")/.."
DEMO="$(pwd)"
GAME="/Volumes/LexarSSD/Bottles/WINE11/drive_c/Beast Saga/Beast Saga"
STAMP="$(date +%Y%m%d-%H%M%S)-$$"
export D3DMETAL_FRAMEWORK_PATH="$DEMO/experimental-bridge/D3DMetal.framework/Versions/A/D3DMetal"
export D3DM_BRIDGE_EXECUTE=1
export D3DM_BRIDGE_TRACE=0
export D3DM_BRIDGE_SAFE_READ=0
export D3DM_BRIDGE_TIMING=0
export D3DM_BRIDGE_TRANSLATE_LOG="$DEMO/bridge/beastsaga-fast-$STAMP-translation.log"
export D3DM_MTL4=1
export MTL_DEBUG_LAYER=0
export MTL_SHADER_VALIDATION=0
PLAYER_LOG="$DEMO/bridge/beastsaga-fast-$STAMP-player.log"
PLAYER_WIN="Z:\\Volumes\\LexarSSD\\Bottles\\wined3dmetal\\d3d11-demo\\bridge\\beastsaga-fast-$STAMP-player.log"
if [ ! -f "$GAME/BeastSaga.exe" ] || [ ! -f "$D3DMETAL_FRAMEWORK_PATH" ] || [ ! -f "$DEMO/bridge/libinspect.dylib" ]; then
    printf '%s\n' "Missing game or experimental bridge binary." >&2
    exit 1
fi
if [ -e "$D3DM_BRIDGE_TRANSLATE_LOG" ] || [ -e "$PLAYER_LOG" ]; then
    printf '%s\n' "Refusing to overwrite existing test evidence." >&2
    exit 1
fi
printf 'Bridge log: %s\nPlayer log: %s\n' "$D3DM_BRIDGE_TRANSLATE_LOG" "$PLAYER_LOG"
cd "$GAME"
exec "/Applications/CrossOver Preview.app/Contents/SharedSupport/CrossOver/bin/wine" \
    --bottle WINE11 "$GAME/BeastSaga.exe" -force-d3d11 -logFile "$PLAYER_WIN" "$@"
