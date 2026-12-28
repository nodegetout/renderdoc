# A3 Vulkan replay verification

`fixture-reference.json` was generated before A3 replay. Its SHA-256 is
`20232ab8f39b85fc9d1599582d64ef7f2d0e86bcfd40b7b8b163e8a4f5119082`.
It combines the authored input PNG, the UE 5.7.4 Editor LOD 0 export, and the
Android cook's decoded resource bytes. To regenerate it from those sources,
run `python3 generate-reference.py`. The verification tools use
Python's standard library and qrenderdoc's built-in RenderDoc bindings.

Run the GUI launcher in `../gui/` with `inspect-a3.py` and this reference. The
launcher saves the RDC to the Mac, exits the Player, and transfers the saved
capture to PLC110 for remote replay. The inspector verifies the original local
file's SHA-256, checks the exact Vulkan-bound UInt16 indices and fragment input,
and uses the post-vertex-shader buffer to confirm the projected triangles.
The selected draw must use the 128×128 viewport at the attachment origin. UE's
scene-texture extent history can allocate a larger backing texture. The
inspector records the actual allocation and samples the same subresource at
the immediately previous API event and the draw event.

The source is an unlit opaque point-sampled material in Mobile Forward.
With MobileHDR and hardware sRGB encoding disabled, UE 5.7.4
`MobileBasePassRendering.cpp` enables `OUTPUT_GAMMA_SPACE`. The base pass
applies square root to the RGB channels and writes alpha 0 for this material.
`FClearValueBinding::Black` is RGBA (0, 0, 0, 1). The reference tolerates one
RGB code value after the draw for GPU half-precision and UNorm rounding.
Clear color, alpha and sampled texture are exact. An RGB8 attachment supplies
implicit alpha 255 when exported as RGBA PNG. The five coordinates use
Vulkan's top-left image origin.

| Sample | Coordinate | Before | After RGBA8 |
| --- | --- | --- | --- |
| Top left | (44, 44) | (0, 0, 0, 255) | (101, 226, 135, 0) |
| Top right | (84, 44) | (0, 0, 0, 255) | (247, 221, 119, 0) |
| Bottom left | (44, 84) | (0, 0, 0, 255) | (239, 111, 90, 0) |
| Bottom right | (84, 84) | (0, 0, 0, 255) | (101, 150, 243, 0) |
| Background | (8, 8) | (0, 0, 0, 255) | (0, 0, 0, 255) |

The checker also compares the Player's cooked indices and GPU readback with
the replay. In this configuration UE bypasses the mobile tonemapper and copies
SceneColor to the SceneCapture target. The Player reads that target with
`SetLinearToGamma(false)`. The report records both runtime and replay values
alongside the pre-replay reference.

After a successful GUI run, independently decode the PNGs and compare them
with the fixture reference using `python3 verify-evidence.py RUN_DIRECTORY`.
The checker compares every pixel within the 128×128 viewport against the
independently projected fixture quadrants.
The expected report is `gui-validation.json`, accompanied by the saved RDC,
`player-logcat.log`, `sampled-texture.png`, `before-draw.png`, and
`after-draw.png`. The optional `after-draw-rgb-preview.png` shows the same
RGB channels with opaque alpha for display.

`export-editor-mesh.py` reproduces the authored geometry export from the Unreal
Editor Python commandlet. Its indexed `authored-lod0_Internal.obj` contains
LOD 0's four render vertices and six indices. The Android cooked-resource
decode comes from `../reference/cooked-buffer-reference.json`.
