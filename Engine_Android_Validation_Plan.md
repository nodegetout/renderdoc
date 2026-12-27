# Unity、Unreal 与 Android 真机抓帧验收计划

适用分支 `renderdoc_mac`，起始提交 `96ad080d5`。本计划承接 [Apple Silicon 平台适配计划](M1_Apple_Silicon_Adaptation_Plan.md)。

首个交付目标是在已连接的 Android 手机上抓取 Unity Vulkan 帧，退出 Player 后，在 Mac 的 qrenderdoc 中重新打开保存的 `.rdc`，由同一台手机执行回放，核对目标 draw 的输入纹理和输出像素。预计 3–7 人日，包含 Android 原生样例和 Unity 两个阶段。

## 起点与风险

| 已核查项 | 对执行的影响 |
| --- | --- |
| 当前提交已有 Metal 三角形、Metal compute 写纹理和 MoltenVK 三角形的[验证产物](build-macos-arm64/validation/commit-96ad080d5/) | 用作驱动改动后的回归基线。Android 真机结果见 A1、A1-GLES 和 A2。 |
| ADB 已识别 PLC110，Android 16 / API 36，arm64-v8a，设备声明支持 Vulkan 1.3 | 首次核查时 arm64 服务版本为 `2fc0bc04`。A1 已更新为与主机一致的 `96ad080d5` 并完成远程回放。参见[已安装 APK 的版本和哈希](build-macos-arm64/validation/commit-96ad080d5/A1/installed-apks.txt)。 |
| 本机已安装 Unity 6000.7.1f1 及其 Android SDK、NDK 和 OpenJDK | A1 已构建 arm64 服务 APK，A2 已用 Unity 的 Vulkan 和 GLES Player 在 PLC110 上完成回放。 |
| 本机已找到 UE 5.6.0 和 5.7.4 的编辑器二进制 | 两套 Android 工具链均已通过各自引擎的 SDK 检查。Android 游戏构建及真机回放归入 A3。 |
| Metal 后端已补齐 M1 样例使用的预编译 shader 库、索引绘制及深度模板状态 | 独立样例重开后，同深度片元在 Less 下被拒绝、在 Always 下覆盖前景。[逐事件读数](build-macos-arm64/validation/M1/depth-indexed/verified.json) |

## 里程碑与验收

以下为单人有效开发时间。每项通过后勾选，并在文末登记证据。Unity 和 Unreal 分别验收。

| 完成 | 编号与目标 | 操作与通过条件 | 初估 |
| --- | --- | --- | --- |
| ☑ | A1 · Android Vulkan 样例 | 构建并连接同提交的 arm64 服务。用 qrenderdoc 启动自有可调试 Vulkan 样例，抓一帧并将文件保存到 Mac。退出样例，选择手机远程上下文，重新打开该文件。选中目标 draw，验证前景像素从清屏色变为三角形颜色，背景保持清屏色。 | 1–3 人日 |
| ☑ | A1-GLES · Android OpenGL ES 3.0 样例 | 复用 A1 的 arm64 服务，记录 EGL 上下文的实际 GL 版本和渲染器。保存一帧 GLES 捕获，退出样例，从 Mac 文件在同一手机重开，核对目标 draw 前后的中心与背景像素。 | 已完成 |
| ☑ | A2 · Unity Android Player | 用 Unity 6000.7.1f1 为同一带纹理索引网格分别构建 Vulkan 和 OpenGL ES 3 Development Player，记录实际后端。每份捕获都在 Player 退出后从 Mac 文件重开，由 PLC110 回放。在目标 draw 上核对索引缓冲区、片元阶段绑定的输入纹理，以及绘制前后的颜色附件像素。 | 2–4 人日 |
| ☐ | A3 · Unreal Android 游戏 | 工具链就绪后，以 Mobile Forward 和简单材质构建可调试的 Development 包，记录运行时 Vulkan RHI。在同一手机抓帧并重开，在对应 pass 中找到目标网格 draw，核对输入纹理及输出像素。 | 3–6 人日 |
| ☑ | M1 · Unity macOS Metal Player | 从最小独立 Player 验证库加载、窗口帧边界和呈现。对首个阻断点制作最小复现，补齐后用带深度测试的纹理索引网格复验。保存并重开捕获，确认目标 draw 及像素。 | 已通过 |
| ☐ | M2 · Unreal macOS Metal 游戏 | 用独立游戏复用 M1 的场景特征及像素检查。记录 UE 实际使用的 Metal 调用，补齐可复现的缺口，验收 UE 自身的捕获与回放产物。 | 随摸底结果更新 |
| ☐ | E1 · Unity Editor | M1 通过后验证 Game View 内触发单帧捕获，自动打开 qrenderdoc，并在新捕获中定位该视图的预期 draw。若入口不可用，记录平台判断及所需的项目侧改动。 | 1–2 人日验证入口，插件开发另估 |
| ☐ | E2 · Unreal Editor | M2 通过后检查目标 UE 版本的 RenderDoc 插件，在 Level Viewport 内触发单帧捕获，自动打开 qrenderdoc，定位该视口的预期 draw。 | 1–2 人日验证入口，插件开发另估 |

