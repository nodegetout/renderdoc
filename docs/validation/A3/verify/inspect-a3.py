"""Inspect a reopened UE Android Vulkan frame in the qrenderdoc Python shell."""

import hashlib
import json
from pathlib import Path
import re
import struct
import zlib

import renderdoc as rd


def require(condition, detail):
    if not condition:
        raise RuntimeError(str(detail))


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def hash_file(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def actions_with_markers(actions, structured, parents=()):
    for action in actions:
        yield action, parents
        yield from actions_with_markers(
            action.children, structured, parents + (action.GetName(structured),)
        )


def read_indices(controller, pipe, action, ctx):
    binding = pipe.GetIBuffer()
    native = controller.GetVulkanPipelineState().inputAssembly.indexBuffer
    require(
        (native.resourceId, native.byteOffset, native.byteStride)
        == (binding.resourceId, binding.byteOffset, binding.byteStride),
        "Vulkan and generic index bindings disagree",
    )
    width = binding.byteStride
    require(binding.resourceId != rd.ResourceId.Null() and width in (1, 2, 4),
            f"Invalid Vulkan index binding {binding.resourceId} with stride {width}")
    first_byte = binding.byteOffset + width * action.indexOffset
    size = width * action.numIndices
    raw = bytes(controller.GetBufferData(binding.resourceId, first_byte, size))
    require(len(raw) == size, f"Index readback returned {len(raw)} of {size} bytes")
    index_format = {1: "B", 2: "H", 4: "I"}[width]
    indices = list(struct.unpack(f"<{action.numIndices}{index_format}", raw))
    return {
        "resource": str(binding.resourceId),
        "resource_name": ctx.GetResourceName(binding.resourceId),
        "index_byte_width": width,
        "bound_byte_offset": binding.byteOffset,
        "first_index": action.indexOffset,
        "first_byte": first_byte,
        "base_vertex": action.baseVertex,
        "raw_bytes_hex": raw.hex(),
        "decoded_indices": indices,
        "effective_indices": [i + action.baseVertex for i in indices],
    }


def read_rgba8(controller, desc, mip, layer, sample):
    fmt = desc.format
    require(
        fmt.type == rd.ResourceFormatType.Regular
        and fmt.compCount in (3, 4) and fmt.compByteWidth == 1
        and fmt.compType in (rd.CompType.UNorm, rd.CompType.UNormSRGB),
        f"{desc.resourceId}: expected RGB8 or RGBA8 texture, got {fmt.Name()}",
    )
    width, height = max(1, desc.width >> mip), max(1, desc.height >> mip)
    raw = bytes(controller.GetTextureData(desc.resourceId, rd.Subresource(mip, layer, sample)))
    channels = fmt.compCount
    require(len(raw) == width * height * channels,
            f"{desc.resourceId}: got {len(raw)} bytes for {width}x{height} {fmt.Name()}")
    raw_order = ("BGR" if fmt.BGRAOrder() else "RGB") + ("A" if channels == 4 else "")
    rgba = raw
    if raw_order != "RGBA":
        reordered = bytearray(b"\xff" * (width * height * 4))
        for index, channel in enumerate(raw_order):
            reordered["RGBA".index(channel)::4] = raw[index::channels]
        rgba = bytes(reordered)
    return rgba, {
        "resource": str(desc.resourceId),
        "dimensions": [width, height],
        "format": fmt.Name(),
        "mip": mip,
        "slice": layer,
        "sample": sample,
        "raw_channel_order": raw_order,
        "source_has_alpha": channels == 4,
        "raw_sha256": sha256(raw),
        "rgba8_sha256": sha256(rgba),
    }, raw


def save_png(path, rgba, width, height):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    stride = width * 4
    scanlines = b"".join(b"\0" + rgba[y:y + stride] for y in range(0, len(rgba), stride))
    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
                     + chunk(b"IDAT", zlib.compress(scanlines)) + chunk(b"IEND", b""))


def pixel(rgba, width, x, y):
    offset = 4 * (y * width + x)
    return list(rgba[offset:offset + 4])


