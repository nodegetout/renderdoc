"""Export LOD 0 from the authored Unreal asset before examining any replay."""

from pathlib import Path
import unreal

mesh = unreal.load_asset("/Game/A3Fixture/A3_IndexedTexturedQuad")
if not mesh:
    raise RuntimeError("Missing A3 static mesh")

task = unreal.AssetExportTask()
task.set_editor_property("object", mesh)
task.set_editor_property("filename", str(Path(__file__).resolve().parent / "authored-lod0.obj"))
task.set_editor_property("automated", True)
task.set_editor_property("prompt", False)
task.set_editor_property("replace_identical", True)
if not unreal.Exporter.run_asset_export_task(task):
    raise RuntimeError(f"Static mesh export failed: {task.get_editor_property('errors')}")
