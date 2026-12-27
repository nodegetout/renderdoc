import collections
import hashlib
import json
import struct
import sys
from pathlib import Path

import renderdoc as rd

def walk(actions):
    for action in actions:
        yield action
        yield from walk(action.children)

rd.InitialiseReplay(rd.GlobalEnvironment(), [])
capture = rd.OpenCaptureFile()
controller = None
try:
    opened = capture.OpenFile(sys.argv[1], "", None)
    assert opened.code == rd.ResultCode.Succeeded, opened.Message()
    opened, controller = capture.OpenCapture(rd.ReplayOptions(), None)
    assert opened.code == rd.ResultCode.Succeeded, opened.Message()
    assert controller.GetAPIProperties().pipelineType == rd.GraphicsAPI.Metal
    textures = {t.resourceId: t for t in controller.GetTextures()}
    resources = {r.resourceId: r for r in controller.GetResources()}
    actions = list(walk(controller.GetRootActions()))
    draws = [a for a in actions if a.flags & rd.ActionFlags.Drawcall]
    assert len(draws) == 3, [(a.eventId, a.customName, a.numIndices) for a in draws]
    before, target, blit = draws
    assert before.numIndices == 3 and target.numIndices == 6
    assert target.outputs[0] == before.outputs[0]
    assert textures[target.outputs[0]].width == textures[target.outputs[0]].height == 128
    assert any("E1 Game View A2 Indexed Textured Quad" in a.customName for a in actions)
    colors = [(224,48,32),(40,200,72),(40,88,232),(240,192,56)]
    background = (16,32,48)
    report = {}
    reference = json.loads((Path(sys.argv[1]).parent / "apple-replay/reference-rgb.json").read_text())
    for phase, draw in [("before", before), ("after", target)]:
        controller.SetFrameEvent(draw.eventId, True)
        resource = draw.outputs[0]
        image = bytes(controller.GetTextureData(resource, rd.Subresource()))
        assert len(image) == 128*128*4, (phase, len(image))
        counts = collections.Counter(image[offset:offset+4] for offset in range(0,len(image),4))
        report[phase] = {"event":draw.eventId, "rgba_counts":{color.hex(): c for color,c in counts.items()},
                         "rgb_sha256":hashlib.sha256(b"".join(image[i:i+3] for i in range(0, len(image),4))).hexdigest()}
        assert report[phase]["rgb_sha256"] == reference[phase], (phase, report[phase])
        samples = []
        for x,y in [(44,44),(84,44),(44,84),(84,84),(7,64),(8,8)]:
            picked = controller.PickPixel(resource,x,y,rd.Subresource(),rd.CompType.Typeless)
            samples.append(tuple(round(255*v) for v in picked.floatValue[:3]))
        assert samples == ([background]*4 if phase == "before" else colors)+[colors[0],background], (phase,samples)
        report[phase]["rgb_samples"] = samples
    index = next(r for r in controller.GetBuffers()
                 if any(u.eventId == target.eventId and u.usage == rd.ResourceUsage.IndexBuffer
                        for u in controller.GetUsage(r.resourceId)))
    indices = struct.unpack("<6H", bytes(controller.GetBufferData(index.resourceId, 0, 12)))
    assert indices == (2,0,3,3,0,1), indices
    report["index_buffer"] = dict(resource=str(index.resourceId), name=resources[index.resourceId].name, values=indices)
    bindings = controller.GetPipelineState().GetReadOnlyResources(rd.ShaderStage.Pixel, True)
    source = next(b for b in bindings if b.access.arrayElement == 0)
    assert resources[source.descriptor.resource].name == "A2_Quadrants_RGBA8"
    assert textures[source.descriptor.resource].width == textures[source.descriptor.resource].height == 2
    rgba = bytes(controller.GetTextureData(source.descriptor.resource, rd.Subresource()))
    assert rgba == b"".join(bytes(color + (255,)) for color in colors), rgba.hex()
    report["fragment_texture"] = dict(resource=str(source.descriptor.resource), slot=source.access.arrayElement, bytes=rgba.hex())
    print(json.dumps(report, indent=2))
finally:
    if controller is not None:
        controller.Shutdown()
    capture.Shutdown()
    rd.ShutdownReplay()
