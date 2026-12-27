"""Run in qrenderdoc with --ui-script and a metal_compute capture.

Set RENDERDOC_COMPUTE_RESULTS to the directory for the JSON report and PNG.
"""

import json
import os
import time
import traceback
from pathlib import Path

import renderdoc as rd


WIDTH = 32
HEIGHT = 32
HALF_HEIGHT = HEIGHT // 2


def walk(actions):
    for action in actions:
        yield action
        yield from walk(action.children)


def expected_pixel(x, y, written_rows):
    if y >= written_rows:
        return (0, 0, 255, 255)
    return (x * 8, y * 8, (x ^ y) * 8, 255)


def check_image(data, channels, written_rows):
    assert len(data) == WIDTH * HEIGHT * channels, len(data)
    for y in range(HEIGHT):
        for x in range(WIDTH):
            off = (y * WIDTH + x) * channels
            actual = tuple(data[off:off + channels])
            expected = expected_pixel(x, y, written_rows)[:channels]
            assert actual == expected, (x, y, actual, expected)


def check_capture(ctx, directory, report):
    deadline = time.monotonic() + 30
    while not ctx.IsCaptureLoaded() and time.monotonic() < deadline:
        time.sleep(0.1)
    assert ctx.IsCaptureLoaded(), "Capture failed to open"
    assert ctx.APIProps().pipelineType == rd.GraphicsAPI.Metal
    report["capture"] = ctx.GetCaptureFilename()

    dispatches = [action for action in walk(ctx.CurRootActions())
                  if action.flags & rd.ActionFlags.Dispatch]
    assert len(dispatches) == 2, len(dispatches)
    first, second = dispatches

    ctx.ShowEventBrowser()
    browser = ctx.GetEventBrowser()
    report["dispatches"] = []
    for action, expected_groups in zip(dispatches, ([4, 2, 1], [4, 4, 1])):
        ctx.SetEventID([], action.eventId, action.eventId, True)
        assert ctx.CurSelectedEvent() == action.eventId
        assert ctx.CurEvent() == action.eventId
        name = browser.GetEventName(action.eventId)
        assert browser.IsAPIEventVisible(action.eventId) and "dispatch" in name.lower(), name
        groups = list(action.dispatchDimension)
        threads = list(action.dispatchThreadsDimension)
        report["dispatches"].append({"eid": action.eventId, "event": name,
                                     "groups": groups, "threads_per_group": threads})
        assert groups == expected_groups, groups
        assert threads == [8, 8, 1], threads

    target = {}

    def replay(controller):
        try:
            expected_writes = [first.eventId, second.eventId]
            matches = []
            for desc in controller.GetTextures():
                writes = [usage.eventId for usage in controller.GetUsage(desc.resourceId)
                          if usage.usage == rd.ResourceUsage.CS_RWResource]
                if writes == expected_writes:
                    matches.append(desc)
            assert len(matches) == 1, f"Expected one texture written by both dispatches, found {len(matches)}"
            desc, = matches
            texture = desc.resourceId
            target["texture"] = texture
            report["compute_write_events"] = expected_writes
            assert (desc.width, desc.height) == (WIDTH, HEIGHT), (desc.width, desc.height)
            assert desc.format.type == rd.ResourceFormatType.Regular
            assert desc.format.compType == rd.CompType.UNorm
            assert desc.format.compCount == 4 and desc.format.compByteWidth == 1

            sub = rd.Subresource()
            report["texture_checks"] = {}
            report["compute_binding_events"] = []
            # Visit the dispatches out of order as the Event Browser can request.
            for label, eid, rows in [("after_second", second.eventId, HEIGHT),
                                     ("before_first", first.eventId - 1, 0),
                                     ("after_first", first.eventId, HALF_HEIGHT),
                                     ("before_second", second.eventId - 1, HALF_HEIGHT)]:
                controller.SetFrameEvent(eid, True)
                if label.startswith("after"):
                    bindings = controller.GetPipelineState().GetReadWriteResources(
                        rd.ShaderStage.Compute)
                    assert texture in [binding.descriptor.resource for binding in bindings], eid
                    report["compute_binding_events"].append(eid)
                check_image(bytes(controller.GetTextureData(texture, sub)), 4, rows)
                pixels = {}
                for x, y in [(0, 0), (13, 8), (31, 15), (0, 16), (23, 25), (31, 31)]:
                    pixel = controller.PickPixel(texture, x, y, sub, rd.CompType.Typeless)
                    actual = list(pixel.floatValue)
                    expected = expected_pixel(x, y, rows)
                    assert all(abs(value - channel / 255) < 1e-6
                               for value, channel in zip(actual, expected)), (x, y, actual, expected)
                    pixels[f"{x},{y}"] = actual
                report["texture_checks"][label] = {
                    "eid": eid, "matched_pixels": WIDTH * HEIGHT, "picked_pixels": pixels,
                }

            controller.SetFrameEvent(second.eventId, True)
            output = controller.CreateOutput(rd.CreateHeadlessWindowingData(WIDTH, HEIGHT),
                                             rd.ReplayOutputType.Texture)
            try:
                display = rd.TextureDisplay()
                display.resourceId = texture
                display.scale = 1.0
                display.linearDisplayAsGamma = False
                output.SetTextureDisplay(display)
                output.Display()
                check_image(bytes(output.ReadbackOutputTexture()), 3, HEIGHT)
                report["matched_display_pixels"] = WIDTH * HEIGHT
            finally:
                output.Shutdown()

            if directory:
                path = directory / "metal-compute-replay.png"
                save = rd.TextureSave()
                save.resourceId = texture
                save.destType = rd.FileType.PNG
                assert controller.SaveTexture(save, str(path)) == rd.ResultCode.Succeeded
                report["png"] = path.name
        except Exception:
            report["error"] = traceback.format_exc()

    ctx.Replay().BlockInvoke(replay)
    if "error" in report:
        return

    texture = target["texture"]
    report["texture"] = ctx.GetResourceName(texture)
    report["texture_id"] = str(texture)
    ctx.ShowTextureViewer()
    viewer = ctx.GetTextureViewer()
    viewer.ViewTexture(texture, rd.CompType.Typeless, True)
    assert viewer.GetCurrentResource() == texture
    viewer.GotoLocation(23, 25)
    assert tuple(viewer.GetPickedLocation()) == (23, 25)
    report["texture_viewer_pixel"] = [23, 25]


results = os.environ.get("RENDERDOC_COMPUTE_RESULTS")
directory = Path(results) if results else None
report = {}
try:
    if directory:
        directory.mkdir(parents=True, exist_ok=True)
    check_capture(pyrenderdoc, directory, report)
except Exception:
    report["error"] = traceback.format_exc()

if directory:
    (directory / "metal-compute-ui.json").write_text(json.dumps(report, indent=2) + "\n")
print(json.dumps(report, indent=2))
if "error" in report:
    raise RuntimeError(report["error"])
