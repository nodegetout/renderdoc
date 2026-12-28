"""Inspect a standalone Unreal Metal frame through local qrenderdoc."""

import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import struct
import subprocess
import traceback

import renderdoc as rd


HERE = Path(os.environ.get("M2_VERIFY_DIR") or Path(__file__).resolve().parent).resolve()
A3 = Path(os.environ.get("M2_A3_VERIFY_DIR", HERE.parents[1] / "A3" / "verify")).resolve()
UNREAL = Path(os.environ.get("M2_UNREAL_DIR", HERE.parent / "unreal")).resolve()
helpers = runpy.run_path(str(A3 / "inspect-a3.py"))
save_png = helpers["save_png"]
pixel = helpers["pixel"]
read_rgba8 = helpers["read_rgba8"]
native_checker = runpy.run_path(str(UNREAL / "check-m2-readback.py"))
fixture_texels = native_checker["fixture_texels"]
expected_pixel = native_checker["expected_pixel"]


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def walk_actions(actions, parents=()):
    for action in actions:
        yield action, parents
        yield from walk_actions(action.children, parents + (action,))


def indexed_draw_details(controller, structured, action, buffers, textures, names):
    """Read Metal draw arguments and the actual resources linked to that event."""
    chunk, = (structured.chunks[event.chunkIndex] for event in action.events
              if event.eventId == action.eventId)
    arguments = {child.name: child.AsString() for child in
                 (chunk.GetChild(i) for i in range(chunk.NumChildren()))}
    width = {"UInt16": 2, "UInt32": 4}[arguments["indexType"]]
    offset = int(arguments["indexBufferOffset"])
    require(offset == action.indexOffset * width and action.numIndices == int(arguments["indexCount"]),
            "Structured Metal draw arguments disagree with the event")
    index_resource, = buffers[action.eventId]
    raw = bytes(controller.GetBufferData(index_resource, offset, action.numIndices * width))
    require(len(raw) == action.numIndices * width, f"Event {action.eventId}: index readback was incomplete")
    indices = struct.unpack("<" + {2: "H", 4: "I"}[width] * action.numIndices, raw)
    index = {"resource": str(index_resource), "name": names.get(index_resource),
             "width": width, "offset": offset, "base_vertex": action.baseVertex,
             "bytes_hex": raw.hex(),
             "effective_indices": [value + action.baseVertex for value in indices]}
    bindings = []
    pipe = controller.GetPipelineState()
    for used in pipe.GetReadOnlyResources(rd.ShaderStage.Fragment, True):
        access, descriptor = used.access, used.descriptor
        if access.type not in (rd.DescriptorType.Image, rd.DescriptorType.ImageSampler):
            continue
        desc = textures.get(descriptor.resource)
        if desc is None:
            continue
        bindings.append((desc, {"slot": access.arrayElement, "resource": str(desc.resourceId),
                               "name": names.get(desc.resourceId), "format": desc.format.Name(),
                               "dimensions": [desc.width, desc.height], "mip": descriptor.firstMip,
                               "slice": descriptor.firstSlice}))
    return arguments, index, bindings


def reference_from_runtime(log_path, fixture):
    """Use only a standalone game's Metal GPU readback and its cooked mesh data."""
    text = log_path.read_text(errors="replace")
    require(re.search(r"M2 game runtime UE=5\.7\.4[^\n]* Development=1 ARM64=1 RHI=Metal", text),
            "Expected a UE 5.7.4 Development Metal game in the native log")
    match = re.search(r"A3 cooked indices bits=(16|32) count=(\d+) values=([ 0-9]+)", text)
    require(match, "Missing cooked mesh index data in the native log")
    width, count, indices = int(match[1]) // 8, int(match[2]), list(map(int, match[3].split()))
    require(len(indices) == count == fixture["indices"]["count"] and
            len(set(indices)) == fixture["indices"]["unique_vertex_count"], "Malformed cooked mesh indices")
    pixels = {}
    for x, y, values in re.findall(r"M2 target pixel \((\d+),(\d+)\) RGBA8=((?:[0-9A-F]{2} ?){4})", text):
        pixels[int(x), int(y)] = list(bytes.fromhex(values))
    expected = expected_pixels(fixture, True)
    require(pixels == expected, f"Native Metal samples differ from independently authored samples: "
            f"observed {pixels}, expected {expected}")
    return {"index_width": width, "indices": indices, "pixels": pixels}


