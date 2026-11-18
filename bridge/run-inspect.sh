#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
export D3DMETAL_FRAMEWORK_PATH="$(pwd)/experimental-bridge/D3DMetal.framework/Versions/A/D3DMetal"
export D3DM_BRIDGE_LOG="$(pwd)/bridge/captured-commands.txt"
export D3DM_MTL4=1
exec ./run.sh --seconds 4 --output bridge/inspect
