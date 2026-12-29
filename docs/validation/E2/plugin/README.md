# Unreal Engine 5.7.4 RenderDoc plugin on macOS

Apply the source patch to an Unreal Engine 5.7.4 source checkout. Build against
the same Engine tree and architecture as the Editor that will load the plugin.

```sh
ue_root=/absolute/path/to/UnrealEngine
renderdoc_root=/absolute/path/to/renderdoc
plugin_patch="$renderdoc_root/docs/validation/E2/plugin/ue-5.7.4-macos-renderdoc.patch"

git -C "$ue_root" apply --check "$plugin_patch"
git -C "$ue_root" apply "$plugin_patch"

"$ue_root/Engine/Build/BatchFiles/Mac/Build.sh" UnrealEditor Mac Development -architecture=arm64
```

If the project has its own Editor target, build that target with
`-Project=/absolute/path/to/Project.uproject`. An up-to-date source build can
also build the plugin with `-Module=RenderDocPlugin`.

Build the macOS RenderDoc capture library and qrenderdoc using the same
RenderDoc checkout. Launch the Editor with Metal capture enabled:

```sh
rdoc_library="$renderdoc_root/build-macos-arm64/lib/librenderdoc.dylib"
ue_editor="$ue_root/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
project=/absolute/path/to/Project.uproject

MTL_CAPTURE_ENABLED=1 RENDERDOC_METAL_CAPTURE_QUEUE=1 \
  "$ue_editor" "$project" -AttachRenderDoc "-RenderDocLibrary=$rdoc_library"
```

For a packaged RenderDoc installation, point `-RenderDocLibrary` to its
`RenderDoc.app/Contents/lib/librenderdoc.dylib`. The RenderDoc library resolves
the matching qrenderdoc executable from the build tree or app bundle.

Click the RenderDoc **Capture Frame** camera button on the Level Viewport
toolbar. The button captures the viewport it belongs to. **Option+F12** and
the editor console command `renderdoc.CaptureFrame` capture the active viewport.
Use the default single-frame settings to capture the viewport redraw.

The plugin obtains the native Metal device and graphics queue from Unreal's
RHI and drains older work on the render thread before opening the capture.
Unreal redraws the selected viewport, then the plugin submits and drains its
GPU work before ending the capture. A successful capture writes the raw
`.rdc` to the project's `Saved/RenderDocCaptures` directory and launches
qrenderdoc with that file. The Unreal log records the absolute capture path.

For automated replay validation, append
`-RenderDocUIScript=/absolute/path/to/inspect.py`. qrenderdoc receives the
script with `--ui-python` in the same launch as the new capture.

This path captures the primary Metal graphics queue through Apple's GPU Trace
document destination. The Editor's Capture PIE startup command requires the
legacy frame-trigger path. For Metal, enter PIE and capture from the viewport.
