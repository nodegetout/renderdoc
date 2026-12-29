"""Verify the E2 Level Viewport Metal fixture in qrenderdoc's UI Python shell."""

import json
import os
from pathlib import Path
import re
import runpy
import struct
import subprocess
import sys
import traceback
import zipfile
import zlib

import renderdoc as rd

HERE = Path(sys._getframe().f_code.co_filename).resolve().parent
WORK = HERE.parent
REPO = next(parent for parent in HERE.parents
            if (parent / "docs/validation/M2/verify/inspect-m2.py").is_file())
DOCS = REPO / "docs/validation"
MODE = os.environ.get("E2_REPLAY_MODE", "auto")
OUTPUT = Path(os.environ.get("E2_REPLAY_OUTPUT", str(WORK / "replay" / MODE))).resolve()
NATIVE = Path(os.environ.get("E2_NATIVE_RGBA", str(WORK / "native/target.rgba"))).resolve()
FIXTURE = Path(os.environ.get("E2_FIXTURE_ROOT", str(WORK / "unreal"))).resolve()
FIXTURE_ARCHIVE = os.environ.get("E2_FIXTURE_ARCHIVE")
MARKER = os.environ.get("E2_PASS_MARKER", "E2_A3_IndexedTexturedQuad_128")
ATTACHMENT = "A3_Offscreen_RGBA8_128"
SOURCE_TEXTURE = "A3_Quadrants_RGBA8"
FIXTURE_INPUTS = ("inputs/A3_IndexedTexturedQuad.obj", "inputs/A3_Quadrants_RGBA8.png")

a3 = runpy.run_path(str(DOCS / "A3/verify/inspect-a3.py"))
read_rgba8, save_png, pixel = (a3[name] for name in ("read_rgba8", "save_png", "pixel"))
require, hash_file, sha256 = (a3[name] for name in ("require", "hash_file", "sha256"))


def actions_with_parents(actions, parents=()):
    for action in actions:
        yield action, parents
        yield from actions_with_parents(action.children, (*parents, action))


def read_authored_png(data):
    require(data.startswith(b"\x89PNG\r\n\x1a\n"), "Expected the authored RGBA8 PNG")
    offset = 8
    compressed = bytearray()
    while offset < len(data):
        size, kind = struct.unpack_from(">I4s", data, offset)
        payload = data[offset + 8:offset + 8 + size]
        if kind == b"IHDR":
            require(struct.unpack(">2I5B", payload) == (2, 2, 8, 6, 0, 0, 0),
                    "Authored PNG dimensions or format changed")
        if kind == b"IDAT":
            compressed.extend(payload)
        offset += size + 12
    scanlines = zlib.decompress(compressed)
    require(len(scanlines) == 18 and scanlines[0] == scanlines[9] == 0,
            "Expected two unfiltered PNG scanlines")
    return scanlines[1:9] + scanlines[10:18]


def fixture_inputs():
    if FIXTURE_ARCHIVE:
        with zipfile.ZipFile(FIXTURE_ARCHIVE) as archive:
            entries = archive.namelist()
            return {asset: archive.read(next(entry for entry in entries if entry == asset
                                             or entry.endswith("/" + asset)))
                    for asset in FIXTURE_INPUTS}
    return {asset: (FIXTURE / asset).read_bytes() for asset in FIXTURE_INPUTS}