**可选的脱机验收 X1**：如果需要拔掉手机后继续分析，将 A2、A3 的同一份文件分别切换到 Mac 本地 MoltenVK 回放。逐份记录所需 Vulkan 特性、扩展和纹理格式，并复用原验收的事件与像素坐标。按捕获文件分别登记兼容结果，待拿到真机文件后估算工期。

## 如何复核一次验收

1. 固定场景、相机、分辨率、纹理和材质。选择远离边缘的前景及背景坐标，记录颜色附件的格式、线性或 sRGB 空间、预期值和允许误差。纯色 RGBA8 样例按字节精确比较；引擎场景在读取回放结果前确定容差和设备端参考值。
2. 每次登记分支提交、引擎版本、应用构建、图形 API、设备及驱动、回放设备。保留原始 `.rdc`、捕获与回放日志、事件 ID、附件及子资源、取样坐标、预期值和实测值。事件 ID 以本次捕获为准。
3. Android 阶段退出原应用，从 Mac 保存的文件重新打开；报告写明实际执行回放的手机。逐个检查目标 draw 前后的像素，并记录 qrenderdoc 选中该事件时的视图。截图用于定位，像素读数用于判定。
4. 修改驱动后重跑已有 Metal 三角形、Metal compute、Vulkan 三角形及现有单测，在同一条记录中附结果。遇到阻塞时记录首个失败步骤、日志及最小复现，保留里程碑的待验收状态。

建议沿用本地验证目录，在 `build-macos-arm64/validation/commit-<提交>/<编号>/` 存放本次产物。登记时写入实际路径；若产物已归档，填写可访问的归档位置。

