#!/bin/sh
set -eu
cd "$(dirname "$0")"
exec "/Applications/CrossOver Preview.app/Contents/SharedSupport/CrossOver/bin/wine" \
    --bottle WINE11 "$(pwd)/d3d11-demo.exe" "$@"
