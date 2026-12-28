"""Run via qrenderdoc --ui-python with M2_CAPTURE_CONFIG."""
import hashlib
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import time
import traceback

import renderdoc as rd

config = json.loads(Path(os.environ["M2_CAPTURE_CONFIG"]).read_text())
output = Path(config["output"])
target = Path(config["executable"])
capture_path = output / config.get("filename", "unreal-macos-metal.rdc")
result_path = output / "capture-gui.json"
result = {"status": "running", "gui_pid": os.getpid(), "target_executable": str(target)}


def record(phase, **fields):
    result.update(phase=phase, **fields)
    pending = result_path.with_suffix(".tmp")
    pending.write_text(json.dumps(result, indent=2) + "\n")
    pending.replace(result_path)
    print("M2 " + phase)


def wait_for(probe, description, seconds):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        value = probe()
        if value:
            return value
        time.sleep(0.25)
    raise RuntimeError("Timed out waiting for " + description)


def targets(parent=None):
    listed = subprocess.check_output(["/bin/ps", "-axo", "pid=,ppid=,command="], text=True)
    matches = []
    for line in listed.splitlines():
        values = line.split(None, 2)
        if len(values) == 3:
            pid, ppid, command = values
            if parent is not None and int(ppid) != parent:
                continue
            if command == str(target) or command.startswith(str(target) + " "):
                matches.append((int(pid), command))
    return matches


def game_ready():
    patterns = config.get("ready_patterns", [])
    if not patterns:
        return ["No player log markers requested"]
    log = output / "player.log"
    if not log.is_file():
        return None
    lines = log.read_text(errors="replace").splitlines()
    found = [next((line for line in lines if re.search(pattern, line)), None) for pattern in patterns]
    return found if all(found) else None


def complete_rdc():
    if not capture_path.is_file() or not capture_path.stat().st_size:
        return None
    reader = rd.OpenCaptureFile()
    try:
        if not reader.OpenFile(str(capture_path), "rdc", None).OK():
            return None
        if reader.FindSectionByType(rd.SectionType.FrameCapture) < 0:
            return None
        return reader.DriverName()
    finally:
        reader.Shutdown()


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def capture_player_window(pid):
    tool = config.get("window_capture")
    if not tool:
        return None
    screenshot = output / "ue-player-window.png"
    note = output / "player-screenshot.log"
    try:
        process = subprocess.run([tool, str(pid), screenshot], stdout=subprocess.PIPE,
                                 stderr=subprocess.STDOUT, text=True, timeout=15)
        note.write_text(process.stdout)
        if process.returncode == 0 and screenshot.stat().st_size > 0:
            return str(screenshot)
    except (OSError, subprocess.TimeoutExpired) as error:
        note.write_text(str(error) + "\n")
    return None


def acquire():
    assert not targets(), targets()
    assert not capture_path.exists(), capture_path
    pyrenderdoc.ShowCaptureDialog()
    dialog = pyrenderdoc.GetCaptureDialog()
    dialog.SetInjectMode(False)
    settings = dialog.Settings()
    settings.autoStart = False
    settings.numQueuedFrames = 0
    settings.options.apiValidation = False
    settings.options.hookIntoChildren = False
    dialog.SetSettings(settings)
    dialog.SetExecutableFilename(str(target))
    dialog.SetWorkingDirectory(str(config.get("working_directory", target.parent)))
    dialog.SetCommandLine(config["command_line"])
    dialog.SetEnvironmentModifications([
        rd.EnvironmentModification(rd.EnvMod.Set, rd.EnvSep.NoSep, "MTL_CAPTURE_ENABLED", "1"),
        rd.EnvironmentModification(rd.EnvMod.Set, rd.EnvSep.NoSep, "RENDERDOC_METAL_CAPTURE_QUEUE", "1"),
    ])
    dialog.SaveSettings(str(output / "capture-settings.cap"))
    record("launch", command_line=config["command_line"])
    connection = dialog.Launch()
    assert connection is not None, "Capture dialog did not produce a live connection"
    connection.PreventAutoClose()
    players = wait_for(lambda: targets(os.getpid()), "qrenderdoc's A3 child process", 30)
    assert len(players) == 1, players
    (pid, command), = players
    record("connect", player_pid=pid, player_command=command)
    wait_for(lambda: connection.IsConnected() and "Metal" in connection.GetAPIs(),
             "active Metal on the qrenderdoc live connection", 120)
    runtime = wait_for(game_ready, "player runtime markers", 120)
    assert connection.IsConnected(), "Target lost the connection before capture"
    assert not connection.GetCaptures(), "Capture existed before GUI trigger"
    record("trigger", target=connection.Target(), active_apis=list(connection.GetAPIs()),
           player_runtime=runtime, prior_capture_count=0,
           player_screenshot=capture_player_window(pid))
    queued_frame = config.get("queued_frame")
    if queued_frame is None:
        connection.TimedCapture(0.0, 1)
    else:
        connection.QueueCapture(queued_frame, 1)
    captures = wait_for(connection.GetCaptures, "the triggered frame", 140)
    capture, = captures
    assert capture.api == "Metal" and 0 < capture.frameNumber < 0xFFFFFFFF, captures
    if queued_frame is not None:
        assert capture.frameNumber == queued_frame, (queued_frame, capture.frameNumber)
    record("save", capture_id=capture.captureID, frame_number=capture.frameNumber, api=capture.api)
    connection.SaveCapture(capture.captureID, str(capture_path))
    assert wait_for(complete_rdc, "a complete RDC saved by the live GUI", 90) == "Metal"
    checksum = sha256(capture_path)
    (output / "capture.sha256").write_text(f"{checksum}  {capture_path.name}\n")
    before_exit = targets(os.getpid())
    assert before_exit and before_exit[0][0] == pid, before_exit
    record("exit", sha256=checksum, capture_bytes=capture_path.stat().st_size,
           capture_file=str(capture_path), player_before_exit=before_exit)
    os.kill(pid, signal.SIGTERM)
    wait_for(lambda: not targets(), f"player PID {pid} to exit", 35)
    wait_for(lambda: not connection.IsConnected(), "live target control to disconnect", 15)
    assert not pyrenderdoc.IsCaptureLoaded()
    record("saved_and_player_exited", status="passed", player_after_exit=targets(),
           capture_loaded_in_acquisition_gui=False, target_connected_after_exit=False)


try:
    acquire()
except BaseException:
    record("aborted", status="failed", traceback=traceback.format_exc())
    raise
