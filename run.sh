#!/bin/sh
# Build (if needed) and run Linux Keyboards (native C++/QtQuick binary)
set -e
cd "$(dirname "$0")"
if [ ! -x app/build/linux-keyboards ]; then
    echo "linux-keyboards: building (first run only)..." >&2
    cmake -S app -B app/build -DCMAKE_BUILD_TYPE=Release >/dev/null
    cmake --build app/build -j"$(nproc)" >/dev/null
fi
exec app/build/linux-keyboards "$@"