def sampled_images(pipe, textures, ctx):
    stage = rd.ShaderStage.Fragment
    reflection = pipe.GetShaderReflection(stage)
    for used in pipe.GetReadOnlyResources(stage, True):
        access, descriptor = used.access, used.descriptor
        if access.type not in (rd.DescriptorType.Image, rd.DescriptorType.ImageSampler):
            continue
        desc = textures.get(str(descriptor.resource))
        if desc is None:
            continue
        resources = reflection.readOnlyResources if reflection else []
        binding = resources[access.index] if access.index < len(resources) else None
        yield {
            "resource": str(descriptor.resource),
            "resource_name": ctx.GetResourceName(descriptor.resource),
            "image_view": str(descriptor.view),
            "view_format": descriptor.format.Name(),
            "dimensions": [max(1, desc.width >> descriptor.firstMip),
                           max(1, desc.height >> descriptor.firstMip)],
            "format": desc.format.Name(),
            "mip": descriptor.firstMip,
            "slice": descriptor.firstSlice,
            "array_element": access.arrayElement,
            "reflection_name": binding.name if binding else None,
            "reflection_fixed_set": binding.fixedBindSetOrSpace if binding else None,
            "reflection_fixed_binding": binding.fixedBindNumber if binding else None,
            "descriptor_type": str(access.type),
            "descriptor_store": str(access.descriptorStore),
            "descriptor_byte_offset": access.byteOffset,
        }, desc


def choose_draw(ctx, controller, actions, structured, textures, reference):
    indices = reference["indices"]
    expected_texture = reference["texture"]
    expected_attachment = reference["attachment"]
    slot = expected_attachment.get("color_slot", 0)
    expected_rgba = bytes(channel for row in expected_texture["rgba8_rows"]
                          for texel in row for channel in texel)
    candidates, matches = [], []
    for action, markers in actions:
        if not (action.flags & rd.ActionFlags.Drawcall and action.flags & rd.ActionFlags.Indexed):
            continue
        if action.numIndices != indices["count"]:
            continue
        name = action.GetName(structured)
        draw = {
            "event_id": action.eventId,
            "name": name,
            "marker_path": list(markers),
            "num_indices": action.numIndices,
            "num_instances": action.numInstances,
            "indirect": bool(action.flags & rd.ActionFlags.Indirect),
        }
        candidates.append(draw)
        if action.numInstances != 1:
            continue
        marker = reference.get("draw_marker_substring")
        if marker and not any(marker in parent for parent in markers):
            continue
        controller.SetFrameEvent(action.eventId, False)
        pipe = controller.GetPipelineState()
        draw["topology"] = str(pipe.GetPrimitiveTopology())
        if pipe.GetPrimitiveTopology() != rd.Topology.TriangleList:
            continue
        outputs = pipe.GetOutputTargets()
        if slot >= len(outputs):
            continue
        color = outputs[slot]
        target = textures.get(str(color.resource))
        if target is None or target.msSamp != 1:
            continue
        dimensions = [max(1, target.width >> color.firstMip), max(1, target.height >> color.firstMip)]
        viewport = pipe.GetViewport(0)
        draw["color_slot"] = slot
        draw["color_target"] = ctx.GetResourceName(color.resource)
        draw["color_target_dimensions"] = dimensions
        draw["viewport"] = [viewport.x, viewport.y, viewport.width, viewport.height]
        if any(actual < required for actual, required in zip(dimensions, expected_attachment["dimensions"])):
            continue
        if [viewport.width, abs(viewport.height)] != expected_attachment["viewport_dimensions"]:
            continue
        if viewport.x != 0 or min(viewport.y, viewport.y + viewport.height) != 0:
            continue
        index = read_indices(controller, pipe, action, ctx)
        draw["index"] = index
        if "effective" in indices and index["effective_indices"] != indices["effective"]:
            continue
        if len(set(index["effective_indices"])) != indices["unique_vertex_count"]:
            continue
        if "byte_width" in indices and index["index_byte_width"] != indices["byte_width"]:
            continue
        if "base_vertex" in indices and index["base_vertex"] != indices["base_vertex"]:
            continue
        draw["fragment_sampled_images"] = []
        for binding, desc in sampled_images(pipe, textures, ctx):
            draw["fragment_sampled_images"].append(binding)
            if binding["dimensions"] != expected_texture["dimensions"]:
                continue
            if (binding["mip"], binding["slice"]) != (0, 0) or desc.msSamp != 1:
                continue
            if desc.format.compType != rd.CompType.UNorm or desc.format.compByteWidth != 1:
                continue
            if desc.format.type != rd.ResourceFormatType.Regular or desc.format.compCount != 4:
                continue
            rgba, metadata, raw = read_rgba8(controller, desc, 0, 0, 0)
            width, height = binding["dimensions"]
            binding.update(metadata, raw_bytes_hex=raw.hex(), rgba8_rows=[
                [pixel(rgba, width, x, y) for x in range(width)] for y in range(height)
            ])
            if rgba == expected_rgba:
                matches.append((draw, binding, rgba))
    return candidates, matches



