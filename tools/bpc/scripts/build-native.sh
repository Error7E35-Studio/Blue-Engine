#!/bin/sh
# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.

# Native BPC-only build, tests, staging and GUI smoke check. Never builds Engine.
set -eu
if [ "$#" -gt 3 ]; then
    echo "usage: build-native.sh [QT_PREFIX] [BUILD_DIR] [OUTPUT_DIR]" >&2
    exit 2
fi
task_source=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
task_system=$(uname -s)
case "$task_system" in Linux|Darwin) ;; *) echo "requires Linux or macOS" >&2; exit 1 ;; esac
task_arch=$(uname -m)
task_qt=${1:-${QTDIR:-}}
if [ -z "$task_qt" ] && [ "$task_system" = Darwin ] && command -v brew >/dev/null 2>&1; then
    task_qt=$(brew --prefix qt@5)
fi
task_build=${2:-"$task_source/build/bpc-$task_system-$task_arch"}
task_output=${3:-"$task_source/build/bpc-packages-$task_system-$task_arch"}
set -- -S "$task_source/tools/bpc" -B "$task_build" -DCMAKE_BUILD_TYPE=Release
if [ -n "$task_qt" ]; then set -- "$@" "-DCMAKE_PREFIX_PATH=$task_qt"; fi
if [ "$task_system" = Darwin ]; then
    # Keep Apple Silicon and Intel packages explicit even under multi-arch SDKs.
    case "$task_arch" in arm64|x86_64) ;; *) echo "unknown macOS architecture: $task_arch" >&2; exit 1 ;; esac
    set -- "$@" "-DCMAKE_OSX_ARCHITECTURES=$task_arch"
fi
cmake "$@"
cmake --build "$task_build" --config Release --parallel 4
ctest --test-dir "$task_build" -C Release --output-on-failure
sh "$task_source/tools/bpc/scripts/package-unix.sh" "$task_build" "$task_output" "$task_qt"
task_stage="$task_output/$(cat "$task_build/bpc-package-name.txt")"
if [ "$task_system" = Darwin ]; then
    task_gui="$task_stage/BPC.app/Contents/MacOS/BPC"
else
    task_gui="$task_stage/bin/bpc"
fi
if [ "$task_system" = Linux ] && [ -z "${DISPLAY:-}" ] && [ -z "${WAYLAND_DISPLAY:-}" ]; then
    if ! command -v xvfb-run >/dev/null 2>&1; then
        echo "GUI check requires a desktop session or xvfb-run" >&2
        exit 1
    fi
    xvfb-run -a python3 "$task_source/tools/bpc/tests/native_smoke.py" --cli "$task_stage/bin/bpc-cli" --gui "$task_gui" --preview "$task_build/native-preview.png"
else
    python3 "$task_source/tools/bpc/tests/native_smoke.py" --cli "$task_stage/bin/bpc-cli" --gui "$task_gui" --preview "$task_build/native-preview.png"
fi
printf '\nBPC-only native verification completed. Logs: %s/Testing/Temporary/LastTest.log\nPreview: %s/native-preview.png\nPackage: %s\n' "$task_build" "$task_build" "$task_stage"
