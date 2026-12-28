"""Run inside the released Mac qrenderdoc with --ui-python and A3_GUI_CONFIG."""
import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import subprocess
import time
import traceback

import renderdoc as rd

config = json.loads(Path(os.environ["A3_GUI_CONFIG"]).read_text())
output = Path(config["output"])
ctx = pyrenderdoc
replay = ctx.Replay()
capture_path = output / "unreal-android-vulkan.rdc"
result_path = output / "gui-validation.json"
package = config["package"]
serial = config["serial"]
hostname = "adb://" + serial
api = config["api"]
result = {"status": "running", "gui_pid": os.getpid(), "package": package,
          "android_serial": serial, "qrenderdoc_version": config["qrenderdoc_version"],
          "service_sha256": config["service_sha256"], "apk_sha256": config["apk_sha256"],
          "capture_open_before_reopen": None}


def write_result():
    pending = result_path.with_suffix(".json.tmp")
    pending.write_text(json.dumps(result, indent=2) + "\n")
    pending.replace(result_path)


def record(phase, **fields):
    result.update(fields)
    result["phase"] = phase
    write_result()


def wait_for(probe, description, seconds):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        value = probe()
        if value:
            return value
        time.sleep(0.25)
    raise RuntimeError("Timed out waiting for " + description)


def connected():
    host = replay.CurrentRemote()
    return host.IsValid() and host.Hostname() == hostname and host.IsConnected()


def adb(*args, check=True):
    return subprocess.run([config["adb"], "-s", serial, *args],
                          capture_output=True, text=True, check=check, timeout=30)


def running_pids():
    process = adb("shell", "pidof", package, check=False)
    if process.returncode == 1 and not process.stdout.strip() and not process.stderr.strip():
        return []
    process.check_returncode()
    pids = process.stdout.split()
    if not pids or any(not pid.isdigit() for pid in pids):
        raise RuntimeError(f"Invalid A3 process IDs: {process.stdout!r}")
    return [int(pid) for pid in pids]


def activity_pid():
    pids = running_pids()
    if not pids:
        return None
    activities = adb("shell", "dumpsys", "activity", "top").stdout
    component = re.escape(config["executable"])
    match = re.search(r"(?m)^ *ACTIVITY " + component + r" [^\n]*?\bpid=(\d+)\b[^\n]*", activities)
    if match and int(match[1]) in pids:
        (output / "player-activity-process.txt").write_text(match[0].strip() + "\n")
        return int(match[1])
    return None


def connect_device():
    model = adb("shell", "getprop", "ro.product.model").stdout.strip()
    assert model == config["model"], model
    gui_config = ctx.Config()
    gui_config.UpdateEnumeratedProtocolDevices()
    hosts = gui_config.GetRemoteHosts()
    candidates = [host for host in hosts if host.Hostname() == hostname]
    assert len(candidates) == 1, f"GUI did not enumerate the authorized Android host {hostname}"
    host = candidates[0]
    record("connect", replay_host=host.Name(), replay_hostname=hostname, android_model=model)
    ctx.ConnectToRemoteServer(host)
    wait_for(connected, "the GUI's PLC110 remote context", 120)


def capture_digest():
    checksum = hashlib.sha256()
    with capture_path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            checksum.update(chunk)
    return checksum.hexdigest()