def verify_projected_triangles(controller, pipe, expected):
    # GetPostVSData places the shader position at the beginning of each vertex.
    mesh = controller.GetPostVSData(0, 0, rd.MeshDataStage.VSOut)
    require(mesh.vertexResourceId != rd.ResourceId.Null(),
            f"Could not read post-vertex geometry: {mesh.status}")
    require(mesh.numIndices == 3 * len(expected["triangles"]),
            f"Unexpected post-VS index count {mesh.numIndices}")
    if mesh.indexResourceId == rd.ResourceId.Null():
        indices = list(range(mesh.numIndices))
    else:
        index_format = {1: "B", 2: "H", 4: "I"}[mesh.indexByteStride]
        raw = bytes(controller.GetBufferData(
            mesh.indexResourceId, mesh.indexByteOffset, mesh.numIndices * mesh.indexByteStride
        ))
        indices = [i + mesh.baseVertex for i in struct.unpack(f"<{mesh.numIndices}{index_format}", raw)]
    require(min(indices) >= 0, f"Invalid post-vertex indices {indices}")
    vertex_data = bytes(controller.GetBufferData(
        mesh.vertexResourceId, mesh.vertexByteOffset, (max(indices) + 1) * mesh.vertexByteStride
    ))
    viewport = pipe.GetViewport(0)
    corners = expected["corners"]
    tolerance = expected["coordinate_tolerance_px"]
    actual = {}
    for i in sorted(set(indices)):
        x, y, _, w = struct.unpack_from("<4f", vertex_data, i * mesh.vertexByteStride)
        require(w != 0, f"Post-VS vertex {i} has clip W=0")
        xy = [viewport.x + (x / w + 1) * viewport.width / 2,
              viewport.y + (y / w + 1) * viewport.height / 2]
        matches = [key for key, value in corners.items()
                   if max(abs(a - b) for a, b in zip(xy, value)) <= tolerance]
        require(len(matches) == 1, f"Post-VS vertex {i} at {xy} did not match one reference corner")
        actual[i] = {"corner": matches[0], "xy": xy}
    triangles = [sorted(actual[i]["corner"] for i in indices[n:n + 3])
                 for n in range(0, len(indices), 3)]
    require(sorted(triangles) == sorted(sorted(t) for t in expected["triangles"]),
            f"Projected indexed triangles differ from the fixture: {triangles}")
    return {"post_vs_indices": indices, "vertices": actual, "triangles": triangles,
            "reference": expected}

def attachment_at(ctx, controller, output, target, subresource, slot, event_id, name, samples):
    ctx.SetEventID([], event_id, event_id, True)
    outputs = controller.GetPipelineState().GetOutputTargets()
    require(slot < len(outputs) and outputs[slot].resource == target.resourceId
            and (outputs[slot].firstMip, outputs[slot].firstSlice) == subresource[:2],
            f"EID {event_id} does not bind the selected attachment subresource in slot {slot}")
    vk_pass = controller.GetVulkanPipelineState().currentPass
    render_pass = {
        "resource": str(vk_pass.renderpass.resourceId),
        "framebuffer": str(vk_pass.framebuffer.resourceId),
        "subpass": vk_pass.renderpass.subpass,
        "dynamic_rendering": vk_pass.renderpass.dynamic,
    }
    rgba, metadata, _ = read_rgba8(controller, target, *subresource)
    width, height = metadata["dimensions"]
    path = output / f"{name}.png"
    save_png(path, rgba, width, height)
    preview = None
    if name == "after-draw":
        opaque = bytearray(rgba)
        opaque[3::4] = b"\xff" * (width * height)
        preview = output / "after-draw-rgb-preview.png"
        save_png(preview, opaque, width, height)
    actual = {}
    for label, sample in samples.items():
        x, y = sample["xy"]
        require(0 <= x < width and 0 <= y < height, f"{label}: sample outside attachment")
        actual[label] = pixel(rgba, width, x, y)
    return metadata | {
        "event_id": event_id,
        "rgba8": actual,
        "png": path.name,
        "png_sha256": sha256(path.read_bytes()),
        "opaque_rgb_preview": preview.name if preview else None,
        "render_pass": render_pass,
        "origin": "top-left",
    }


