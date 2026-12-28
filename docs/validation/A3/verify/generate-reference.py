"""Derive the A3 expectation from UE fixture inputs without reading a capture."""

import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import struct
import zlib


def read_input_png(path):
    png = path.read_bytes()
    assert png[:8] == b"\x89PNG\r\n\x1a\n"
    chunks = {}
    offset = 8
    while offset < len(png):
        length, kind = struct.unpack_from(">I4s", png, offset)
        data = png[offset + 8:offset + 8 + length]
        assert zlib.crc32(kind + data) == struct.unpack_from(">I", png, offset + 8 + length)[0]
        chunks.setdefault(kind, []).append(data)
        offset += length + 12
    width, height, *settings = struct.unpack(">IIBBBBB", chunks[b"IHDR"][0])
    assert settings == [8, 6, 0, 0, 0]
    raw = zlib.decompress(b"".join(chunks[b"IDAT"]))
    pitch = 4 * width + 1
    assert len(raw) == height * pitch and not any(raw[::pitch])
    rows = [[list(raw[row * pitch + 1 + 4 * col:row * pitch + 5 + 4 * col])
             for col in range(width)] for row in range(height)]
    return (width, height), rows


def read_obj(path):
    positions, uvs, faces = [], [], []
    for line in path.read_text().splitlines():
        if not line.strip():
            continue
        kind, *values = line.split()
        if kind == "v":
            positions.append(tuple(map(float, values)))
        if kind == "vt":
            uvs.append(tuple(map(float, values)))
        if kind == "f":
            faces.append([tuple(int(item) - 1 for item in vertex.split("/")[:2])
                          for vertex in values])
    return positions, uvs, faces