| 日期 | 编号 | 提交与运行环境 | 结果 | 捕获、日志与像素报告位置 | 阻塞或后续工作 |
| --- | --- | --- | --- | --- | --- |
| 2026-12-27 | A1 | `96ad080d5`，arm64 Mac 主机，OnePlus PLC110 / Android 16，Mali-G925-Immortalis MC12，驱动 49.1 | **通过**。第 34 帧，EID 8，四次像素读数与预期逐字节一致。 | [本机 RDC](build-macos-arm64/validation/commit-96ad080d5/A1/android-vulkan-triangle.rdc) · [捕获与回放日志](build-macos-arm64/validation/commit-96ad080d5/A1/qrenderdoc-capture-replay.log) · [GUI 验收报告](build-macos-arm64/validation/commit-96ad080d5/A1/gui-validation.json) | 下一项为 A2。 |
| 2026-12-27 | A1-GLES | `96ad080d5`，arm64 Mac，PLC110 / Android 16，ARM Mali-G925-Immortalis MC12，OpenGL ES 3.2 | **通过**。第 29 帧，EID 3，四次 RGBA8 读数均与真机参考完全一致。 | [本机 RDC][gles-rdc] · [回放报告][gles-report] · [qrenderdoc 远程日志][gles-log] | 此条覆盖 GLES 3.0 接口和 GLSL ES 3.00 的三角形路径。 |
| 2026-12-27 | A2 | Unity 6000.7.1f1，构建主机与 arm64 服务均为 `96ad080d5`，PLC110 / Android 16 | **Vulkan 和 OpenGL ES 3 均通过**。两次独立抓帧、退出 Player 后远程回放，核对索引、片元输入纹理与 128×128 输出像素。 | [Vulkan 捕获][a2-vk-rdc] · [GLES 捕获][a2-gl-rdc] · [双后端独立核验][a2-verify] | 后续 A3 验证 Unreal Android。 |
| 2026-12-27 | M1 | `ba21c7c92` 的源码（构建时基线 `96ad080d5`），Unity 6000.7.1f1，arm64 / Apple M4 Pro | **通过**。第 180 帧，目标索引 draw 为 EID 36，绘制前后各 16,384 个像素全部匹配。 | [捕获](build-macos-arm64/validation/M1/m1-narrow_frame180.rdc) · [qrenderdoc 报告](build-macos-arm64/validation/M1/qrenderdoc-narrow/qrenderdoc-report.json) | 验收覆盖当前样例的 Metal 路径。 |
| 2026-12-27 | E1 | Unity 6000.7.1f1，原签名 arm64 编辑器 / Metal | **阻塞**。内置入口和项目插件两条路径都经过实测；启动预加载后，Game View 的设备仍有 0 个捕获器。 | [Game View 证据](build-macos-arm64/validation/E1/preload/README.md) | 无编辑器 .rdc，自动打开和 draw 定位待验收。 |

### M1 · Unity macOS Metal Player

arm64 Development Player 在 Apple M4 Pro 上以 Metal 运行。首个阻塞来自指定最大命令缓冲数的队列创建，随后补齐 Unity 实际使用的呈现帧边界、预编译着色器及函数常量、纹理初态、采样器、索引与深度状态，以及在 render pass 中间停下时的颜色保存。Player 自检通过、发起抓帧并以状态 0 退出。独立回放进程和 Mac qrenderdoc 分别从磁盘打开同一份 .rdc。[可重建工程](build-macos-arm64/validation/M1/m1-project-source.zip) · [队列最小复现](build-macos-arm64/validation/M1/repro-command-queue.mm) · [Player 日志](build-macos-arm64/validation/M1/m1-narrow-player.log) · [捕获所用库哈希](build-macos-arm64/validation/M1/m1-narrow-library.sha256)

| 第 180 帧的核验项 | 实测 |
| --- | --- |
| 事件定位 | qrenderdoc Event Browser 选中 EID 36，显示 `drawIndexedPrimitives(6, Buffer 27267)`。Present 为 EID 97。 |
| 索引与输入 | 按 Metal 调用参数读取缓冲区 27267，UInt16 索引为 `2,0,3,3,0,1`。片元槽 0 的资源 27257 为 2×2 RGBA8，16 个字节与样例一致。 |
| 输出与深度 | 颜色附件 27258 为 128×128 RGBA8，深度附件为 27259。按样例预期逐像素对照 EID 35、36、40，三次均为 **0 / 16,384 个差异**。目标 draw 写出四色纹理，中心遮挡区仍为 RGBA8 `188,32,208,255`，背景为 `16,32,48,255`。 |
| 回归 | 核心 58 例、qrenderdoc 6 例、Python 绑定一致性、Metal 三角形、Metal compute 和 MoltenVK 三角形全部通过。 |

