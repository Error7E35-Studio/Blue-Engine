#!/bin/sh
# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.

# Run on the destination OS after building BPC. No system installation or sudo.
set -eu
if [ "$#" -lt 2 ] || [ "$#" -gt 3 ]; then
    echo "usage: package-unix.sh BUILD_DIR OUTPUT_DIR [QT_PREFIX]" >&2
    exit 2
fi
task_build=$(CDPATH= cd -- "$1" && pwd)
mkdir -p "$2"
task_output=$(CDPATH= cd -- "$2" && pwd)
task_name=$(cat "$task_build/bpc-package-name.txt")
case "$task_name" in
    *[!A-Za-z0-9_.-]*|'') echo "invalid package identifier" >&2; exit 1 ;;
esac
case "$(uname -s):$task_name" in
    Linux:bpc-qt-linux-*|Darwin:bpc-qt-macos-*) ;;
    *) echo "package must be staged on its native operating system" >&2; exit 1 ;;
esac
task_stage="$task_output/$task_name"
# A fresh destination prevents stale frameworks/plugins from mixing builds.
if [ -e "$task_stage" ]; then
    echo "destination exists; choose a fresh OUTPUT_DIR: $task_stage" >&2
    exit 1
fi
cmake --install "$task_build" --config Release --prefix "$task_stage"
case "$(uname -s)" in
    Darwin)
        if [ "$#" -eq 3 ] && [ -n "$3" ]; then
            task_deploy="$3/bin/macdeployqt"
        else
            task_deploy=$(command -v macdeployqt || true)
        fi
        if [ ! -x "$task_deploy" ]; then
            echo "macdeployqt not found; pass the matching Qt 5.15 prefix" >&2
            exit 1
        fi
        "$task_deploy" "$task_stage/BPC.app" "-executable=$task_stage/BPC.app/Contents/MacOS/bpc-cli" -always-overwrite
        ;;
    Linux)
        printf '%s\n' 'Requires native Qt 5.15 Core/Gui/Widgets/Xml and the Qt XCB or Wayland platform plugin.' \
            'This is a distribution-runtime package, not a bundled-glibc universal binary.' > "$task_stage/RUNTIME.txt"
        ;;
esac
tar -czf "$task_output/$task_name.tar.gz" -C "$task_output" "$task_name"
printf '%s\n' "$task_output/$task_name.tar.gz"