def write_reference(root, mesh_export, output):
    cooked_path = root / "cooked-buffer-reference.json"
    cooked = json.loads(cooked_path.read_bytes())
    obj = root / "inputs/A3_IndexedTexturedQuad.obj"
    png = root / "inputs/A3_Quadrants_RGBA8.png"
    author = root / "author.py"
    config = root / "A3Fixture/Config/DefaultEngine.ini"
    authored_mesh = root / "A3Fixture/Content/A3Fixture/A3_IndexedTexturedQuad.uasset"
    config_text = config.read_text()
    assert "r.MobileHDR=False" in config_text and "r.Mobile.ShadingPath=0" in config_text
    assert "r.Mobile.UseHWsRGBEncoding=0" in config_text
    author_text = author.read_text()
    assert "SCS_FINAL_COLOR_LDR" in author_text and "TF_NEAREST" in author_text
    assert "SAMPLERTYPE_LINEAR_COLOR" in author_text and "MSM_UNLIT" in author_text
    assert "set_editor_property(\"srgb\", False)" in author_text
    assert "unreal.Vector(0, 0, 250), unreal.Rotator(0, -90, 0)" in author_text
    ortho_width = float(re.search(r'capture.set_editor_property\("ortho_width", ([\d.]+)\)', author_text)[1])
    width = int(re.search(r'target.set_editor_property\("size_x", (\d+)\)', author_text)[1])
    height = int(re.search(r'target.set_editor_property\("size_y", (\d+)\)', author_text)[1])
    assert width == height
    tex_size, texels = read_input_png(png)
    assert tex_size == (2, 2)
    exported_positions, exported_uvs, faces = read_obj(mesh_export)
    # EditorExporters.cpp stores Unreal position as (X,Z,Y) and UV as (U,1-V).
    positions = [(x, y, z) for x, z, y in exported_positions]
    uvs = [(u, 1 - v) for u, v in exported_uvs]
    assert len(positions) == 4 and all(position[2] == 0 for position in positions)
    assert len(faces) == 2 and all(len(face) == 3 for face in faces)
    cooked_mesh = cooked["mesh"]
    cooked_texture = cooked["input_texture"]
    assert cooked_mesh["positions"] == [list(p) for p in positions]
    assert cooked_mesh["uvs"] == [list(uv) for uv in uvs]
    assert cooked_mesh["indices"] == [index for face in faces for index, _ in face]
    assert texels[0] + texels[1] == [[red, green, blue, alpha]
                                    for blue, green, red, alpha in cooked_texture["texels_bgra8"]]


    # With a top-down camera, +Y is screen right and +X is screen up.
    scale = width / ortho_width
    screen = [(width / 2 + y * scale, height / 2 - x * scale) for x, y, _ in positions]
    left, right = min(point[0] for point in screen), max(point[0] for point in screen)
    top, bottom = min(point[1] for point in screen), max(point[1] for point in screen)
    corner_ids = {(left, top): "top_left", (right, top): "top_right",
                  (left, bottom): "bottom_left", (right, bottom): "bottom_right"}
    corners = {label: xy for xy, label in corner_ids.items()}
    triangles = [[corner_ids[screen[index]] for index, _ in face] for face in faces]

    before = [0, 0, 0, 255]
    samples = {"background": {"xy": [8, 8], "before": before, "after": before}}
    for v_index, uv_index in dict(vertex for face in faces for vertex in face).items():
        x, y = screen[v_index]
        # A point one quarter of the way towards the opposite vertex stays inside the source quadrant.
        xy = [round((3 * x + (right if x == left else left)) / 4),
              round((3 * y + (bottom if y == top else top)) / 4)]
        u, v = uvs[uv_index]
        source_pixel = texels[round(v)][round(u)]
        encoded = [round(255 * math.sqrt(channel / 255)) for channel in source_pixel[:3]]
        samples[corner_ids[screen[v_index]]] = {"xy": xy, "before": before, "after": encoded + [0]}
    reference = {
        "source": {
            "fixture_inputs": {str(path.relative_to(root)): hashlib.sha256(path.read_bytes()).hexdigest()
                               for path in (obj, png, author, config, authored_mesh, cooked_path)},
            "editor_export": {"filename": mesh_export.name,
                              "sha256": hashlib.sha256(mesh_export.read_bytes()).hexdigest()},
            "importer": "Legacy FbxFactory import, inspected through the UE StaticMeshExporterOBJ LOD0 export",
            "projection": "Orthographic 128-unit square view of the 80-unit XY mesh",
            "color": "UE MobileBasePassRendering.cpp OUTPUT_GAMMA_SPACE; MobileBasePassPixelShader.usf "
                     "unlit emissive, square-root RGB, opaque alpha zero; FClearValueBinding::Black",
        },
        "indices": {"count": sum(map(len, faces)), "unique_vertex_count": len(positions), "byte_width": cooked_mesh["gpu_index_width"] // 8,
                    "effective": cooked_mesh["indices"]},
        "authored_vertices": [{"position_xyz": positions[index], "uv": uvs[uv_index]}
                              for index, uv_index in dict(vertex for face in faces for vertex in face).items()],
        "projection_ortho_width": ortho_width,
        "projected_geometry": {"corners": corners, "triangles": triangles, "coordinate_tolerance_px": 0.125},
        "texture": {"dimensions": tex_size, "rgba8_rows": texels, "origin": "top-left", "tolerance": 0},
        "attachment": {
            "color_slot": 0, "dimensions": [width, height], "viewport_dimensions": [width, height],
            "backing_extent": "At least viewport dimensions; UE SceneTextures.cpp can retain larger extents from a prior view family.",
            "formats": ["R8G8B8_UNORM", "R8G8B8A8_UNORM", "B8G8R8A8_UNORM"],
            "samples": samples, "origin": "top-left",
            "tolerance_rgba8": {"before": 0, "after": [1, 1, 1, 0]},
        },
    }
    output.write_text(json.dumps(reference, indent=2) + "\n")


if __name__ == "__main__":
    folder = Path(__file__).resolve().parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fixture", type=Path, default=folder.parent / "unreal")
    parser.add_argument("--mesh-export", type=Path, default=folder / "authored-lod0_Internal.obj")
    parser.add_argument("--output", type=Path, default=folder / "fixture-reference.json")
    args = parser.parse_args()
    write_reference(args.fixture, args.mesh_export, args.output)