[独立回放及原始字节](build-macos-arm64/validation/M1/replay-narrow/replay-report.json) · [事件浏览器截图](build-macos-arm64/validation/M1/qrenderdoc-narrow/event-36.png) · [绘制前](build-macos-arm64/validation/M1/qrenderdoc-narrow/before-draw.png) · [绘制后](build-macos-arm64/validation/M1/qrenderdoc-narrow/after-draw.png) · [最终构建回归证据](build-macos-arm64/validation/m1-final-regression/)

捕获日志对部分其他纹理报告了不支持的初态快照格式。索引和片元绑定取自结构化 Metal 调用，数据从对应资源读回。事件截图中可见选中的 draw 和 RT0 输出缩略图，中心大视图区为空；像素判定依据是实际颜色附件的读回。回放证据、工程和日志保留在本机的构建目录。[捕获日志](build-macos-arm64/validation/M1/m1-narrow-renderdoc.log) · [本轮产物校验和](build-macos-arm64/validation/M1/M1-SHA256SUMS)

### UE 与 Android 工具链实机核查

| 编辑器安装位置 | Android 工具链 | 引擎实测 |
| --- | --- | --- |
| UE 5.6.0，`/Volumes/Workshop/UnrealEngine/UE_5.6`，编辑器含 arm64 和 x86_64 | android-34，Build Tools 34.0.0，NDK r25b（25.1.8937393） | Turnkey 的 VerifySdk 返回 Valid。[日志](build-macos-arm64/validation/M1/ue56-turnkey.log) |
| UE 5.7.4，`/Volumes/Workshop/GitReps/UE5SourceCodeLearning`，arm64 编辑器 | android-34，Build Tools 35.0.1，NDK r27c（27.2.12479018） | UnrealBuildTool 的 ValidatePlatforms 返回 Android VALID r27c。[日志](build-macos-arm64/validation/M1/ue574-ubt.log) |

两次验证在各自进程内指定 SDK 根目录 `/Volumes/Workshop/AndroidSDK`、对应 NDK 和 Temurin JDK 21.0.8。CMake 为 3.22.1。ADB 36.0.0 已识别 PLC110（Android 16 / API 36）。A3 的 UE APK 打包、部署与回放仍待执行。[环境清单](build-macos-arm64/validation/M1/environment.json)

### E1 · Unity Editor Game View

使用 Unity 6000.7.1f1 自带签名的 arm64 编辑器，在 Apple M4 Pro 上打开场景并进入 Play Mode。Game View 显示了带纹理的索引网格，Unity GPU 回读的四个前景色和背景色均符合预期。[画面](build-macos-arm64/validation/E1/game-view.png) · [项目插件日志](build-macos-arm64/validation/E1/editor-plugin-evidence.txt)

用 `-load-renderdoc` 启动时，编辑器内置入口报告 `IsInstalled=False`、`IsSupported=False`、`IsLoaded=False`。另从项目菜单触发渲染线程回调，经 `IUnityGraphicsMetalV2` 取得 Unity 当前的 Metal 设备、队列及命令缓冲区，并取得 RenderDoc 应用 API。此时设备已由编辑器创建，RenderDoc 报告 0 个帧捕获器，`StartFrameCapture` 后捕获状态仍为假。E1 保持待验收；本轮未生成编辑器 .rdc，无法验证自动打开或选择 Game View draw。后续集成需在 Unity 创建设备和队列时取得可捕获的对象，或实现对已创建 Metal 对象及资源初态的跟踪。[原生入口检测](build-macos-arm64/validation/E1/editor-stock-evidence.txt) · [捕获器日志](build-macos-arm64/validation/E1/renderdoc-plugin.log) · [可重建项目](build-macos-arm64/validation/E1/e1-project.zip)

