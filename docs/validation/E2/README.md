# E2 · Unreal Editor Level Viewport 的 Metal 单帧捕获

[验收计划](../../../Engine_Android_Validation_Plan.md#e2--unreal-editor-level-viewport) · [UE 插件安装步骤](plugin/README.md) · [UE 5.7.4 源码补丁](plugin/ue-5.7.4-macos-renderdoc.patch) · [主机工具版本](host/environment.json)

## 工程与捕获入口

样例工程使用 M2 的地图、网格、材质、输入纹理和渲染目标。编辑器模块在当前活动 Level Viewport 的 Debug Canvas 回调中，检查编辑器世界、当前地图和视口身份。它将网格的 LOD0 索引缓冲区和原始纹理绑定到 UE RHI 的验证 pass，再将结果绘入视口。这个 pass 有一个只写入左上角单个像素的先行绘制，便于从同一颜色附件取得目标 draw 执行前的状态。

在 arm64 Mac 上准备 UE 5.7.4 源码和本分支编译的 qrenderdoc，按插件安装步骤应用补丁。下列命令从 RenderDoc 仓库根目录执行。使用新目录解压样例，避免覆盖已有工程。下列路径与包内启动脚本的默认布局一致。

```sh
evidence="$PWD/docs/validation/E2"
e2="$PWD/build-macos-arm64/validation/E2"
export UE_ROOT=/absolute/path/to/UnrealEngine
mkdir -p "$e2/unreal"
unzip -nq "$evidence/unreal-project-source.zip" -d "$e2/unreal"
project="$e2/unreal/A3Fixture/A3Fixture.uproject"
"$UE_ROOT/Engine/Build/BatchFiles/Mac/Build.sh" A3FixtureEditor Mac Development \
    "-Project=$project" -architecture=arm64 -NoHotReloadFromIDE -WaitMutex
```

执行 `"$e2/unreal/scripts/launch-editor.sh" native`。等日志出现 `E2 native Metal readback saved=1` 后，退出该 Editor。以下命令分别校验独立 GPU 读回，并启动启用了插件的 Editor。保持 Perspective Level Viewport 为活动视口，插件命令会在 20 秒后抓帧，然后自动打开同一文件。使用独立的输出目录保留这次运行的结果。

```sh
python3 "$e2/unreal/check-e2-readback.py" "$e2/native/target.rgba"
E2_NATIVE_LOG="$e2/native/editor.log" E2_NATIVE_RGBA="$e2/native/target.rgba" \
E2_FIXTURE_ROOT="$e2/unreal" E2_REPLAY_OUTPUT="$e2/replay/new-auto" \
    "$e2/unreal/scripts/launch-editor.sh" capture-console \
    "-RenderDocUIScript=$evidence/verify/inspect-e2.py"
```

等自动打开的 qrenderdoc 生成通过报告后，从 UE 的 File 菜单正常关闭 Editor。把新保存的 RDC 传入下文的 `reopen-e2.py`，加上 `--editor-pid` 和 `--auto-report` 即可核验原 Editor 已退出、两次 qrenderdoc 的 PID 不同、捕获 SHA-256 相同。

## 在独立的 qrenderdoc 进程中重放

在仓库根目录执行以下命令。使用本分支构建的 qrenderdoc 和可执行 `gpudebug` 的 Mac。脚本会打开捕获，定位目标 draw，导出输入纹理及颜色附件，逐像素比较，并保存当前 GUI 窗口截图。此次抓帧的目标为 EID 229。脚本按 pass、附件和索引数量定位事件，重抓后事件号可以变化。

```sh
evidence="$PWD/docs/validation/E2"
work="$(mktemp -d)"
(cd "$evidence" && shasum -a 256 -c SHA256SUMS)
unzip -q "$evidence/capture/UE5.7.4-Level-Viewport-Metal.rdc.zip" -d "$work"
(cd "$work" && shasum -a 256 -c "$evidence/capture/capture.sha256")
E2_NATIVE_LOG="$evidence/native/editor.log" python3 "$evidence/verify/reopen-e2.py" \
    "$work/UE5.7.4-Level-Viewport-Metal.rdc" \
    --fixture-archive "$evidence/unreal-project-source.zip" \
    --native "$evidence/native/target.rgba" --output "$work/replay"
```

[原始 RDC 压缩包](capture/UE5.7.4-Level-Viewport-Metal.rdc.zip) · [自动打开的 GUI](replay/auto/qrenderdoc-selected-draw.png) · [独立 Editor 的 Level Viewport](native/level-viewport.png) · [捕获过程](capture/viewport-and-capture.txt) · [测试主机回归日志](host/host-regression.zip)

首次采集进程与退出后重开进程的关系、逐像素数据及附件格式分别保存在[自动打开报告](replay/auto/replay-report.json)与[重开报告](replay/reopen/replay-report.json)中。上面的解压复验流程也已独立执行。[工程归档复验报告](build/archived-replay.json) · [文件 SHA-256 清单](SHA256SUMS)