def compare_samples(samples, before, after, tolerance, has_alpha):
    checks = {}
    for label, sample in samples.items():
        checks[label] = {"xy": sample["xy"]}
        for time, actual_values in (("before", before), ("after", after)):
            expected = sample[time] if has_alpha else [*sample[time][:3], 255]
            actual = actual_values[label]
            require(len(expected) == len(actual) == 4, f"{label}: expected RGBA8 sample")
            error = [abs(a - b) for a, b in zip(actual, expected)]
            allowed = tolerance[time]
            allowed = [allowed] * 4 if isinstance(allowed, int) else allowed
            require(len(allowed) == 4, f"{time}: expected an RGBA8 tolerance")
            checks[label][time] = {
                "expected": expected,
                "actual": actual,
                "absolute_error": error,
                "tolerance": allowed,
                "pass": all(delta <= maximum for delta, maximum in zip(error, allowed)),
            }
    return checks



def read_runtime_log(path, reference):
    raw = path.read_bytes()
    log = raw.decode("utf-8", errors="replace")
    runtime, = re.findall(
        r"A3 runtime UE=(\S+) Development=(\d+) RHI=(\S+) "
        r"MobileShadingPath=(\d+) MobileHDR=(\d+) HWsRGB=(\d+)", log
    )
    version, development, rhi, shading_path, hdr, hw_gamma = runtime
    require((development, rhi, shading_path, hdr, hw_gamma) == ("1", "Vulkan", "0", "0", "0")
            and re.match(r"^5\.7\.4(?:$|[-+])", version),
            f"Fixture runtime settings do not match the independent Vulkan Mobile Forward model: {runtime}")
    source, target, width, height, ortho = re.search(
        r"A3 capture source=(\d+) target=(\S+) extent=(\d+)x(\d+).*?orthoWidth=([\d.]+)", log
    ).groups()
    require(source == "2" and target == "A3_Offscreen_RGBA8_128"
            and [int(width), int(height)] == reference["attachment"]["dimensions"]
            and float(ortho) == reference["projection_ortho_width"],
            f"Unexpected UE fixture scene capture: {(source, target, width, height, ortho)}")
    width_bits, count, values = re.search(
        r"A3 cooked indices bits=(\d+) count=(\d+) values=([ \d]+)", log
    ).groups()
    indices = [int(i) for i in values.split()]
    require(int(count) == len(indices) == reference["indices"]["count"]
            and int(width_bits) == reference["indices"]["byte_width"] * 8
            and len(set(indices)) == reference["indices"]["unique_vertex_count"],
            f"UE cooked mesh index format differs from reference: {(width_bits, count, indices)}")
    pixels = {}
    for x, y, rgba8 in re.findall(
        r"A3 target pixel \((\d+),(\d+)\) RGBA8=((?:[0-9a-fA-F]{2} ?){4})", log
    ):
        pixels[int(x), int(y)] = list(bytes.fromhex(rgba8))
    require("A3 scene ready" in log and len(pixels) == len(reference["attachment"]["samples"]),
            f"Incomplete fixture runtime readback in {path}")
    vertices = {
        int(index): {"position_xyz": list(map(float, xyz.split(","))),
                     "uv": list(map(float, uv.split(",")))}
        for index, xyz, uv in re.findall(r"A3 cooked vertex (\d+) pos=\(([^)]+)\) uv=\(([^)]+)\)", log)
    }
    authored = reference["authored_vertices"]
    require(sorted((v["position_xyz"], v["uv"]) for v in vertices.values())
            == sorted((v["position_xyz"], v["uv"]) for v in authored),
            "Cooked UE mesh positions and UVs differ from the independently exported LOD 0 asset")
    return {
        "log": str(path),
        "log_sha256": sha256(raw),
        "ue_version": version,
        "development": True,
        "rhi": rhi,
        "mobile_shading_path": int(shading_path),
        "mobile_hdr": int(hdr),
        "hardware_srgb_encoding": int(hw_gamma),
        "capture_source": "SCS_FinalColorLDR",
        "capture_target": target,
        "cooked_indices": indices,
        "cooked_index_bits": int(width_bits),
        "cooked_vertices": vertices,
        "pixels": {label: pixels[tuple(sample["xy"])]
                   for label, sample in reference["attachment"]["samples"].items()},
    }