def expected_pixels(fixture, drawn):
    image = expected_image(fixture, drawn)
    width = fixture["attachment"]["dimensions"][0]
    return {tuple(sample["xy"]): pixel(image, width, *sample["xy"])
            for sample in fixture["attachment"]["samples"].values()}


def expected_image(fixture, drawn):
    """Rasterize the authored axis-aligned point-sampled quad and checkpoint."""
    width, height = fixture["attachment"]["dimensions"]
    texels = fixture["texture"]["texels"]
    return b"".join(expected_pixel(x, y, texels) if drawn or x == y == 0 else b"\0\0\0\xff"
                    for y in range(height) for x in range(width))



def collect_replay(controller):
    api = controller.GetAPIProperties()
    require(api.pipelineType == rd.GraphicsAPI.Metal and not api.remoteReplay, "Expected local Metal replay")
    structured = controller.GetStructuredFile()
    actions = list(walk_actions(controller.GetRootActions()))
    textures = {desc.resourceId: desc for desc in controller.GetTextures()}
    names = {resource.resourceId: resource.name for resource in controller.GetResources()}
    buffers = {}
    for desc in controller.GetBuffers():
        for usage in controller.GetUsage(desc.resourceId):
            if usage.usage == rd.ResourceUsage.IndexBuffer:
                buffers.setdefault(usage.eventId, []).append(desc.resourceId)
    return structured, actions, textures, names, buffers