def reference(report):
    fixture = json.loads((DOCS / "A3/verify/fixture-reference.json").read_text())
    hashes = {}
    inputs = fixture_inputs()
    with zipfile.ZipFile(DOCS / "M2/unreal-project-source.zip") as archive:
        for asset in FIXTURE_INPUTS:
            e2_asset = inputs[asset]
            m2_asset = archive.read(asset)
            hashes[asset] = {"e2": sha256(e2_asset), "m2": sha256(m2_asset)}
            require(e2_asset == m2_asset, f"E2 and archived M2 input bytes differ for {asset}")
            require(hashes[asset]["m2"] == fixture["source"]["fixture_inputs"][asset],
                    f"M2 input hash differs from independent authored fixture for {asset}")
    report["fixture_inputs_sha256"] = hashes
    texels = read_authored_png(inputs[FIXTURE_INPUTS[1]])
    m2_report = json.loads((DOCS / "M2/replay/replay-report.json").read_text())
    index = m2_report["native_reference"]
    require(index["index_width"] == fixture["indices"]["byte_width"] == 2
            and index["indices"] == fixture["indices"]["effective"],
            "M2 UE runtime indices differ from the fixture reference")
    native_log = os.environ.get("E2_NATIVE_LOG")
    if not native_log and MODE in ("auto", "reopen") and MARKER.startswith("E2_"):
        native_log = str(NATIVE.with_name("editor.log"))
    if native_log:
        log_path = Path(native_log)
        text = log_path.read_text(errors="replace")
        viewport = re.search(r"E2 active Level Viewport=.* type=Editor perspective=[01] viewport="
                             r"[1-9]\d*x[1-9]\d* UE=5\.7\.4\S* Development=1 ARM64=1 RHI=Metal", text)
        native_indices = re.search(rf"E2 pass={re.escape(MARKER)} indices=(16|32)-bit"
                                   r" count=(\d+) values=([ 0-9]+) source=", text)
        readback = re.search(r"E2 native Metal readback saved=1 bytes=65536 path=(.+)", text)
        require(viewport and native_indices and readback,
                "The E2 native log did not identify the UE 5.7.4 Editor viewport, mesh and readback")
        require(int(native_indices[1]) == 16 and int(native_indices[2]) == len(index["indices"])
                and list(map(int, native_indices[3].split())) == index["indices"],
                "E2 native indices differ from M2 and authored fixture")
        report["native_index_log"] = {"path": str(log_path), "sha256": hash_file(log_path),
                                      "viewport": viewport[0], "indices": native_indices[0],
                                      "readback": readback[0]}
    report["index_reference"] = {"byte_width": 2, "indices": index["indices"]}
    return fixture, texels, index["indices"]


def expected_image(texels, dimensions, drawn):
    width, height = dimensions
    black = bytes((0, 0, 0, 255))
    colors = [texels[i:i + 4] for i in range(0, len(texels), 4)]
    out = bytearray(black * width * height)
    out[0:4] = colors[0]
    if drawn:
        for y in range(24, 104):
            for x in range(24, 104):
                offset = 4 * (y * width + x)
                out[offset:offset + 4] = colors[2 * (x >= 64) + (y < 64)]
    return bytes(out)


def different_pixels(actual, expected):
    require(len(actual) == len(expected), "RGBA8 readback has an unexpected size")
    return sum(actual[i:i + 4] != expected[i:i + 4] for i in range(0, len(actual), 4))


def capture_metadata(path, report):
    reader = rd.OpenCaptureFile()
    try:
        status = reader.OpenFile(str(path), "rdc", None)
        require(status.OK(), status.Message())
        section = reader.FindSectionByType(rd.SectionType.FrameCapture)
        require(reader.DriverName() == "Metal" and section >= 0, "Expected a saved Metal frame")
        version = reader.GetSectionProperties(section).version
        require(version == 0x41505401, f"Expected Apple Metal trace section, got {version:#x}")
        report.update(api=reader.DriverName(), capture_section_version=f"{version:#x}")
    finally:
        reader.Shutdown()
    report.update(capture=str(path), capture_size=path.stat().st_size, capture_sha256=hash_file(path))


def later_composites(controller, actions, structured, textures, names, source, draw_eid):
    """Find draws using the verified attachment as a fragment-stage input."""
    draws = []
    checked = 0
    for action, parents in actions:
        if action.eventId <= draw_eid or not action.flags & rd.ActionFlags.Drawcall:
            continue
        checked += 1
        controller.SetFrameEvent(action.eventId, True)
        bindings = controller.GetPipelineState().GetReadOnlyResources(rd.ShaderStage.Fragment, True)
        slots = [used.access.arrayElement for used in bindings if used.descriptor.resource == source
                 and used.access.type in (rd.DescriptorType.Image, rd.DescriptorType.ImageSampler)]
        if not slots:
            continue
        outputs = []
        for slot, resource in enumerate(action.outputs):
            if resource == rd.ResourceId.Null():
                continue
            desc = textures.get(resource)
            outputs.append({"slot": slot, "resource": str(resource), "name": names.get(resource),
                            "dimensions": [desc.width, desc.height] if desc else None,
                            "format": desc.format.Name() if desc else None})
        draws.append({"event_id": action.eventId, "name": action.GetName(structured),
                      "markers": [parent.GetName(structured) for parent in parents],
                      "fragment_input_slots": slots,
                      "color_output_status": "exposed" if outputs else "not_exposed",
                      "color_outputs": outputs})
    return {"status": "fragment_binding_observed" if draws else "fragment_binding_not_exposed",
            "later_draws_examined": checked, "matching_draws": draws}