def check_runtime_match(runtime, draw, checks):
    exact_indices = runtime["cooked_indices"] == draw["index"]["effective_indices"]
    matching_width = runtime["cooked_index_bits"] == draw["index"]["index_byte_width"] * 8
    pixels = {}
    for label, check in checks.items():
        after = check["after"]
        value = runtime["pixels"][label]
        source_error = [abs(a - b) for a, b in zip(value, after["expected"])]
        replay_error = [abs(a - b) for a, b in zip(value, after["actual"])]
        allowed = after["tolerance"]
        pixels[label] = {
            "ue_rgba8": value,
            "replay_rgba8": after["actual"],
            "source_rgba8": after["expected"],
            "ue_vs_source_error": source_error,
            "ue_vs_replay_error": replay_error,
            "tolerance": allowed,
            "pass": all(max(a, b) <= limit for a, b, limit in zip(source_error, replay_error, allowed)),
        }
    return {"ordered_effective_indices_match": exact_indices, "index_width_matches": matching_width,
            "pixels": pixels,
            "pass": exact_indices and matching_width and all(check["pass"] for check in pixels.values())}

def inspect_capture(ctx, controller, output, config, record):
    """Use from the same qrenderdoc Python context as GetBlockingController()."""
    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    reference_file = Path(config["reference_file"])
    reference_contents = reference_file.read_bytes()
    reference = json.loads(reference_contents)
    api = controller.GetAPIProperties()
    require(api.pipelineType == rd.GraphicsAPI.Vulkan, f"Unexpected replay API {api.pipelineType}")
    require(api.remoteReplay or not config.get("require_remote", True),
            "A3 acceptance requires Vulkan remote replay")
    capture = Path(ctx.GetCaptureFilename())
    require(capture.is_file() and ctx.IsCaptureLocal(), "The GUI must reopen a local RDC source")
    capture_sha256 = hash_file(capture)
    if config.get("expected_capture_sha256"):
        require(capture_sha256 == config["expected_capture_sha256"], "Reopened capture SHA-256 differs")
    record("a3_replay_context", a3_replay_context={
        "capture": str(capture),
        "source_file_local": True,
        "capture_sha256": capture_sha256,
        "api": "Vulkan",
        "remote_replay": api.remoteReplay,
        "replay_vendor": str(api.vendor),
        "replay_degraded": api.degraded,
        "reference": str(reference_file),
        "reference_sha256": sha256(reference_contents),
        "reference_source": reference["source"],
    })

    runtime_log = Path(config.get("runtime_log", output / "player-logcat.log"))
    runtime = None
    if runtime_log.is_file():
        runtime = read_runtime_log(runtime_log, reference)
        record("a3_ue_runtime", a3_ue_runtime=runtime)
    elif config.get("require_remote", True):
        require(False, f"Missing independent UE runtime log {runtime_log}")

    structured = controller.GetStructuredFile()
    textures = {str(tex.resourceId): tex for tex in controller.GetTextures()}
    actions = list(actions_with_markers(controller.GetRootActions(), structured))
    candidates, matches = choose_draw(ctx, controller, actions, structured, textures, reference)
    record("a3_draw_candidates", a3_draw_candidates=candidates, a3_draw_match_count=len(matches))
    require(len(matches) == 1, f"Expected one fixture draw with the bound reference texture; got {len(matches)}")

    draw, texture, rgba = matches[0]
    eid = draw["event_id"]
    ctx.SetEventID([], eid, eid, True)
    pipe = controller.GetPipelineState()
    attachment_reference = reference["attachment"]
    slot = attachment_reference.get("color_slot", 0)
    outputs = pipe.GetOutputTargets()
    require(slot < len(outputs), f"EID {eid} has no color output at slot {slot}")
    attachment = outputs[slot]
    target = textures.get(str(attachment.resource))
    require(target is not None, f"EID {eid} color slot {slot} has no replay texture")
    require(target.msSamp == 1, f"Expected a single-sample color attachment, got {target.msSamp}")
    subresource = (attachment.firstMip, attachment.firstSlice, 0)
    dims = [max(1, target.width >> subresource[0]), max(1, target.height >> subresource[0])]
    require(all(actual >= required for actual, required in zip(dims, attachment_reference["dimensions"])),
            f"Color attachment of size {dims} cannot cover the reference viewport")
    if "formats" in attachment_reference:
        require(attachment.format.Name() in attachment_reference["formats"],
                f"Unexpected color attachment view format {attachment.format.Name()}")

    api_events = {
        event.eventId: structured.chunks[event.chunkIndex].name
        for action, _ in actions for event in action.events
        if event.chunkIndex < len(structured.chunks)
    }
    require(eid > 1 and eid in api_events and eid - 1 in api_events,
            f"Could not identify target API call and the immediately preceding EID {eid - 1}")
    api_call = api_events[eid]
    if draw["indirect"] and api_call == "Indirect sub-command":
        api_call = next((marker.split("(")[0] for marker in reversed(draw["marker_path"])
                         if marker.startswith("vkCmdDrawIndexedIndirect")), api_events[eid - 1])
    supported_calls = ("vkCmdDrawIndexed", "vkCmdDrawIndexedIndirect",
                       "vkCmdDrawIndexedIndirectCount", "vkCmdDrawIndexedIndirectCountKHR")
    require(api_call in supported_calls, f"Unexpected target API call {api_call} ({api_events[eid]})")
    draw["api_call"] = api_call
    draw["structured_event"] = api_events[eid]
    draw["graphics_pipeline"] = str(pipe.GetGraphicsPipelineObject())
    draw["fragment_shader"] = str(pipe.GetShader(rd.ShaderStage.Fragment))
    viewport = pipe.GetViewport(0)
    draw["viewport"] = [viewport.x, viewport.y, viewport.width, viewport.height]
    if "projected_geometry" in reference:
        draw["projected_geometry"] = verify_projected_triangles(
            controller, pipe, reference["projected_geometry"]
        )
    save_png(output / "sampled-texture.png", rgba, *texture["dimensions"])
    texture.update(png="sampled-texture.png", png_origin="top-left")
    samples = attachment_reference["samples"]
    before = attachment_at(ctx, controller, output, target, subresource, slot, eid - 1,
                           "before-draw", samples)
    after = attachment_at(ctx, controller, output, target, subresource, slot, eid,
                          "after-draw", samples)
    before["api_call"], after["api_call"] = api_events[eid - 1], api_call
    require(before["render_pass"] == after["render_pass"],
            "Previous API event and indexed draw use different Vulkan subpasses")
    checks = compare_samples(samples, before["rgba8"], after["rgba8"],
                             attachment_reference["tolerance_rgba8"], after["source_has_alpha"])
    record("a3_compare_pixels", a3_draw=draw, a3_index_reference=reference["indices"],
           a3_fragment_texture=texture, a3_texture_reference=reference["texture"],
           a3_attachment={
               "resource": str(attachment.resource),
               "resource_name": ctx.GetResourceName(attachment.resource),
               "color_slot": slot,
               "view_format": attachment.format.Name(),
               "before": before,
               "after": after,
               "sample_checks": checks,
           })
    require(all(check[time]["pass"] for check in checks.values() for time in ("before", "after")),
            "Fixture attachment differs from the independent RGBA8 reference")
    require(any(sample["before"] != sample["after"] for sample in samples.values())
            and any(sample["before"] == sample["after"] for sample in samples.values()),
            "Reference needs both changed foreground and preserved background samples")

    if runtime is not None:
        runtime_comparison = check_runtime_match(runtime, draw, checks)
        record("a3_compare_ue_runtime", a3_ue_runtime_comparison=runtime_comparison)
        require(runtime_comparison["pass"], "UE runtime and replay differ on cooked indices or pixel values")

    ctx.ShowEventBrowser()
    ctx.ShowTextureViewer()
    viewer = ctx.GetTextureViewer()
    viewer.ViewTexture(attachment.resource, rd.CompType.Typeless, True)
    viewer.SetZoomLevel(True, 1.0)
    ctx.GetMainWindow().BringToFront()
    record("a3_screenshot_ready", a3_selected_event=ctx.CurSelectedEvent(),
           a3_displayed_resource=str(attachment.resource))