def inspect(controller, fixture, reference, output, report):
    structured, actions, textures, names, buffers = collect_replay(controller)
    report["action_count"] = len(actions)
    report["reported_present_events"] = [action.eventId for action, _ in actions
                                         if action.flags & rd.ActionFlags.Present]
    report["chunk_counts"] = {}
    for chunk in structured.chunks:
        report["chunk_counts"][chunk.name] = 1 + report["chunk_counts"].get(chunk.name, 0)
    expected_texture = b"".join(texel for row in fixture["texture"]["texels"] for texel in row)
    slot = fixture["attachment"]["color_slot"]
    draws = report["draws"] = []
    candidates = report["candidates"] = []
    candidates_matching_assets = report["asset_matching_events"] = []
    accepted = []
    prior_draw = {}
    for action, parents in actions:
        if not action.flags & rd.ActionFlags.Drawcall:
            continue
        pass_ids = [parent.eventId for parent in parents if parent.flags & rd.ActionFlags.BeginPass]
        target_id = action.outputs[slot]
        pass_key = (pass_ids[-1], target_id) if pass_ids else (None, target_id)
        predecessor = prior_draw.get(pass_key)
        prior_draw[pass_key] = action
        markers = [parent.GetName(structured) for parent in parents]
        draws.append({"event_id": action.eventId, "name": action.GetName(structured),
                      "num_indices": action.numIndices, "num_instances": action.numInstances,
                      "markers": markers, "render_pass": pass_key[0],
                      "color_targets": [{"resource": str(resource), "name": names.get(resource),
                                         "dimensions": [textures[resource].width, textures[resource].height]}
                                        for resource in action.outputs if resource in textures]})
        if not action.flags & rd.ActionFlags.Indexed or action.numIndices != len(reference["indices"]):
            continue
        if action.numInstances != 1:
            continue
        target = textures.get(target_id)
        if target is None or [target.width, target.height] != fixture["attachment"]["dimensions"]:
            continue
        detail = {"event_id": action.eventId, "name": action.GetName(structured),
                  "markers": markers,
                  "attachment": str(target_id), "attachment_name": names.get(target_id),
                  "attachment_dimensions": [target.width, target.height],
                  "attachment_format": target.format.Name(), "render_pass": pass_key[0],
                  "previous_draw": predecessor.eventId if predecessor else None,
                  "fragment_textures": []}
        candidates.append(detail)
        controller.SetFrameEvent(action.eventId, True)
        try:
            arguments, index, bindings = indexed_draw_details(controller, structured, action, buffers, textures, names)
        except (RuntimeError, ValueError, KeyError) as error:
            detail["draw_binding_error"] = str(error)
            continue
        detail.update(metal_arguments=arguments, index=index)
        if arguments["primitiveType"] != "Triangle":
            continue
        if index["width"] != reference["index_width"] or index["effective_indices"] != reference["indices"]:
            continue
        for desc, binding in bindings:
            detail["fragment_textures"].append(binding)
            if binding["dimensions"] != fixture["texture"]["dimensions"] or desc.msSamp != 1:
                continue
            if (binding["mip"], binding["slice"]) != (0, 0):
                continue
            try:
                rgba, info, _ = read_rgba8(controller, desc, 0, 0, 0)
            except RuntimeError as error:
                binding["readback_error"] = str(error)
                continue
            binding.update(info, rgba8=rgba.hex(), matches_authored_texture=rgba == expected_texture)
            if rgba == expected_texture:
                detail["texture_binding"] = binding
        if "texture_binding" not in detail:
            continue
        candidates_matching_assets.append(action.eventId)
        if predecessor is None or pass_key[0] is None:
            continue
        images = detail["attachment_readbacks"] = {}
        matches_pixels = True
        for phase, event, drawn in (("before", predecessor, False), ("after", action, True)):
            controller.SetFrameEvent(event.eventId, True)
            try:
                rgba, metadata, _ = read_rgba8(controller, target, 0, 0, 0)
            except RuntimeError as error:
                images[phase] = {"event_id": event.eventId, "error": str(error)}
                matches_pixels = False
                break
            width, height = metadata["dimensions"]
            filename = f"event-{action.eventId}-{phase}.png"
            save_png(output / filename, rgba, width, height)
            expected = expected_pixels(fixture, drawn)
            values = {label: pixel(rgba, width, *sample["xy"])
                      for label, sample in fixture["attachment"]["samples"].items()}
            expected_values = {label: expected[tuple(sample["xy"])]
                               for label, sample in fixture["attachment"]["samples"].items()}
            picked = {}
            for label, sample in fixture["attachment"]["samples"].items():
                x, y = sample["xy"]
                sample_value = controller.PickPixel(target.resourceId, x, y, rd.Subresource(),
                                                    rd.CompType.Typeless)
                picked[label] = [round(255 * value) for value in sample_value.floatValue[:4]]
            expected_rgba = expected_image(fixture, drawn)
            different = sum(rgba[i:i + 4] != expected_rgba[i:i + 4]
                            for i in range(0, len(expected_rgba), 4))
            match = values == picked == expected_values and different == 0
            images[phase] = dict(metadata, event_id=event.eventId, image=filename,
                                 pixels=values, picked_pixels=picked, expected_pixels=expected_values,
                                 expected_rgba8_sha256=hashlib.sha256(expected_rgba).hexdigest(),
                                 different_pixels=different, matches_expected=match)
            matches_pixels &= match
        if matches_pixels:
            accepted.append((action, target, detail))
    require(len(accepted) == 1, f"Expected one independently verified output draw, got {len(accepted)}")
    action, target, detail = accepted[0]
    report["selected_event"] = action.eventId
    report["selected_attachment"] = str(target.resourceId)
    native_sha256 = report["native_reference"].get("rgba_sha256")
    if native_sha256:
        after_sha256 = detail["attachment_readbacks"]["after"]["rgba8_sha256"]
        require(after_sha256 == native_sha256, "Replay and independent native Metal attachment hashes differ")
        report["native_post_draw_hash_match"] = True
    binding = detail["texture_binding"]
    save_png(output / "fragment-texture.png", bytes.fromhex(binding["rgba8"]), *fixture["texture"]["dimensions"])
    for phase, image in detail["attachment_readbacks"].items():
        (output / f"{phase}-draw.png").write_bytes((output / image["image"]).read_bytes())
    return action, target


