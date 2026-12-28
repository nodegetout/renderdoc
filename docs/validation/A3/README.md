# A3 · UE 5.7.4 Android Vulkan

在 OnePlus PLC110 上捕获的第 141 帧保存在 [unreal-android-vulkan.rdc](replay/unreal-android-vulkan.rdc)。测试游戏退出后，从 Mac 上的 qrenderdoc 选择同一台手机作为远程回放设备，重开文件并选中 MobileBasePass 的 EID 332。事件详情、绘制前后坐标与误差见[验收计划](../../../Engine_Android_Validation_Plan.md#a3--unreal-android-development-游戏)。

## 复核现有证据

在仓库根目录运行以下命令。脚本校验捕获文件和参考数据的 SHA-256，解码输入纹理及颜色附件 PNG，并校验索引、颜色区域及手机日志中的取样结果。

```sh
python3 docs/validation/A3/verify/verify-evidence.py docs/validation/A3/replay
(cd docs/validation/A3 && shasum -a 256 -c SHA256SUMS)
```

[选中 EID 332 的截图](replay/gui-remote-draw.png) 展示了远程设备及对应颜色附件。Mobile Forward 在前景写入的 alpha 为 0；[RGB 预览](replay/after-draw-rgb-preview.png) 便于查看颜色，[原始 RGBA 图](replay/after-draw.png) 用于程序校验。构建时两个缺失的 libunwind 头文件从本机同版本源码补入，来源和摘要见[构建记录](packaging/android-libunwind-headers.json)。

## 重新构建和抓帧

解压 [UE 工程和构建脚本](unreal-project-source.zip)，按包内 README 设置 UE 5.7.4、Android SDK、NDK r27c 和 JDK 21 路径，运行 `./build-a3.sh all`。本次已构建的 APK 位于本机仓库下的 `build-macos-arm64/validation/A3/unreal/package/Android_ASTC/A3Fixture-arm64.apk`。[APK 身份及摘要](packaging/apk-verification.json)

连接并授权本次 PLC110，使用 [v1.48-renderdoc-mac.2](https://github.com/nodegetout/renderdoc/releases/tag/v1.48-renderdoc-mac.2) 的 Mac 应用及同版 arm64 手机服务。从仓库根目录执行以下命令，将 `--apk` 换为新构建的文件，`--output` 指向本次运行的新目录。若 ColorOS 提示安装确认，请在手机上完成。脚本会在退出游戏后打开已保存的帧，并将 qrenderdoc 停在验收事件。

```sh
python3 docs/validation/A3/gui/launch-a3-gui.py \
  --app /Applications/RenderDoc.app \
  --apk build-macos-arm64/validation/A3/unreal/package/Android_ASTC/A3Fixture-arm64.apk \
  --reference-file docs/validation/A3/verify/fixture-reference.json \
  --output build-macos-arm64/validation/A3/new-capture
```

[捕获和重开报告](replay/gui-validation.json) · [手机运行日志](replay/player-logcat.log) · [独立校验结果](replay/independent-verification.json)

Mac 本地 OpenGL 显示代理在本次运行中报告计算着色器不可用，直方图和网格拾取等辅助功能已禁用。验收数据取自 PLC110 的 Vulkan 远程回放；这两项辅助功能没有参与像素或索引校验。[qrenderdoc 诊断日志](replay/qrenderdoc-diagnostic.log)
