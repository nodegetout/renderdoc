#!/bin/bash
set -euo pipefail

demo_dir=$(cd -- "$(dirname -- "$0")" && pwd)
repo_dir=$(cd -- "$demo_dir/../../../.." && pwd)
build_dir=$(cd -- "${1:-$repo_dir/build-macos-arm64}" && pwd)
output_file=${2:-$build_dir/validation/vulkan_triangle.rdc}
temp_dir=$(mktemp -d "${TMPDIR:-/tmp}/renderdoc-vulkan-triangle.XXXXXX")
trap 'rm -rf -- "$temp_dir"' EXIT

molten_prefix=$(brew --prefix molten-vk)
loader_prefix=$(brew --prefix vulkan-loader)
renderdoc_lib="$build_dir/lib/librenderdoc.dylib"
renderdoc_cmd="$build_dir/bin/renderdoccmd"

glslangValidator -V "$demo_dir/vulkan_triangle.vert" -o "$temp_dir/triangle.vert.spv"
glslangValidator -V "$demo_dir/vulkan_triangle.frag" -o "$temp_dir/triangle.frag.spv"

clang++ -std=c++17 -DVK_ENABLE_BETA_EXTENSIONS \
  -I"$molten_prefix/libexec/include" -I"$repo_dir/renderdoc/api/app" \
  "$demo_dir/vulkan_triangle.cpp" -L"$loader_prefix/lib" -Wl,-rpath,"$loader_prefix/lib" \
  -lvulkan -o "$temp_dir/vulkan_triangle"

clang++ -std=c++17 -DRENDERDOC_PLATFORM_APPLE -I"$repo_dir/renderdoc/api/replay" \
  "$demo_dir/check_vulkan_triangle.cpp" -L"$build_dir/lib" -Wl,-rpath,"$build_dir/lib" \
  -lrenderdoc -o "$temp_dir/check_vulkan_triangle"

# Use a temporary home so the capture uses normal loader discovery without changing the
# caller's existing implicit layer registrations.
mkdir "$temp_dir/home"
export HOME="$temp_dir/home"
unset XDG_DATA_HOME
"$renderdoc_cmd" vulkanlayer --register --user
"$renderdoc_cmd" capture --wait-for-exit --capture-file "$temp_dir/triangle" \
  "$temp_dir/vulkan_triangle" "$renderdoc_lib" \
  "$temp_dir/triangle.vert.spv" "$temp_dir/triangle.frag.spv"

"$temp_dir/check_vulkan_triangle" "$temp_dir/triangle_capture.rdc"
mkdir -p -- "$(dirname -- "$output_file")"
cp -- "$temp_dir/triangle_capture.rdc" "$output_file"
printf 'Saved verified capture to %s\n' "$output_file"
