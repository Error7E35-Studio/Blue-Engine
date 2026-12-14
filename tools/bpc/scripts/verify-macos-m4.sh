#!/bin/sh
# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
set -eu
if [ "$(uname -s)" != Darwin ] || [ "$(uname -m)" != arm64 ]; then
    echo "Run this on your M4 Mac in native ARM64 Terminal, without Rosetta." >&2
    exit 1
fi
task_script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
exec sh "$task_script_dir/build-native.sh" "$@"