def inspect(controller, fixture, texels, expected_indices, report):
    props = controller.GetAPIProperties()
    require(props.pipelineType == rd.GraphicsAPI.Metal and not props.remoteReplay, "Expected local Metal")
    structured = controller.GetStructuredFile()
    actions = list(actions_with_parents(controller.GetRootActions()))
    names = {desc.resourceId: desc.name for desc in controller.GetResources()}
    textures = {desc.resourceId: desc for desc in controller.GetTextures()}
    report["action_count"] = len(actions)
    relevant = []
    prior = {}
    for action, parents in actions:
        if not action.flags & rd.ActionFlags.Drawcall:
            continue
        target = action.outputs[fixture["attachment"]["color_slot"]]
        render_pass = next((a for a in reversed(parents) if a.flags & rd.ActionFlags.BeginPass), None)
        pass_id = render_pass.eventId if render_pass else None
        key = (pass_id, target)
        predecessor = prior.get(key)
        prior[key] = action
        if names.get(target) != ATTACHMENT:
            continue
        markers = [a.GetName(structured) for a in parents]
        relevant.append((action, predecessor, pass_id, markers, target))
    report["attachment_draws"] = [
        {"event_id": action.eventId, "previous_draw": predecessor.eventId if predecessor else None,
         "markers": markers, "render_pass": pass_id, "indexed": bool(action.flags & rd.ActionFlags.Indexed),
         "num_indices": action.numIndices, "num_instances": action.numInstances,
         "target": str(target), "name": action.GetName(structured)}
        for action, predecessor, pass_id, markers, target in relevant
    ]
    candidates = [item for item in relevant if item[2] is not None
                  and item[0].flags & rd.ActionFlags.Indexed
                  and item[0].numIndices == len(expected_indices)
                  and item[0].numInstances == 1
                  and any(MARKER in marker for marker in item[3])]
    require(len(candidates) == 1, f"Expected one indexed draw in {MARKER}, got {len(candidates)}")
    action, before, pass_id, markers, target_id = candidates[0]
    require(before is not None, "Expected a prior checkpoint draw in the same pass and attachment")
    require(before.numIndices == 3 and before.flags & rd.ActionFlags.Indexed,
            "Unexpected preceding checkpoint draw")
    target = textures[target_id]
    dimensions = fixture["attachment"]["dimensions"]
    require([target.width, target.height] == dimensions and target.msSamp == 1,
            "Expected the 128x128 single-sample output")
    report.update(selected_event=action.eventId, before_event=before.eventId, render_pass=pass_id,
                  selected_attachment={"resource": str(target_id), "name": ATTACHMENT,
                                       "dimensions": dimensions, "format": target.format.Name()},
                  markers=markers, event_name=action.GetName(structured))
    controller.SetFrameEvent(action.eventId, True)
    chunk, = (structured.chunks[event.chunkIndex] for event in action.events
              if event.eventId == action.eventId)
    arguments = {}
    for i in range(chunk.NumChildren()):
        child = chunk.GetChild(i)
        arguments[child.name] = child.AsString()
    report["metal_arguments"] = arguments
    require(arguments["primitiveType"] == "Triangle" and arguments["indexType"] == "UInt16",
            "Expected Metal indexed triangles with UInt16 indices")
    offset = int(arguments["indexBufferOffset"])
    require(offset == action.indexOffset * 2 and int(arguments["indexCount"]) == action.numIndices,
            "Metal and replay action index arguments disagree")
    index_resource, = (buffer.resourceId for buffer in controller.GetBuffers()
                       if any(u.eventId == action.eventId and u.usage == rd.ResourceUsage.IndexBuffer
                              for u in controller.GetUsage(buffer.resourceId)))
    index = bytes(controller.GetBufferData(index_resource, offset, action.numIndices * 2))
    require(len(index) == action.numIndices * 2, "Index readback was incomplete")
    indices = struct.unpack(f"<{action.numIndices}H", index)
    effective = [i + action.baseVertex for i in indices]
    (OUTPUT / "indices.uint16le").write_bytes(index)
    report["index_buffer"] = {"resource": str(index_resource), "name": names[index_resource],
                              "byte_offset": offset, "byte_width": 2, "base_vertex": action.baseVertex,
                              "bytes_hex": index.hex(), "decoded_indices": list(indices),
                              "effective_indices": effective}
    require(list(indices) == effective == expected_indices,
            "Metal index bytes do not match the M2 UE mesh and authored fixture")
    state = controller.GetPipelineState()
    bound, = (binding for binding in state.GetReadOnlyResources(rd.ShaderStage.Fragment, True)
              if binding.access.type in (rd.DescriptorType.Image, rd.DescriptorType.ImageSampler)
              and names.get(binding.descriptor.resource) == SOURCE_TEXTURE)
    require(bound.access.arrayElement == 0 and bound.descriptor.firstMip == 0
            and bound.descriptor.firstSlice == 0, "Expected fragment texture slot 0, mip 0 and slice 0")
    texture = textures[bound.descriptor.resource]
    require([texture.width, texture.height] == fixture["texture"]["dimensions"] and texture.msSamp == 1,
            "Unexpected source texture dimensions or sample count")
    rgba, info, raw = read_rgba8(controller, texture, 0, 0, 0)
    (OUTPUT / "fragment-texture.raw").write_bytes(raw)
    (OUTPUT / "fragment-texture.rgba").write_bytes(rgba)
    save_png(OUTPUT / "fragment-texture.png", rgba, texture.width, texture.height)
    report["fragment_texture"] = dict(info, slot=bound.access.arrayElement, name=SOURCE_TEXTURE,
                                      raw_hex=raw.hex(), rgba_hex=rgba.hex(), reference_rgba_hex=texels.hex())
    require(rgba == texels, "Actual fragment texture texels differ from the original M2 PNG")
    phases = report["outputs"] = {}
    samples = {label: point["xy"] for label, point in fixture["attachment"]["samples"].items()}
    samples["checkpoint"] = [0, 0]
    images = {}
    for label, event in (("before", before), ("after", action)):
        controller.SetFrameEvent(event.eventId, True)
        actual, info, raw = read_rgba8(controller, target, 0, 0, 0)
        images[label] = actual
        expected = expected_image(texels, dimensions, label == "after")
        stem = f"event-{event.eventId}-{label}"
        (OUTPUT / f"{stem}.raw").write_bytes(raw)
        (OUTPUT / f"{stem}.rgba").write_bytes(actual)
        (OUTPUT / f"{label}-reference.rgba").write_bytes(expected)
        save_png(OUTPUT / f"{stem}.png", actual, *dimensions)
        values = {}
        for name, (x, y) in samples.items():
            picked = controller.PickPixel(target_id, x, y, rd.Subresource(), rd.CompType.Typeless)
            values[name] = {"xy": [x, y], "readback": pixel(actual, target.width, x, y),
                            "picked": [round(255 * v) for v in picked.floatValue[:4]],
                            "expected": pixel(expected, target.width, x, y)}
        phases[label] = dict(info, event_id=event.eventId, name=event.GetName(structured),
                             png=f"{stem}.png", raw=f"{stem}.raw", rgba=f"{stem}.rgba",
                             expected_rgba=f"{label}-reference.rgba",
                             expected_rgba_sha256=sha256(expected), pixels=len(expected) // 4,
                             different_pixels=different_pixels(actual, expected), samples=values)
    native = NATIVE.read_bytes()
    expected_after = expected_image(texels, dimensions, True)
    report["native_post_draw"] = dict(path=str(NATIVE), sha256=sha256(native),
                                     different_than_authored=different_pixels(native, expected_after),
                                     different_than_replay=different_pixels(native, images["after"]))
    save_png(OUTPUT / "native-after.png", native, *dimensions)
    for label, phase in phases.items():
        require(phase["different_pixels"] == 0, f"{label} has {phase['different_pixels']} different pixels")
        require(all(v["readback"] == v["picked"] == v["expected"] for v in phase["samples"].values()),
                f"{label} replay PickPixel disagrees with attachment readback or the reference")
    require(report["native_post_draw"]["different_than_authored"] ==
            report["native_post_draw"]["different_than_replay"] == 0,
            "Native UE attachment differs from replay or the authored reference")
    try:
        report["viewport_composite"] = later_composites(
            controller, actions, structured, textures, names, target_id, action.eventId)
    except Exception:
        report["viewport_composite"] = {"status": "inspection_error", "traceback": traceback.format_exc()}
    return action.eventId, target_id


