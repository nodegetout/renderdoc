"""Check the A3 replay report and decode all three evidence PNGs using stock Python."""

import argparse
import hashlib
import json
from pathlib import Path
import runpy
import struct


def verify(directory, reference_path):
    read_png = runpy.run_path(str(Path(__file__).with_name("generate-reference.py")))["read_input_png"]
    report = json.loads((directory / "gui-validation.json").read_bytes())
    reference_bytes = reference_path.read_bytes()
    reference = json.loads(reference_bytes)
    ctx = report["a3_replay_context"]
    assert report["status"] == "pass"
    assert ctx["source_file_local"] and ctx["remote_replay"] and ctx["api"] == "Vulkan"
    assert report["android_model"] == "PLC110"
    assert report["player_pid_before_exit"] > 0 and report["player_pid_after_exit"] is None
    assert report["capture_open_before_reopen"] is False and report["remote_replay_copy"]
    assert ctx["capture_sha256"] == report["sha256"] == report["sha256_after_reopen"]
    assert ctx["reference_sha256"] == hashlib.sha256(reference_bytes).hexdigest()
    capture_path = directory / Path(ctx["capture"]).name
    digest = hashlib.sha256()
    with capture_path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    assert ctx["capture_sha256"] == digest.hexdigest()

    draw = report["a3_draw"]
    assert draw["api_call"].startswith("vkCmdDrawIndexed")
    assert report["a3_selected_event"] == draw["event_id"]
    index = draw["index"]
    fmt = {1: "B", 2: "H", 4: "I"}[index["index_byte_width"]]
    raw_indices = bytes.fromhex(index["raw_bytes_hex"])
    cooked = report["a3_ue_runtime"]["cooked_indices"]
    decoded = struct.unpack(f"<{len(cooked)}{fmt}", raw_indices)
    assert [i + index["base_vertex"] for i in decoded] == cooked == reference["indices"]["effective"]
    assert index["index_byte_width"] == reference["indices"]["byte_width"]
    assert index["first_byte"] == index["bound_byte_offset"] + index["first_index"] * index["index_byte_width"]

    texture = report["a3_fragment_texture"]
    texture_size, colors = read_png(directory / texture["png"])
    expected_texture = reference["texture"]
    assert list(texture_size) == expected_texture["dimensions"] and colors == expected_texture["rgba8_rows"]
    assert texture["mip"] == texture["slice"] == 0
    raw_source = bytes("RGBA".index(channel) for channel in texture["raw_channel_order"])
    expected_bytes = bytes(texel[c] for row in colors for texel in row for c in raw_source)
    assert bytes.fromhex(texture["raw_bytes_hex"]) == expected_bytes
    assert texture["raw_sha256"] == hashlib.sha256(expected_bytes).hexdigest()

    attachment = report["a3_attachment"]
    assert attachment["before"]["event_id"] + 1 == attachment["after"]["event_id"] == draw["event_id"]
    assert attachment["before"]["resource"] == attachment["after"]["resource"] == attachment["resource"]
    corners = reference["projected_geometry"]["corners"]
    left, top = corners["top_left"]
    right, bottom = corners["bottom_right"]
    center_x, center_y = (left + right) / 2, (top + bottom) / 2
    viewport_w, viewport_h = reference["attachment"]["viewport_dimensions"]
    viewport_checks = {}
    for phase in ("before", "after"):
        details = attachment[phase]
        screenshot = directory / details["png"]
        assert hashlib.sha256(screenshot.read_bytes()).hexdigest() == details["png_sha256"]
        size, pixels = read_png(screenshot)
        expected = reference["attachment"]
        assert list(size) == details["dimensions"]
        assert all(actual >= needed for actual, needed in zip(size, expected["dimensions"]))
        normalized = bytes(channel for row in pixels for texel in row for channel in texel)
        assert details["rgba8_sha256"] == hashlib.sha256(normalized).hexdigest()
        tolerance = expected["tolerance_rgba8"][phase]
        limits = [tolerance] * 4 if isinstance(tolerance, int) else tolerance
        for label, sample in expected["samples"].items():
            x, y = sample["xy"]
            expected_pixel = sample[phase] if details["source_has_alpha"] else [*sample[phase][:3], 255]
            assert pixels[y][x] == details["rgba8"][label]
            assert all(abs(a - b) <= limit for a, b, limit in zip(pixels[y][x], expected_pixel, limits))
        region_counts = {}
        maximum_error = [0, 0, 0, 0]
        for y in range(viewport_h):
            for x in range(viewport_w):
                region = "background"
                if left <= x + 0.5 < right and top <= y + 0.5 < bottom:
                    row = "top" if y + 0.5 < center_y else "bottom"
                    col = "left" if x + 0.5 < center_x else "right"
                    region = f"{row}_{col}"
                rgba = pixels[y][x]
                nominal = expected["samples"][region][phase]
                if not details["source_has_alpha"]:
                    nominal = [*nominal[:3], 255]
                error = [abs(a - b) for a, b in zip(rgba, nominal)]
                assert all(delta <= limit for delta, limit in zip(error, limits)), (phase, x, y, error)
                maximum_error = [max(a, b) for a, b in zip(maximum_error, error)]
                region_counts[region] = region_counts.get(region, 0) + 1
        viewport_checks[phase] = {
            "region_pixel_counts": region_counts, "maximum_channel_error": maximum_error
        }
    assert report["a3_ue_runtime_comparison"]["pass"]

    return {
        "status": "pass",
        "capture_sha256": ctx["capture_sha256"],
        "reference_sha256": ctx["reference_sha256"],
        "event_id": draw["event_id"],
        "decoded_indices": list(decoded),
        "source_texels_verified": texture_size[0] * texture_size[1],
        "sample_locations_verified_per_phase": len(reference["attachment"]["samples"]),
        "viewport_pixels_verified_per_phase": viewport_w * viewport_h,
        "viewport_checks": viewport_checks,
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run_directory", type=Path)
    parser.add_argument("--reference", type=Path, default=Path(__file__).with_name("fixture-reference.json"))
    args = parser.parse_args()
    result = verify(args.run_directory, args.reference)
    print(json.dumps(result, indent=2))
