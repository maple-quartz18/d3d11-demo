#!/bin/sh
set -eu
cd "$(dirname "$0")"
x86_64-w64-mingw32-g++ -std=c++17 -O2 -Wall -Wextra -municode -static \
    main.cpp -o d3d11-demo.exe -ld3d11 -ldxgi -ld3dcompiler -lole32 -luuid -lgdi32