def ps(pid):
    return subprocess.run(["/bin/ps", "-p", str(pid), "-o", "command="],
                          capture_output=True, text=True, check=False).stdout.strip()


def run(ctx):
    OUTPUT.mkdir(parents=True, exist_ok=True)
    report = {"status": "running", "mode": MODE, "qrenderdoc_pid": os.getpid(),
              "qrenderdoc_parent_pid": os.getppid(), "qrenderdoc_command": ps(os.getpid()),
              "renderdoc_version": rd.GetVersionString(), "renderdoc_commit": rd.GetCommitHash()}

    def record(phase):
        report["phase"] = phase
        pending = OUTPUT / "replay-report.json.tmp"
        pending.write_text(json.dumps(report, indent=2) + "\n")
        pending.replace(OUTPUT / "replay-report.json")

    try:
        require(MODE in ("auto", "reopen", "standalone"), f"Unknown replay mode {MODE}")
        record("check_gui_open")
        report["gui_capture_loaded_on_entry"] = ctx.IsCaptureLoaded()
        require(ctx.IsCaptureLoaded() and ctx.IsCaptureLocal(),
                "qrenderdoc startup did not load the local capture")
        capture = Path(ctx.GetCaptureFilename()).resolve()
        require(capture.suffix == ".rdc", "Expected an editor-saved RDC")
        if os.environ.get("E2_EXPECT_CAPTURE"):
            require(capture == Path(os.environ["E2_EXPECT_CAPTURE"]).resolve(), "Unexpected GUI capture")
        capture_metadata(capture, report)
        if MODE == "reopen":
            previous = json.loads(Path(os.environ["E2_AUTO_REPORT"]).read_text())
            editor_pid = int(os.environ["E2_EDITOR_PID"])
            require(previous["status"] == "pass" and previous["mode"] == "auto"
                    and previous["qrenderdoc_pid"] != os.getpid(),
                    "Expected a distinct qrenderdoc process after successful automatic open")
            require(previous["capture_sha256"] == report["capture_sha256"],
                    "Saved and reopened RDC hashes differ")
            if "editor_pid" in previous:
                require(previous["editor_pid"] == editor_pid, "Reopen editor PID differs from auto-open")
            require(not ps(editor_pid), f"Captured Unreal Editor PID {editor_pid} is still running")
            report.update(editor_pid=editor_pid, editor_exited=True,
                          auto_open_qrenderdoc_pid=previous["qrenderdoc_pid"])
        elif MODE == "auto":
            report["qrenderdoc_parent_command"] = ps(os.getppid())
            if MARKER.startswith("E2_"):
                editor_pid = os.getppid()
                editor_process = report["qrenderdoc_parent_command"]
                require("/UnrealEditor.app/Contents/MacOS/UnrealEditor " in editor_process
                        and ".uproject" in editor_process,
                        "Expected the Unreal Editor running the project to launch qrenderdoc")
                report.update(editor_pid=editor_pid, editor_command=editor_process, editor_exited=False)
        record("validate_reference")
        fixture, texels, indices = reference(report)
        record("inspect_draw")
        event, target = inspect(ctx.GetBlockingController(), fixture, texels, indices, report)
        if MODE == "reopen":
            require(event == previous["selected_event"] and report["before_event"] == previous["before_event"],
                    "Automatic and fresh GUI replays selected different events")
        record("select_verified_draw")
        ctx.SetEventID([], event, event, True)
        require(ctx.CurSelectedEvent() == event, "qrenderdoc did not select the verified draw")
        ctx.ShowEventBrowser()
        ctx.ShowTextureViewer()
        gui = ctx.GetTextureViewer()
        gui.ViewTexture(target, rd.CompType.Typeless, True)
        gui.SetZoomLevel(True, 2.0)
        ctx.GetMainWindow().BringToFront()
        report["status"] = "pass"
        record("done")
    except Exception:
        report["status"] = "fail"
        report["traceback"] = traceback.format_exc()
        record(report.get("phase", "start"))
        raise


if "pyrenderdoc" in globals():
    run(pyrenderdoc)
