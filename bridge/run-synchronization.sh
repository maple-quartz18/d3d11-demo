#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
export D3DMETAL_FRAMEWORK_PATH="$(pwd)/experimental-bridge/D3DMetal.framework/Versions/A/D3DMetal"
export D3DM_BRIDGE_EXECUTE=1
export D3DM_BRIDGE_TRANSLATE_LOG="${D3DM_BRIDGE_TRANSLATE_LOG:-$(pwd)/bridge/synchronization-translation.log}"
export D3DM_MTL4=1
exec ./run.sh --seconds 4 --synchronization-only --output bridge/synchronization "$@"
