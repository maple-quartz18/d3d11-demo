#!/bin/sh
set -eu
cd "$(dirname "$0")"
# This override is consumed by libd3dshared.dylib's D3DRMDispatch_Init.
# It is passed only to the demo process, not written into the bottle.
export D3DMETAL_FRAMEWORK_PATH="$(pwd)/experimental/D3DMetal.framework/Versions/A/D3DMetal"
export D3DM_MTL4=1
test -f "$D3DMETAL_FRAMEWORK_PATH"
exec ./run.sh "$@"
