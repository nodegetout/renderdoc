#!/usr/bin/env python3
"""Verify a saved E2 RDC in a fresh qrenderdoc and record its window."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import time

HERE = Path(__file__).resolve().parent
WORK = HERE.parent
REPO = next(parent for parent in HERE.parents if (parent / "docs/validation/M2").is_dir())
DEFAULT_BIN = REPO / "build-macos-arm64" / "bin/qrenderdoc.app/Contents/MacOS/qrenderdoc"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--editor-pid", type=int, help="Require editor exit and validate auto-open evidence")
    parser.add_argument("--auto-report", type=Path, default=WORK / "replay/auto/replay-report.json")
    parser.add_argument("--gui", type=Path, default=DEFAULT_BIN)
    fixture = parser.add_mutually_exclusive_group()
    fixture.add_argument("--fixture", type=Path, default=WORK / "unreal")
    fixture.add_argument("--fixture-archive", type=Path, help="ZIP containing the original project inputs")
    parser.add_argument("--native", type=Path, default=WORK / "native/target.rgba")
    parser.add_argument("--output", type=Path, default=WORK / "replay/reopen")
    parser.add_argument("--timeout", type=float, default=900)
    args = parser.parse_args()

    provenance = {}
    if args.editor_pid is not None:
        process = subprocess.run(["/bin/ps", "-p", str(args.editor_pid), "-o", "command="],
                                 capture_output=True, text=True, check=False)
        if process.stdout.strip():
            parser.error(f"Captured editor PID {args.editor_pid} still exists: {process.stdout.strip()}")
        provenance = {"E2_AUTO_REPORT": str(args.auto_report.resolve(strict=True)),
                      "E2_EDITOR_PID": str(args.editor_pid), "E2_REPLAY_MODE": "reopen"}
    capture = args.capture.resolve(strict=True)
    gui = args.gui.resolve(strict=True)
    native = args.native.resolve(strict=True)
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    env = {**os.environ, "E2_REPLAY_MODE": "standalone", **provenance,
           "E2_EXPECT_CAPTURE": str(capture), "E2_REPLAY_OUTPUT": str(output), "E2_NATIVE_RGBA": str(native)}
    if args.fixture_archive:
        env["E2_FIXTURE_ARCHIVE"] = str(args.fixture_archive.resolve(strict=True))
    else:
        env["E2_FIXTURE_ROOT"] = str(args.fixture.resolve(strict=True))
    with (output / "qrenderdoc.log").open("w") as log:
        child = subprocess.Popen([gui, capture, "--ui-python", HERE / "inspect-e2.py"],
                                 env=env, stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
        report_file = output / "replay-report.json"
        deadline = time.monotonic() + args.timeout
        while time.monotonic() < deadline:
            if report_file.is_file():
                report = json.loads(report_file.read_text())
                if report["status"] == "fail":
                    raise RuntimeError(report["traceback"])
                if report["status"] == "pass":
                    assert report["qrenderdoc_pid"] == child.pid
                    window = HERE / "capture-gui-window"
                    if not window.is_file():
                        source = REPO / "docs/validation/A3/gui/capture-gui-window.swift"
                        window = output / "capture-gui-window"
                        subprocess.run(["/usr/bin/swiftc", source, "-o", window], check=True)
                    time.sleep(5)
                    subprocess.run([window, str(child.pid), output / "qrenderdoc-selected-draw.png"], check=True)
                    print(report_file)
                    return
            if child.poll() is not None:
                raise RuntimeError(f"qrenderdoc exited with status {child.returncode}")
            time.sleep(.5)
        raise RuntimeError(f"Timed out waiting for qrenderdoc PID {child.pid}. See {output}.")


if __name__ == "__main__":
    main()
