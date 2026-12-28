#!/bin/bash
set -euo pipefail

if [ "$#" -lt 3 ] || [ "$#" -gt 4 ]; then
    printf '%s\n' "Usage: $0 <Unreal Metal.rdc> <native runtime.log> <output-dir> [native runtime.rgba]" >&2
    exit 2
fi

verify_dir=$(cd "$(dirname "$0")" && pwd)
build_dir=${M2_BUILD_DIR:-$(cd "$verify_dir/../../.." && pwd)}
if [ -z "${M2_BUILD_DIR:-}" ] && [ ! -d "$build_dir/bin" ] && [ -d "$verify_dir/../../../../build-macos-arm64" ]; then
    build_dir=$(cd "$verify_dir/../../../../build-macos-arm64" && pwd)
fi
qrenderdoc=${M2_QRENDERDOC:-"$build_dir/bin/qrenderdoc.app/Contents/MacOS/qrenderdoc"}
if [ ! -x "$qrenderdoc" ]; then
    printf 'Cannot run %s. Set M2_BUILD_DIR or M2_QRENDERDOC.\n' "$qrenderdoc" >&2
    exit 2
fi

mkdir -p "$3"
export M2_VERIFY_DIR="$verify_dir"
export M2_GUI_CAPTURE="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
export M2_NATIVE_LOG="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"
export M2_GUI_OUTPUT="$(cd "$3" && pwd)"
if [ "$#" -eq 4 ]; then
    export M2_NATIVE_RGBA="$(cd "$(dirname "$4")" && pwd)/$(basename "$4")"
fi

hash_paths=("$qrenderdoc")
qrenderdoc_dir=$(cd "$(dirname "$qrenderdoc")" && pwd)
for library in "$qrenderdoc_dir/../Frameworks/librenderdoc.dylib" \
               "$qrenderdoc_dir/librenderdoc.dylib" \
               "$qrenderdoc_dir/../../../../lib/librenderdoc.dylib"; do
    if [ -f "$library" ]; then
        hash_paths+=("$(cd "$(dirname "$library")" && pwd)/$(basename "$library")")
        break
    fi
done
shasum -a 256 "${hash_paths[@]}" > "$M2_GUI_OUTPUT/host.sha256"
exec "$qrenderdoc" --ui-python "$verify_dir/inspect-m2.py"
