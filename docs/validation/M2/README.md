# M2 · UE 5.7.4 独立游戏的 Metal 抓帧

[验收计划及逐事件结果](../../../Engine_Android_Validation_Plan.md#m2--unreal-macos-metal-独立游戏) · [工程源码与构建脚本](unreal-project-source.zip) · [捕获文件压缩包](capture/unreal-macos-metal.rdc.zip) · [本机回放报告](replay/replay-report.json) · [SHA-256 清单](SHA256SUMS)

## 重开并复核已保存的帧

在仓库根目录执行以下命令。工作目录中会生成原始 `.rdc`、UE 样例源码和一次新的 qrenderdoc 回放报告。使用本分支的 arm64 qrenderdoc 及配套动态库，Mac 需要有能读取该 Apple GPU trace 的 `gpudebug`。本次主机版本见[环境记录](build/environment.json)。

```sh
evidence="$PWD/docs/validation/M2"
work="$(mktemp -d)"
(cd "$evidence" && shasum -a 256 -c SHA256SUMS)
unzip -q "$evidence/capture/unreal-macos-metal.rdc.zip" -d "$work"
(cd "$work" && shasum -a 256 -c "$evidence/capture/capture.sha256")
cp "$evidence/capture/capture-gui.json" "$work/"
unzip -q "$evidence/unreal-project-source.zip" -d "$work/unreal"
M2_BUILD_DIR="$PWD/build-macos-arm64" M2_UNREAL_DIR="$work/unreal" \
    "$evidence/verify/run-replay.sh" "$work/unreal-macos-metal.rdc" \
    "$evidence/native/game.log" "$work/replay" "$evidence/native/target.rgba"
```

## 重新构建与抓帧

解压工程后按包内 `README-m2.md` 准备 UE 5.7.4 和 Metal 工具链。运行 `./build-m2.sh all` 构建 arm64 Development 游戏，再运行 `./run-smoke-m2.sh`，得到独立于 RenderDoc 的 Metal 读回结果。抓取新帧可从仓库根目录执行下列命令。`work` 和 `evidence` 沿用上面的目录，`UE574` 指向本机引擎源码根目录。

```sh
(cd "$work/unreal" && ./build-m2.sh all && ./run-smoke-m2.sh)
swiftc docs/validation/A3/gui/capture-gui-window.swift -o "$work/capture-window"
python3 "$evidence/verify/launch-capture.py" \
    --player "$work/unreal/package/Mac/A3Fixture.app/Contents/MacOS/A3Fixture" \
    --gui "$PWD/build-macos-arm64/bin/qrenderdoc.app/Contents/MacOS/qrenderdoc" \
    --library "$PWD/build-macos-arm64/lib/librenderdoc.dylib" \
    --window-capture "$work/capture-window" --output "$work/acquisition"
```

脚本通过 qrenderdoc 的 CaptureDialog 启动游戏、等待原生 Metal 队列就绪并请求一帧，保存文件后退出游戏。再次执行上一节的回放命令时，传入新捕获以及本次原生运行的日志和 RGBA 文件。捕获时的进程、抓帧号、活动 API 和退出状态见[抓帧记录](capture/capture-gui.json)，构建、烘焙、打包和采集的原始输出见[日志包](build/build-and-capture-logs.zip)。
