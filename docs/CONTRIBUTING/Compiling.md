# Compiling

## Windows

The main [renderdoc.sln](renderdoc.sln) is a VS2015 solution. It should also compile in later VS versions, just select to update the compilers if you don't have the 2015 compilers available.

There are no external dependencies apart from the Windows SDK and any version will work, otherwise all libraries/headers needed to build are included in the git checkout.

On windows, the `Development` configuration is recommended for day-to-day dev. It's debuggable but not too slow. The `Release` configuration is then obviously what you should compile for any builds you'll send out to people or if you want to evaluate performance.

## Linux

First check that you have all of the [required dependencies](Dependencies.md#linux).

RenderDoc only supports building on 64-bit x86 linux. 32-Bit x86 and any ARM/other platforms are not supported.

Currently linux should work with gcc 5+ and clang 3.4+ as it requires C++14 compiler support. The CI builds with gcc-5.0 and clang-3.8. Within reason other compilers will be supported if the required patches are minimal. Distribution packages should be built with the `Release` CMake build type so that warnings do not trigger errors. To build just run:

```
cmake -DCMAKE_BUILD_TYPE=Debug -Bbuild -H.
make -C build
```

Configuration is available for cmake, [documented elsewhere](https://cmake.org/documentation/). You can override the compiler with environment variables `CC` and `CXX`, and there are some options you can toggle in the root CMakeLists files such as `cmake -DENABLE_GL=OFF`.

## Mac

First check that you have all of the [required dependencies](Dependencies.md#mac).

This branch includes experimental Apple Silicon support for single-frame Metal raster capture and replay. Enable the driver with `-DENABLE_METAL=ON`.

To build with make, use cmake the same way as Linux.

To build with Xcode, use the cmake Xcode generator to create the Xcode project:

```
cmake -DCMAKE_BUILD_TYPE=Debug -Bbuild -H. -GXcode
```

Building for Mac requires a C++17 compliant compiler i.e. the Xcode clang compiler.

To exercise the Metal triangle on the local desktop, build the Debug GUI and command line tools with
Metal enabled. From the repository root, with the build in `build-macos-arm64`, run:

```bash
build="$PWD/build-macos-arm64"
out="$build/validation"
mkdir -p "$out"
xcrun clang++ -std=c++17 -arch arm64 -fobjc-arc -Irenderdoc/api/app \
  util/test/demos/apple/metal_triangle.mm -framework Cocoa -framework Metal -framework QuartzCore \
  -L"$build/lib" -lrenderdoc -Wl,-rpath,@loader_path/../lib -o "$out/metal_triangle"
capture=$("$out/metal_triangle" "$out/metal_triangle")
RENDERDOC_TRIANGLE_RESULTS="$out" "$build/bin/qrenderdoc.app/Contents/MacOS/qrenderdoc" \
  --ui-script "$PWD/util/test/demos/apple/check_metal_triangle.py" "$capture"
```

The check selects the three-vertex draw in the Event Browser, reads its render target, and checks
the texture display against the expected triangle. It writes `metal-ui.json` and `metal-replay.png`
to the validation directory.

The Metal compute sample uses an explicit frame capture without a drawable. It clears an offscreen
RGBA8 texture and runs the same kernel twice, first over the top half and then over the whole image.
With the same `build` and `out` directories, run:

```bash
xcrun clang++ -std=c++17 -arch arm64 -fobjc-arc -Irenderdoc/api/app \
  util/test/demos/apple/metal_compute.mm -framework Foundation -framework Metal \
  -L"$build/lib" -lrenderdoc -Wl,-rpath,@loader_path/../lib -o "$out/metal_compute"
capture=$("$out/metal_compute" "$out/metal_compute")
RENDERDOC_COMPUTE_RESULTS="$out" "$build/bin/qrenderdoc.app/Contents/MacOS/qrenderdoc" \
  --ui-script "$PWD/util/test/demos/apple/check_metal_compute.py" "$capture"
```

The script selects both dispatches in the Event Browser and checks the output texture at each
event. The results are saved in `metal-compute-ui.json` and `metal-compute-replay.png`.

For Vulkan on Apple Silicon, install `vulkan-loader` and `molten-vk` with Homebrew. Register the
capture layer for this build with `build-macos-arm64/bin/renderdoccmd vulkanlayer --register --user`.
With `glslangValidator` available, `util/test/demos/apple/check_vulkan_triangle.sh build-macos-arm64`
captures an offscreen Vulkan draw and checks the render target after replay.

## Android

First check that you have all of the [required dependencies](Dependencies.md#android).

To build the components required to debug an Android target invoke cmake and enable `BUILD_ANDROID=On`:

```
mkdir build-android
cd build-android
cmake -DBUILD_ANDROID=On -DANDROID_ABI=armeabi-v7a ..
make
```

On Windows, you should always build Android from a bash shell - cygwin, msys2, Windows WSL, etc. Building from cmd may work but is not supported.

On windows cmake you need to specify the 'generator' type to the cmake invocation. The exact parameter will depend on your bash shell, but options are e.g. `-G "MSYS Makefiles"` or `-G "MinGW Makefiles"`, i.e.:

```
cmake -DBUILD_ANDROID=On -DANDROID_ABI=armeabi-v7a -G "MSYS Makefiles" ..
```

### Note:

With GLES programs on Android, the built-in hooking method doesn't always work. If you have trouble with crashes or problems capturing GLES programs, try enabling building with [interceptor-lib](../../renderdoc/3rdparty/interceptor-lib/README.md). **WARNING**: Building this requires a hefty dependency.