def run():
    capture = Path(os.environ["M2_GUI_CAPTURE"]).resolve()
    output = Path(os.environ["M2_GUI_OUTPUT"]).resolve()
    output.mkdir(parents=True, exist_ok=True)
    native_log = Path(os.environ["M2_NATIVE_LOG"]).resolve()
    fixture = json.loads((A3 / "fixture-reference.json").read_text())
    fixture["attachment"]["samples"]["checkpoint"] = {"xy": [0, 0]}
    report = {"status": "running", "capture": str(capture), "qrenderdoc_pid": os.getpid(),
              "native_log": str(native_log), "renderdoc_version": rd.GetVersionString(),
              "renderdoc_commit": rd.GetCommitHash()}

    def record(phase):
        report["phase"] = phase
        pending = output / "replay-report.json.tmp"
        pending.write_text(json.dumps(report, indent=2) + "\n")
        pending.replace(output / "replay-report.json")

    ctx = pyrenderdoc
    try:
        record("validate_reference")
        hashes = report["fixture_inputs_sha256"] = {}
        for relative in ("inputs/A3_IndexedTexturedQuad.obj", "inputs/A3_Quadrants_RGBA8.png"):
            hashes[relative] = hashlib.sha256((UNREAL / relative).read_bytes()).hexdigest()
            require(hashes[relative] == fixture["source"]["fixture_inputs"][relative],
                    f"Authored fixture input changed: {relative}")
        fixture["texture"]["texels"] = fixture_texels(UNREAL / "inputs" / "A3_Quadrants_RGBA8.png")
        reference = reference_from_runtime(native_log, fixture)
        report["native_reference"] = {"log_sha256": hashlib.sha256(native_log.read_bytes()).hexdigest(),
                                      "index_width": reference["index_width"], "indices": reference["indices"],
                                      "pixels": {f"{x},{y}": values for (x, y), values in reference["pixels"].items()}}
        if os.environ.get("M2_NATIVE_RGBA"):
            path = Path(os.environ["M2_NATIVE_RGBA"]).resolve()
            native = path.read_bytes()
            expected = expected_image(fixture, True)
            require(len(native) == len(expected), "Native Metal RGBA8 readback size differs")
            different = sum(native[i:i + 4] != expected[i:i + 4]
                            for i in range(0, len(expected), 4))
            report["native_reference"].update(rgba_path=str(path), rgba_sha256=hashlib.sha256(native).hexdigest(),
                                              different_pixels=different)
            save_png(output / "native-after-draw.png", native, *fixture["attachment"]["dimensions"])
            require(not different, f"Native Metal readback differs at {different} pixels")
        digest = hashlib.sha256()
        with capture.open("rb") as stream:
            for block in iter(lambda: stream.read(1024 * 1024), b""):
                digest.update(block)
        report["capture_sha256"] = digest.hexdigest()
        reader = rd.OpenCaptureFile()
        try:
            status = reader.OpenFile(str(capture), "rdc", None)
            require(status.OK(), status.Message())
            section = reader.FindSectionByType(rd.SectionType.FrameCapture)
            require(section >= 0 and reader.DriverName() == "Metal", "Expected a saved Metal RDC")
            version = reader.GetSectionProperties(section).version
            require(version == 0x41505401, f"Expected the Apple Metal trace section, got {version:#x}")
            report["capture_section_version"] = f"{version:#x}"
            report["api"] = reader.DriverName()
        finally:
            reader.Shutdown()
        provenance = capture.parent / "capture-gui.json"
        if provenance.exists():
            saved = json.loads(provenance.read_text())
            require(saved["status"] == "passed" and saved["phase"] == "saved_and_player_exited"
                    and saved["api"] == "Metal" and not saved["player_after_exit"],
                    "Capture acquisition did not record the player exit")
            require(saved["gui_pid"] != os.getpid(), "Replay must use a fresh qrenderdoc process")
            require(saved["sha256"] == report["capture_sha256"], "Saved and reopened RDC hashes differ")
            process = subprocess.run(["/bin/ps", "-p", str(saved["player_pid"]), "-o", "command="],
                                     capture_output=True, text=True, check=False)
            require(not process.stdout.strip().startswith(saved["target_executable"]),
                    "The captured Unreal player is still running")
            report["acquisition"] = {"capture_gui_pid": saved["gui_pid"], "player_pid": saved["player_pid"],
                                     "player_exited_before_reopen": True, "frame_number": saved["frame_number"]}
        require(not ctx.IsCaptureLoaded(), "Expected qrenderdoc to start with no open capture")
        record("open_local_capture")
        ctx.LoadCapture(str(capture), rd.ReplayOptions(), str(capture), False, True)
        require(ctx.IsCaptureLoaded() and ctx.IsCaptureLocal(), "qrenderdoc could not load a local capture")
        require(Path(ctx.GetCaptureFilename()).resolve() == capture, "qrenderdoc loaded a different capture")
        record("inspect_draws")
        action, target = inspect(ctx.GetBlockingController(), fixture, reference, output, report)
        record("select_verified_draw")
        ctx.SetEventID([], action.eventId, action.eventId, True)
        require(ctx.CurSelectedEvent() == action.eventId, "qrenderdoc selected a different event")
        ctx.ShowEventBrowser()
        ctx.ShowTextureViewer()
        viewer = ctx.GetTextureViewer()
        viewer.ViewTexture(target.resourceId, rd.CompType.Typeless, True)
        viewer.SetZoomLevel(True, 2.0)
        ctx.GetMainWindow().BringToFront()
        report["status"] = "pass"
        record("done")
    except Exception:
        report["status"] = "fail"
        report["traceback"] = traceback.format_exc()
        record(report.get("phase", "start"))
        raise


if "pyrenderdoc" in globals():
    run()
