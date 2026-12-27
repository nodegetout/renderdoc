# E1 · Unity Editor Game View 抓帧与回放

在 Apple M4 Pro、macOS 27.2.1、Unity 6000.7.1f1 arm64 上验收。项目使用 Built-in Render Pipeline，捕获相机的 Metal 命令缓冲区。驱动源码提交为 `88fb3501a`。[里程碑结果与取样坐标](../../../Engine_Android_Validation_Plan.md#e1--unity-editor-game-view)

## 重开保存的帧

使用本分支构建的 arm64 qrenderdoc。回放依赖 Apple 的 `/usr/bin/gpudebug`。在仓库根目录执行以下命令。

```zsh
build-macos-arm64/bin/qrenderdoc.app/Contents/MacOS/qrenderdoc docs/validation/E1/game-view.rdc
```

在事件浏览器选中 EID 10 查看背景三角，切到 EID 11 查看绘入同一张 128 × 128 附件的四边形。EID 15 的颜色附件是最终的 `GameView RT`。验收对 EID 10 和 11 分别使用 `GetTextureData` 读取整张图、用 `PickPixel` 复查各取样点。参考图像来自另一份同场景 Apple GPU 捕获，经 Apple 工具独立回放得到；比较覆盖 RGB 三个通道。GUI 截图记录了事件选择及 RT0 缩略图，原始像素见两张导出的附件。[自动打开](auto-open.json) · [退出后 GUI 重开](reopened-gui.json) · [绘制前](event10.png) · [绘制后](event11.png) · [参考哈希](apple-replay/reference-rgb.json)

在本次构建使用的 Python 3.13 环境中可以独立复核帧文件。脚本会校验同一附件的两次全图哈希、六处取样、索引及片元输入纹理的完整字节，失败时返回非零状态。

```zsh
PYTHONPATH="$PWD/build-macos-arm64/lib" /opt/homebrew/opt/python@3.13/bin/python3.13 \
  docs/validation/E1/verify-rdc.py docs/validation/E1/game-view.rdc
(cd docs/validation/E1 && shasum -a 256 -c SHA256SUMS)
```

## 从 Game View 再抓一帧

源码包包含 Unity 工程、原生插件、项目菜单、qrenderdoc 检查脚本及 Apple 参考图。下列命令在构建目录下使用新的项目副本，文件夹的层级用于定位分支构建的库和 qrenderdoc。关闭该副本的 Editor 后可再次启动。也可在已打开的副本中进入 Play Mode，再选 **Tools → RenderDoc → Capture Game View (E1)**。

```zsh
mkdir -p "$PWD/build-macos-arm64/validation"
e1=$(mktemp -d "$PWD/build-macos-arm64/validation/E1-repro.XXXXXX")
unzip -q docs/validation/E1/unity-project-source.zip -d "$e1"
"$e1/build-plugin.sh"
unity=/Applications/Unity/Hub/Editor/6000.7.1f1/Unity.app/Contents/MacOS/Unity
MTL_CAPTURE_ENABLED=1 RENDERDOC_E1_UI_SCRIPT="$e1/verify-gui.py" \
  RENDERDOC_E1_GUI_REPORT_DIR="$e1/report" \
  "$unity" -projectPath "$e1/UnityProject" -force-metal -enable-metal-capture \
  -executeMethod E1Trace.Run -e1RenderDoc -logFile "$e1/editor.log"
```

项目菜单在保存后自动启动 qrenderdoc。上面的 UI 脚本负责查找目标 draw、选中事件并生成 `report/qrenderdoc.json`。可通过 `RENDERDOC_E1_LIBRARY` 与 `RENDERDOC_E1_QRENDERDOC` 指定其他构建位置。本次捕获所用库的 SHA-256 为 `8c9a828ced32f020fc9942e85547e48c6d92400a6cfd1a4b268462ba86139f03`，退出后最终回放构建的库为 `f2159a266271d5d6bb45ea48f3bc3372ae4ae3e39d09d02a01e95b10d2ea0af0`。[工程源码](unity-project-source.zip) · [捕获与自动打开日志](editor-capture.txt) · [回放报告](replay-after-exit.json) · [回归结果](regression)