另测了 Unity 官方原生插件启动预加载。插件在 `UnityPluginLoad` 时已加载同一个固定版本的 RenderDoc，此时 Unity 的渲染器为 Null。20 ms 后，图形初始化回调报告 Metal；第 63 帧从 Game View 再次看到同一个设备。此时捕获器仍为 0。仅将插件提前加载不足以完成 E1，后续需跟踪编辑器实际的设备获取路径，并在资源创建和命令提交前建立捕获跟踪。[预加载实测及复现项目](build-macos-arm64/validation/E1/preload/README.md) · [Unity 预加载接口说明](https://docs.unity3d.com/cn/6000.0/ScriptReference/PluginImporter-isPreloaded.html)

### A1 真机复核记录

Mac 上的 qrenderdoc 从 `OnePlus PLC110` 远程上下文启动可调试样例 `org.renderdoc.a1triangle`，抓取一帧并保存到 Mac。样例退出前 PID 为 `11941`，退出后查无进程。此时 GUI 尚未打开捕获；随后从本机文件复制回同一手机并打开，报告中的 `source_file_local` 和 `remote_replay` 均为 `true`。本机文件为 52,221 字节，SHA-256 为 `59da8455b6bca5caa9d25fc2aa6a8f937e1f89ba1e0e4aff5665162b22ebe776`。[事件选择截图](build-macos-arm64/validation/commit-96ad080d5/A1/gui-remote-draw.png)

EID 8 是三顶点 `vkCmdDraw`。通过 `ReplayController.GetTextureData` 读取手机回放的颜色附件 `ResourceId::406`，格式为 `R8G8B8A8_UNORM`，大小为 2659 × 1272，子资源为 mip 0、层 0、样本 0。下表为十六进制 RGBA8；对导出的两张 PNG 另行解码，再次得到相同读数。[绘制前](build-macos-arm64/validation/commit-96ad080d5/A1/before-draw.png) · [绘制后](build-macos-arm64/validation/commit-96ad080d5/A1/after-draw.png) · [独立核验](build-macos-arm64/validation/commit-96ad080d5/A1/independent-verification.json)

| 采样点 | EID 7 实测 | EID 8 实测 | 预期变化 |
| --- | --- | --- | --- |
| 三角形中心 (1329, 636) | `33 33 33 FF` | `00 FF 00 FF` | 灰色变为绿色 |
| 背景 (332, 159) | `33 33 33 FF` | `33 33 33 FF` | 保持灰色 |

服务包 `org.renderdoc.renderdoccmd.arm64` 的 `versionCode` 为 148，`versionName` 与主机完整提交 `96ad080d5557aaaf80ad57270dd012f07b810b71` 一致。服务和样例的已安装 APK 均与 Mac 上各自的构建产物 SHA-256 相符。[服务 APK](build-macos-arm64/validation/commit-96ad080d5/android-arm64/bin/org.renderdoc.renderdoccmd.arm64.apk) · [服务构建日志](build-macos-arm64/validation/commit-96ad080d5/android-arm64/build.log) · [ABI 与签名核验](build-macos-arm64/validation/commit-96ad080d5/android-arm64/verify.log) · [样例 APK](build-macos-arm64/a1-triangle/out/a1-triangle-arm64-debug.apk)

复现此样例时使用 Vulkan 1.1，在 manifest 的 `<queries>` 声明 arm64 服务包，并关闭 NativeActivity 的系统 UI 硬件加速。前三次启动分别遇到系统 HWUI 初始化失败、样例查不到捕获层、Vulkan 1.0 设备创建时缺少 device-group 呈现入口。上述配置通过了 PLC110 实测，三角形仍通过 Vulkan swapchain 呈现。[样例源码和构建脚本](build-macos-arm64/a1-triangle/) · [GUI 验证脚本](build-macos-arm64/validation/commit-96ad080d5/A1/validate-a1-gui.py) · [GUI 验证参数](build-macos-arm64/validation/commit-96ad080d5/A1/gui-config.json)

### A1-GLES 真机复核记录

复用了 A1 已安装的 arm64 服务，版本为 148，提交为 `96ad080d5557aaaf80ad57270dd012f07b810b71`。安装包 SHA-256 与 Mac 上原始 APK 一致。样例通过 EGL 请求 ES 3 上下文，以 GLSL ES 3.00 绘制一个三角形。PLC110 实际返回 **OpenGL ES 3.2**，`GL_VENDOR=ARM`，`GL_RENDERER=Mali-G925-Immortalis MC12`，驱动版本串以 `v1.r49p1-03bet0` 开头。EGL 为 Android META-EGL 1.5，默认颜色附件为线性 RGBA8、无 MSAA。样例的 `glGetString` 与本机 RDC 的驱动初始化记录给出了相同的 GL 版本和渲染器。[服务核验][gles-service] · [样例源码与构建脚本][gles-src] · [样例 APK][gles-apk] · [样例运行日志与完整 GL 版本][gles-live] · [RDC 结构化导出][gles-xml]

Mac qrenderdoc 保存第 29 帧后，结束样例 `org.renderdoc.a1gles` 并确认 PID `13221` 已退出。随后将 Mac 上保存的文件传回同一台 PLC110，重新打开并选中 **EID 3**。手机服务创建了 OpenGLES 回放设备，事件序列为 EID 2 清屏、EID 3 `glDrawArrays(GL_TRIANGLES, 0, 3)`、EID 4 `eglSwapBuffers`。本机 RDC 为 50,180 字节，SHA-256 为 `ff4101c789b7612fbb2488da98d937f42547eb539c7f497e8d151090cff8e7d1`。[本机 RDC][gles-rdc] · [选中 draw 与颜色附件的截图][gles-screen] · [GUI 报告][gles-report] · [远程设备日志][gles-remote]

以下坐标以 2659 × 1272 颜色附件的左上角为原点。真机样例首帧的 `glReadPixels`、第 29 帧远程回放的 `GetTextureData` 和导出 PNG 独立解码的读数逐字节相符，通道容差为零。

| 采样点 | EID 2 清屏后的 RGBA8 | EID 3 绘制后的 RGBA8 |
| --- | --- | --- |
| 中心 (1329, 636) | `33 33 33 FF` | `00 FF 00 FF` |
| 背景 (332, 159) | `33 33 33 FF` | `33 33 33 FF` |

[绘制前 PNG][gles-before] · [绘制后 PNG][gles-after] · [独立复核报告][gles-check] · [GUI 验证脚本][gles-script]

复现时向 qrenderdoc 进程提供 Android SDK 路径，并将其 `platform-tools` 加入 `PATH`。Mac 的 OpenGL 预览代理记录了纹理格式查询兼容性问题；本次颜色附件已在手机读回并通过上述核验。[完整捕获与回放日志][gles-log]

### A2 Unity Android 双后端复核记录

Unity 6000.7.1f1（修订号 `d6f3d73be958`）从同一项目分别构建 Vulkan-only 和 OpenGLES3-only 的 arm64 IL2CPP Development Player。两次运行均由 Player 的 `SystemInfo` 报告实际后端，`Debug.isDebugBuild` 为真。Mac qrenderdoc 通过 A1 的同一 arm64 服务在 OnePlus PLC110 上捕获，确认对应 Player 已退出，再将 Mac 保存的文件传回该手机回放。原始捕获、手机端服务和已安装 Player 都做了 SHA-256 核对。[可重建 Unity 工程 ZIP][a2-project] · [构建与签名记录][a2-build] · [服务核验][a2-service]

| Player 和实测图形 API | 本机捕获与目标 draw | 证据 |
| --- | --- | --- |
| [Vulkan APK][a2-vk-apk]，Mali-G925-Immortalis MC12，Vulkan 1.1.0，驱动 49.1.0 | 第 78 帧，EID 54，`vkCmdDrawIndexed`，411,810 字节。捕获时 Player PID 25173，重开前已退出。 | [RDC][a2-vk-rdc] · [Player 真机读数][a2-vk-live] · [远程回放报告][a2-vk-report] · [选中 draw 的截图][a2-vk-screen] |
| [GLES APK][a2-gl-apk]，同一 GPU，Unity 后端 OpenGLES3，驱动实际返回 OpenGL ES 3.2 | 第 76 帧，EID 73，`glDrawElements`，773,004 字节。捕获时 Player PID 26563，重开前已退出。 | [RDC][a2-gl-rdc] · [Player 真机读数][a2-gl-live] · [远程回放报告][a2-gl-report] · [选中 draw 的截图][a2-gl-screen] |

**索引与输入纹理。** 在标记 `A2_IndexedTexturedQuad` 下选中目标 draw，通过各 API 的管线状态定位索引缓冲。两边的字节偏移、首索引和基顶点均为 0。前 12 字节 `02 00 00 00 03 00 03 00 00 00 01 00` 解码为六个 UInt16 索引 `[2, 0, 3, 3, 0, 1]`。从该 draw 的片元阶段实际使用的采样绑定定位到 `A2_Quadrants_RGBA8`，两边均为 2×2，mip 0、层 0，16 个字节相同。Vulkan 的反射绑定名为 `res13`，GLES 为 `_MainTex`。[索引与纹理核验脚本][a2-inspect]

**输出像素。** 颜色附件为线性、单采样的 `A2_Offscreen_RGBA8_128`。下表采用 Unity `ReadPixels` 的左下原点坐标，颜色均为十六进制 RGBA8。绘制前分别取 Vulkan EID 53 和 GLES EID 72，均读到清屏色 `10 20 30 FF`。

| 采样位置 | 输入纹理 texel | 两后端绘制后的输出 |
| --- | --- | --- |
| 左下 (44, 44) | (0, 0) | `E0 30 20 FF` |
| 右下 (84, 44) | (1, 0) | `28 C8 48 FF` |
| 左上 (44, 84) | (0, 1) | `28 58 E8 FF` |
| 右上 (84, 84) | (1, 1) | `F0 C0 38 FF` |
| 网格外背景 (8, 8) | — | `10 20 30 FF` |

为复核图像方向，在各自 draw 上读取顶点着色器输出的位置、UV 和实际视口。此场景中 UV (0, 0) 与 (1, 1) 对应原生窗口坐标 (24, 24) 与 (104, 104)。换算到左上原点 PNG 时，Unity 采样点 `(x, y)` 在 Vulkan 图中为 `(x, y)`，在 GLES 图中为 `(x, 127-y)`。独立解码两套绘制前后 PNG，并按该几何及纹理预测每个像素。每张图的 16,384 个像素均逐字节相符；绘制后每种纹理色各占 1,600 个像素，其余 9,984 个为背景。[独立核验结果][a2-verify] · [复核脚本][a2-verify-script]

**复现说明。** 初版最小项目的 IL2CPP 裁剪移除了 Unity 启动所需的内容加载模块，普通启动也复现了崩溃。最终项目通过 `Assets/link.xml` 保留该模块，两份 Player 均完成真机自检。Vulkan 回放在 EID 5 报告内存区域重叠并采用较慢的写入处理路径；此次 draw 的索引、纹理和像素均通过核验。[启动诊断][a2-startup] · [Vulkan 诊断日志][a2-vk-diag] · [GLES 诊断日志][a2-gl-diag]

执行参考：[Android 真机抓帧](docs/how/how_android_capture.rst) · [远程回放](docs/how/how_network_capture_replay.rst) · [Android 构建](docs/CONTRIBUTING/Compiling.md#android) · [Unity 集成](https://docs.unity3d.com/6000.0/Documentation/Manual/RenderDocIntegration.html) · [Unreal 集成](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-renderdoc-with-unreal-engine)

[gles-rdc]: build-macos-arm64/validation/commit-96ad080d5/A1-GLES/android-gles-triangle.rdc
[gles-report]: build-macos-arm64/validation/commit-96ad080d5/A1-GLES/gui-validation.json
[gles-log]: build-macos-arm64/validation/commit-96ad080d5/A1-GLES/qrenderdoc-capture-replay.log
[gles-service]: build-macos-arm64/validation/commit-96ad080d5/A1-GLES/service-before.txt
[gles-src]: build-macos-arm64/a1-gles-triangle/
[gles-apk]: build-macos-arm64/a1-gles-triangle/out/a1-gles-triangle-arm64-debug.apk
[gles-live]: build-macos-arm64/validation/commit-96ad080d5/A1-GLES/sample-device.log
[gles-xml]: build-macos-arm64/validation/commit-96ad080d5/A1-GLES/capture.xml
[gles-screen]: build-macos-arm64/validation/commit-96ad080d5/A1-GLES/gui-remote-draw.png
[gles-remote]: build-macos-arm64/validation/commit-96ad080d5/A1-GLES/replay-device.log
[gles-before]: build-macos-arm64/validation/commit-96ad080d5/A1-GLES/before-draw.png
[gles-after]: build-macos-arm64/validation/commit-96ad080d5/A1-GLES/after-draw.png
[gles-check]: build-macos-arm64/validation/commit-96ad080d5/A1-GLES/independent-verification.json
[gles-script]: build-macos-arm64/validation/commit-96ad080d5/A1-GLES/validate-a1-gles-gui.py

[a2-project]: build-macos-arm64/validation/commit-96ad080d5/A2/unity-a2-source.zip
[a2-build]: build-macos-arm64/a2-unity/apk-verification.txt
[a2-service]: build-macos-arm64/validation/commit-96ad080d5/A2/service.txt
[a2-vk-apk]: build-macos-arm64/a2-unity/a2-unity-vulkan.apk
[a2-gl-apk]: build-macos-arm64/a2-unity/a2-unity-gles3.apk
[a2-vk-rdc]: build-macos-arm64/validation/commit-96ad080d5/A2/vulkan/unity-android-vulkan.rdc
[a2-gl-rdc]: build-macos-arm64/validation/commit-96ad080d5/A2/gles/unity-android-opengles.rdc
[a2-vk-live]: build-macos-arm64/validation/commit-96ad080d5/A2/vulkan/a2-evidence.txt
[a2-gl-live]: build-macos-arm64/validation/commit-96ad080d5/A2/gles/a2-evidence.txt
[a2-vk-report]: build-macos-arm64/validation/commit-96ad080d5/A2/vulkan/gui-reinspection.json
[a2-gl-report]: build-macos-arm64/validation/commit-96ad080d5/A2/gles/gui-reinspection.json
[a2-vk-screen]: build-macos-arm64/validation/commit-96ad080d5/A2/vulkan/gui-remote-draw.png
[a2-gl-screen]: build-macos-arm64/validation/commit-96ad080d5/A2/gles/gui-reinspection-draw.png
[a2-inspect]: build-macos-arm64/validation/commit-96ad080d5/A2/inspect-a2.py
[a2-verify]: build-macos-arm64/validation/commit-96ad080d5/A2/independent-verification.json
[a2-verify-script]: build-macos-arm64/validation/commit-96ad080d5/A2/verify-a2.py
[a2-startup]: build-macos-arm64/a2-unity/startup-diagnosis.md
[a2-vk-diag]: build-macos-arm64/validation/commit-96ad080d5/A2/vulkan/qrenderdoc-reinspection-diagnostic.log
[a2-gl-diag]: build-macos-arm64/validation/commit-96ad080d5/A2/gles/qrenderdoc-reinspection-diagnostic.log
