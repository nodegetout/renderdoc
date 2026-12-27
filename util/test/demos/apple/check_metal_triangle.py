"""Run in qrenderdoc with --ui-script after opening a metal_triangle capture.

Set RENDERDOC_TRIANGLE_RESULTS to a directory to save the replay PNG and JSON result.
"""

import json
import os
import time
import traceback
from pathlib import Path

import renderdoc as rd


def walk(actions):
    for action in actions:
        yield action
        yield from walk(action.children)


def check_triangle(ctx, result_dir):
    deadline = time.monotonic() + 30
    while not ctx.IsCaptureLoaded() and time.monotonic() < deadline:
        time.sleep(0.1)
    assert ctx.IsCaptureLoaded(), "Capture failed to open"
    assert ctx.APIProps().pipelineType == rd.GraphicsAPI.Metal
    actions = list(walk(ctx.CurRootActions()))
    draw, = (a for a in actions if a.flags & rd.ActionFlags.Drawcall)
    clear, = (a for a in actions if a.flags & rd.ActionFlags.BeginPass)
    assert draw.numIndices == 3 and draw.numInstances == 1
    ctx.ShowEventBrowser()
    browser = ctx.GetEventBrowser()
    ctx.SetEventID([], draw.eventId, draw.eventId, True)
    name = browser.GetEventName(draw.eventId)
    assert browser.IsAPIEventVisible(draw.eventId) and "draw" in name.lower(), name
    assert ctx.CurSelectedEvent() == draw.eventId
    tex = draw.outputs[0]
    assert tex != rd.ResourceId.Null()
    ctx.ShowTextureViewer()
    ctx.GetTextureViewer().ViewTexture(tex, rd.CompType.Typeless, True)

    report = {"capture": ctx.GetCaptureFilename(), "eid": draw.eventId, "event": name}

    def replay(controller):
        try:
            desc = next(t for t in controller.GetTextures() if t.resourceId == tex)
            assert (desc.width, desc.height) == (64, 64), (desc.width, desc.height)
            controller.SetFrameEvent(clear.eventId, True)
            before = controller.PickPixel(tex, 32, 32, rd.Subresource(), rd.CompType.Typeless)
            report["center_before_draw"] = list(before.floatValue)
            assert report["center_before_draw"] == [0., 0., 1., 1.]
            controller.SetFrameEvent(draw.eventId, True)
            report["pixels"] = {}
            for x, y, expected in [(32, 32, [0, 1, 0, 1]), (2, 2, [0, 0, 1, 1]),
                                   (52, 50, [0, 1, 0, 1]), (52, 12, [0, 0, 1, 1])]:
                values = list(controller.PickPixel(tex, x, y, rd.Subresource(),
                                                   rd.CompType.Typeless).floatValue)
                assert all(abs(a-b) < 1/255 for a, b in zip(values, expected)), (x, y, values)
                report["pixels"][f"{x},{y}"] = values

            view = controller.CreateOutput(rd.CreateHeadlessWindowingData(64, 64),
                                           rd.ReplayOutputType.Texture)
            try:
                display = rd.TextureDisplay()
                display.resourceId = tex
                display.scale = 1.0
                view.SetTextureDisplay(display)
                view.Display()
                rgb = bytes(view.ReadbackOutputTexture())
                assert len(rgb) == 64 * 64 * 3, len(rgb)
                # Metal viewport origin is top left. Test every pixel centre against
                # the triangle with screen-space vertices (32,8), (8,56), (56,56).
                for y in range(64):
                    for x in range(64):
                        inside = y + 0.5 < 56 and abs(x + 0.5 - 32) * 2 < y + 0.5 - 8
                        expected = bytes((0, 255, 0) if inside else (0, 0, 255))
                        offset = 3 * (y * 64 + x)
                        assert rgb[offset:offset + 3] == expected, (x, y, rgb[offset:offset + 3])
                report["matched_display_pixels"] = 4096
            finally:
                view.Shutdown()

            if result_dir:
                save = rd.TextureSave()
                save.resourceId = tex
                save.destType = rd.FileType.PNG
                assert controller.SaveTexture(save, str(result_dir / "metal-replay.png")) == rd.ResultCode.Succeeded
        except Exception:
            report["error"] = traceback.format_exc()

    ctx.Replay().BlockInvoke(replay)
    if "error" in report:
        raise AssertionError(report["error"])
    return report


results = os.environ.get("RENDERDOC_TRIANGLE_RESULTS")
directory = Path(results) if results else None
try:
    result = check_triangle(pyrenderdoc, directory)
except Exception:
    result = {"error": traceback.format_exc()}
finally:
    if directory:
        (directory / "metal-ui.json").write_text(json.dumps(result, indent=2))
print(json.dumps(result, indent=2))
if "error" in result:
    raise RuntimeError(result["error"])
