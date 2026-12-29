#!/bin/sh
# Arayüzü derler ve bu terminale bağlı olarak açar. Örnek: ./desktop/run.sh --demo
set -e
cd "$(dirname "$0")"
[ -f build/CMakeCache.txt ] || cmake -S . -B build >/dev/null
cmake --build build --parallel 4 --target GSMBridge >/dev/null
app=build/GSMBridge.app/Contents/MacOS/GSMBridge
[ -x "$app" ] || app=build/GSMBridge
exec "$app" "$@"