def acquire_capture():
    baseline = adb("shell", "date '+%m-%d %H:%M:%S.000'").stdout.strip()
    assert re.fullmatch(r"\d\d-\d\d \d\d:\d\d:\d\d\.\d{3}", baseline), baseline
    result["logcat_start_device_time"] = baseline

    assert not running_pids(), "An A3 game instance was already running before GUI launch"
    ctx.ShowCaptureDialog()
    dialog = ctx.GetCaptureDialog()
    dialog.SetInjectMode(False)
    settings = dialog.Settings()
    settings.autoStart = False
    settings.numQueuedFrames = 0
    settings.options.apiValidation = False
    dialog.SetSettings(settings)
    dialog.SetExecutableFilename(config["executable"])
    dialog.SetWorkingDirectory("")
    dialog.SetCommandLine("")
    record("launch", executable=config["executable"], remote_drivers=list(replay.GetRemoteSupport()))
    connection = dialog.Launch()
    assert connection is not None, "Capture dialog did not return a live connection"
    connection.PreventAutoClose()
    pid = wait_for(activity_pid, "the process hosting the A3 launch activity", 45)
    record("wait_for_game", player_pid=pid, package_pids_after_launch=running_pids())
    wait_for(lambda: connection.IsConnected() and api in connection.GetAPIs(),
             "live Vulkan target control", 150)
    record("wait_for_runtime_evidence", target=connection.Target(),
           target_hostname=connection.Hostname(), target_friendly_hostname=connection.FriendlyHostname())
    (output / "player-before-exit.txt").write_text(
        adb("shell", "ps", "-p", ",".join(map(str, running_pids())), "-o", "PID,PPID,NAME,ARGS").stdout)

    def runtime_evidence():
        logs = adb("logcat", "-d", "-T", baseline, f"--pid={pid}").stdout
        (output / "player-logcat.log").write_text(logs)
        lines = logs.splitlines()
        needles = [next((line for line in lines if re.search(pattern, line)), None)
                   for pattern in config["runtime_log_regex"]]
        assert pid in running_pids(), f"Unreal PID {pid} exited before confirmation"
        return needles if all(needles) else None

    evidence = wait_for(runtime_evidence, "UE version, Development, Vulkan RHI and mobile forward scene evidence", 180)
    (output / "player-runtime.txt").write_text("\n".join(evidence) + "\n")
    record("capture", player_runtime_evidence=evidence)
    connection.TimedCapture(0.0, 1)
    captures = wait_for(connection.GetCaptures, "the triggered frame", 100)
    assert len(captures) == 1 and captures[0].api == api, captures
    capture, = captures
    record("save", capture_id=capture.captureID, captured_frame=capture.frameNumber, capture_api=capture.api)
    connection.SaveCapture(capture.captureID, str(capture_path))

    def saved_capture_driver():
        if not capture_path.is_file() or not capture_path.stat().st_size:
            return None
        reader = rd.OpenCaptureFile()
        try:
            if not reader.OpenFile(str(capture_path), "rdc", None).OK():
                return None
            section = reader.FindSectionByType(rd.SectionType.FrameCapture)
            return reader.DriverName() if section >= 0 and reader.GetSectionContents(section) else None
        finally:
            reader.Shutdown()

    driver = wait_for(saved_capture_driver, "a complete RDC saved on the Mac", 120)
    assert driver == api, driver
    checksum = capture_digest()
    (output / "capture.sha256").write_text(f"{checksum}  {capture_path.name}\n")
    record("exit", saved_capture=str(capture_path), sha256=checksum,
           capture_bytes=capture_path.stat().st_size, capture_driver=driver)

    assert pid in running_pids(), f"A3 game process {pid} disappeared before exit"
    adb("shell", "am", "force-stop", package)
    wait_for(lambda: not running_pids(), "the A3 game process to exit", 30)
    exited = adb("shell", "pidof", package, check=False)
    (output / "player-after-exit.txt").write_text(
        f"adb -s {serial} shell pidof {package} returned {exited.returncode}\n"
        f"stdout: {exited.stdout!r}\nstderr: {exited.stderr!r}\n")
    assert exited.returncode == 1 and not exited.stdout.strip() and not exited.stderr.strip(), exited
    record("ready_to_reopen", player_pid_before_exit=pid, player_pid_after_exit=None,
           remote_connected_after_exit=connected(), capture_open_before_reopen=ctx.IsCaptureLoaded())
    return checksum


def reopen_capture(checksum):
    assert not ctx.IsCaptureLoaded(), "GUI already loaded a capture"
    assert not running_pids() and connected(), "A3 game is still running or remote context changed"
    transfers = []
    ctx.InvokeOntoUIThread(lambda: transfers.append(replay.CopyCaptureToRemote(
        str(capture_path), ctx.GetMainWindow().Widget())))
    remote_path, = wait_for(lambda: transfers, "the GUI transfer to PLC110", 120)
    assert remote_path, "Could not copy the saved local capture to PLC110"
    record("load", remote_replay_copy=remote_path)
    ctx.LoadCapture(remote_path, rd.ReplayOptions(), str(capture_path), False, True)
    assert ctx.IsCaptureLoaded() and connected(), "GUI did not load the capture from the PLC110 remote context"
    assert ctx.IsCaptureLocal() and Path(ctx.GetCaptureFilename()).resolve() == capture_path.resolve()
    assert capture_digest() == checksum and not running_pids()
    record("inspect", reopened_local_capture=ctx.GetCaptureFilename(), sha256_after_reopen=checksum,
           capture_source_file_local=ctx.IsCaptureLocal(), replay_remote_connected=connected())


try:
    write_result()
    connect_device()
    checksum = acquire_capture()
    reopen_capture(checksum)
    inspector = runpy.run_path(config["inspect_script"])
    config["expected_capture_sha256"] = checksum
    inspector["inspect_capture"](ctx, ctx.GetBlockingController(), output, config, record)
    assert connected() and not running_pids()
    result["status"] = "pass"
    record("done", gui_debug_messages=[
        {"event_id": message.eventId, "category": str(message.category),
         "severity": str(message.severity), "source": str(message.source),
         "message_id": message.messageID, "description": message.description}
        for message in ctx.DebugMessages()])
except Exception:
    result["status"] = "fail"
    result["error"] = traceback.format_exc()
    if result.get("player_pid") and result.get("logcat_start_device_time"):
        try:
            logs = adb("logcat", "-d", "-T", result["logcat_start_device_time"],
                       f"--pid={result['player_pid']}", check=False)
            (output / "player-logcat.log").write_text(logs.stdout + logs.stderr)
        except Exception:
            result["logcat_error"] = traceback.format_exc()
    if not ctx.IsCaptureLoaded() and result.get("player_pid"):
        try:
            if result["player_pid"] in running_pids():
                adb("shell", "am", "force-stop", package)
                wait_for(lambda: not running_pids(), "the failed A3 game process to exit", 30)
                result["failed_player_stopped"] = True
        except Exception:
            result["cleanup_error"] = traceback.format_exc()
    write_result()
    raise
