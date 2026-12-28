#!/usr/bin/env python3
"""Launch A3 via qrenderdoc, save one requested Metal frame, and exit A3."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shlex
import signal
import subprocess
import time

HERE = Path(__file__).resolve().parent
BUILD = HERE.parents[2]


def output(*argv):
    return subprocess.check_output(argv, stderr=subprocess.STDOUT, text=True, timeout=30)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--player", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True, help="New directory for this run")
    parser.add_argument("--gui", type=Path, default=BUILD / "bin/qrenderdoc.app/Contents/MacOS/qrenderdoc")
    parser.add_argument("--library", type=Path, default=BUILD / "lib/librenderdoc.dylib")
    parser.add_argument("--working-directory", type=Path)
    parser.add_argument("--window-capture", type=Path, default=HERE / "capture-player-window")
    parser.add_argument("--gui-timeout", type=float, default=360)
    parser.add_argument("--extra-player-args", nargs=argparse.REMAINDER, default=[])
    args = parser.parse_args()
    player = args.player.resolve(strict=True)
    gui = args.gui.resolve(strict=True)
    library = args.library.resolve(strict=True)
    run = args.output.resolve()
    run.mkdir(parents=True, exist_ok=False)

    command = ["-sm5", "-windowed", "-ResX=640", "-ResY=480", "-NoSound", "-stdout",
               "-FullStdOutLogOutput", f"-ABSLOG={run/'player.log'}", "-M2RenderDoc",
               f"-M2RenderDocLibrary={library}", *args.extra_player_args]
    settings = dict(output=str(run), executable=str(player), command_line=shlex.join(command),
                    working_directory=str(args.working_directory.resolve(strict=True)
                                          if args.working_directory else player.parent),
                    ready_patterns=[
                        r"M2 RenderDoc UE Metal queue registered=1\b",
                        r"M2 fixture pass=M2_A3_IndexedTexturedQuad_128\b",
                        r"A3 scene ready\b",
                        r"M2 game runtime UE=5\.7\.4[^ ]* Development=1 ARM64=1 "
                        r"RHI=Metal\b.*\bMetalSubmissionThread=0\b",
                    ])
    config = run / "config.json"
    if args.window_capture.is_file():
        settings["window_capture"] = str(args.window_capture.resolve())
    config.write_text(json.dumps(settings, indent=2) + "\n")
    (run / "host-build.txt").write_text(output(gui, "--version") +
                                     output("/usr/bin/file", player, gui, library) +
                                     output("/usr/bin/shasum", "-a", "256", player, library, gui))
    env = {**os.environ, "M2_CAPTURE_CONFIG": str(config)}
    with (run / "qrenderdoc.log").open("w") as log:
        process = subprocess.Popen([gui, "--ui-python", HERE / "acquire-gui.py"],
                                   cwd=run, env=env, stdout=log, stderr=subprocess.STDOUT)
        report_file = run / "capture-gui.json"
        report = None
        try:
            deadline = time.monotonic() + args.gui_timeout
            while time.monotonic() < deadline:
                if report_file.is_file():
                    report = json.loads(report_file.read_text())
                    if report["status"] == "passed":
                        print(report["capture_file"], flush=True)
                        return
                    if report["status"] == "failed":
                        raise RuntimeError(report["traceback"])
                if process.poll() is not None:
                    raise RuntimeError(f"qrenderdoc exited with code {process.returncode}")
                time.sleep(.25)
            raise RuntimeError(f"Timed out waiting for qrenderdoc acquisition. See {report_file}.")
        finally:
            if process.poll() is None:
                processes = output("/bin/ps", "-axo", "pid=,ppid=,command=")
                for line in processes.splitlines():
                    fields = line.split(None, 2)
                    if len(fields) != 3:
                        continue
                    pid, ppid, command_line = fields
                    if int(ppid) == process.pid and (
                       command_line == str(player) or command_line.startswith(str(player) + " ")):
                        os.kill(int(pid), signal.SIGTERM)
                process.terminate()
                process.wait(timeout=20)


if __name__ == "__main__":
    main()
