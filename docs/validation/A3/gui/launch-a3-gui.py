#!/usr/bin/env python3
"""Deploy the A3 APK and let Mac qrenderdoc drive capture and remote reopening."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import time

HERE = Path(__file__).resolve().parent
BUILD = HERE.parents[3] / "build-macos-arm64"
COMMIT = "02f93d96ea0e0a3cf6493defad5e9c831b6d1da5"
DEVICE = "3B6F66E8GCL0JFZ2"
MODEL = "PLC110"
PACKAGE = "org.renderdoc.a3unreal"
SERVICE = "org.renderdoc.renderdoccmd.arm64"
RUNTIME_LOG_REGEX = [r"A3 runtime UE=5\.7\.4\S* Development=1 RHI=Vulkan MobileShadingPath=0\b",
                     r"A3 scene ready\b"]
SERVICE_SHA256 = "f93e74890b3a4ea86079dc4ef444a56b6f1a20fad6aa7cc423aa756a971e7a2f"


def run(*argv, check=True, timeout=30):
    return subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          check=check, timeout=timeout, text=True)


def sha256(path):
    checksum = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            checksum.update(chunk)
    return checksum.hexdigest()


def require(test, message):
    if not test:
        raise RuntimeError(message)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--adb", type=Path, default=Path("/Volumes/Workshop/AndroidSDK/platform-tools/adb"))
    parser.add_argument("--app", type=Path, default=BUILD / "release-02f93d96e/dist/RenderDoc.app")
    parser.add_argument("--apk", type=Path, required=True)
    parser.add_argument("--reference-file", type=Path, required=True)
    parser.add_argument("--inspect-script", type=Path, default=HERE.parent / "verify/inspect-a3.py")
    parser.add_argument("--ready-regex", action="append",
                        help="Add a required PID-scoped Unreal log marker.")
    parser.add_argument("--output", type=Path, required=True, help="New directory for one capture run.")
    args = parser.parse_args()

    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    app = args.app.resolve(strict=True)
    gui = app / "Contents/MacOS/qrenderdoc"
    apk = args.apk.resolve(strict=True)
    adb_path = args.adb.resolve(strict=True)
    reference = output / "fixture-reference.json"
    reference.write_bytes(args.reference_file.resolve(strict=True).read_bytes())
    inspector = args.inspect_script.resolve(strict=True)
    service_apk = app / f"Contents/plugins/android/{SERVICE}.apk"
    version = run(gui, "--version").stdout.strip()
    service_sha = sha256(service_apk)
    require(COMMIT in version, f"Expected qrenderdoc {COMMIT}, got {version}")
    require(service_sha == SERVICE_SHA256, f"Unexpected service APK hash {service_sha}")
    patterns = RUNTIME_LOG_REGEX + (args.ready_regex or [])
    for pattern in patterns:
        re.compile(pattern)

    def device(*argv, check=True, timeout=30):
        return run(adb_path, "-s", DEVICE, *argv, check=check, timeout=timeout)

    def save(filename, command_result):
        (output / filename).write_text(command_result.stdout)
        return command_result.stdout

    devices = save("adb-devices.txt", run(adb_path, "devices", "-l"))
    require(any(line.split()[:2] == [DEVICE, "device"] for line in devices.splitlines()),
            f"ADB has no authorized device with A2 serial {DEVICE}. See {output / 'adb-devices.txt'}")
    require(device("shell", "getprop", "ro.product.model").stdout.strip() == MODEL,
            "ADB device model did not match PLC110")
    require("arm64-v8a" in device("shell", "getprop", "ro.product.cpu.abilist").stdout.strip().split(","),
            "ADB device has no arm64-v8a ABI")
    services = device("shell", "pm", "list", "packages", "org.renderdoc.renderdoccmd").stdout.splitlines()
    expected_services = {f"package:{SERVICE}", "package:org.renderdoc.renderdoccmd.arm32"}
    require(set(services) <= expected_services,
            f"Unexpected RenderDoc services present. Check compatibility before connecting: {services}")

    def installed_sha(package, allow_missing=False):
        paths = device("shell", "pm", "path", package, check=False).stdout.splitlines()
        if allow_missing and not paths:
            return None
        require(len(paths) == 1 and paths[0].startswith("package:"),
                f"Expected one installed APK path for {package}, got {paths}")
        return device("shell", "sha256sum", paths[0][len("package:"):]).stdout.strip()

    if not services or installed_sha(SERVICE).split()[0] != service_sha:
        # A signature or version mismatch must fail without an uninstall.
        sdk = int(device("shell", "getprop", "ro.build.version.sdk").stdout.strip())
        force_queryable = ["--force-queryable"] if sdk >= 30 else []
        installed = device("install", "-r", "-g", *force_queryable, str(service_apk), check=False, timeout=120)
        save("service-install.log", installed)
        require(installed.returncode == 0, f"Could not install RenderDoc service in place: {installed.stdout}")
    service_path_sha = installed_sha(SERVICE)
    require(service_path_sha.split()[0] == service_sha, "Installed service APK hash mismatch")
    service_dump = device("shell", "dumpsys", "package", SERVICE).stdout
    require(f"versionName={COMMIT}" in service_dump and "primaryCpuAbi=arm64-v8a" in service_dump,
            "Unexpected Android service version or ABI")
    (output / "service.txt").write_text(f"{version}\n{service_sha}  {service_apk}\n{service_path_sha}\n"
                                         + service_dump)

    aapt = adb_path.parent.parent / "build-tools/35.0.1/aapt"
    badging = save("game-apk-badging.txt", run(aapt, "dump", "badging", apk))
    pkg_match = re.search(r"^package: name='([^']+)'", badging, re.M)
    activity = re.search(r"^launchable-activity: name='([^']+)'", badging, re.M)
    require(pkg_match and pkg_match[1] == PACKAGE and activity,
            f"Expected the A3 fixture and its launcher in {apk}")
    require("application-debuggable" in badging, f"A3 manifest is missing debuggable flag: {apk}")
    executable = f"{PACKAGE}/{activity[1]}"
    apk_sha = sha256(apk)
    game_path_sha = installed_sha(PACKAGE, allow_missing=True)
    if not game_path_sha or game_path_sha.split()[0] != apk_sha:
        installed = device("install", "-r", str(apk), check=False, timeout=300)
        save("game-install.log", installed)
        require(installed.returncode == 0, f"Could not install the A3 game: {installed.stdout}")
        game_path_sha = installed_sha(PACKAGE)
    else:
        (output / "game-install.log").write_text("The exact APK is already installed.\n")
    require(game_path_sha.split()[0] == apk_sha, "Installed A3 APK hash mismatch")
    activity = save("game-activity.txt", device("shell", "cmd", "package", "resolve-activity",
                                                "--brief", executable))
    require(executable in activity.splitlines(), f"Game activity could not be resolved: {activity}")
    game_dump = save("game-package.txt", device("shell", "dumpsys", "package", PACKAGE))
    require("DEBUGGABLE" in game_dump, "A3 APK is missing Android's debuggable application flag")
    (output / "game-apk.sha256").write_text(f"{apk_sha}  {apk}\n{game_path_sha}\n")

    config = {"output": str(output), "adb": str(adb_path), "serial": DEVICE, "model": MODEL,
              "package": PACKAGE, "executable": executable, "api": "Vulkan",
              "inspect_script": str(inspector), "reference_file": str(reference),
              "require_remote": True, "runtime_log_regex": patterns,
              "qrenderdoc_version": version, "service_sha256": service_sha, "apk_sha256": apk_sha}
    config_path = output / "gui-config.json"
    config_path.write_text(json.dumps(config, indent=2) + "\n")
    env = {**os.environ, "A3_GUI_CONFIG": str(config_path),
           "ANDROID_HOME": str(adb_path.parent.parent), "ANDROID_SDK_ROOT": str(adb_path.parent.parent),
           "PATH": str(adb_path.parent) + os.pathsep + os.environ.get("PATH", "")}
    with (output / "qrenderdoc-capture-replay.log").open("w") as log:
        process = subprocess.Popen([gui, "--ui-python", HERE / "validate-a3-gui.py"],
                                   stdout=log, stderr=subprocess.STDOUT, env=env, start_new_session=True)
    def preserve_gui_diagnostics():
        prefix = f"RDOC {process.pid:06d}:"
        for candidate in sorted(Path("/tmp/RenderDoc").glob("RenderDoc_*.log"), reverse=True):
            with candidate.open(errors="replace") as stream:
                if stream.readline().startswith(prefix):
                    (output / "qrenderdoc-diagnostic.log").write_text(candidate.read_text(errors="replace"))
                    return

    report = output / "gui-validation.json"
    deadline = time.monotonic() + 900
    while time.monotonic() < deadline:
        if report.exists():
            result = json.loads(report.read_text())
            if result["status"] == "pass":
                preserve_gui_diagnostics()
                require(result["gui_pid"] == process.pid, "GUI report PID mismatch")
                shot = run("/usr/bin/swift", HERE / "capture-gui-window.swift", str(process.pid),
                           output / "gui-remote-draw.png", check=False, timeout=120)
                save("gui-screenshot.log", shot)
                require(shot.returncode == 0 and (output / "gui-remote-draw.png").stat().st_size > 0,
                        f"Remote verification passed but the GUI screenshot failed: {shot.stdout}")
                print(report)
                return
            if result["status"] == "fail":
                preserve_gui_diagnostics()
                raise RuntimeError(result.get("error", f"See {report}"))
        require(process.poll() is None, f"qrenderdoc exited before reporting validation. See {output}")
        time.sleep(1)
    preserve_gui_diagnostics()
    raise RuntimeError(f"GUI session {process.pid} did not finish in 900 seconds. See {output}")


if __name__ == "__main__":
    main()
