# Unity、Unreal 与 Android 真机抓帧验收计划

适用分支 `renderdoc_mac`，起始提交 `96ad080d5`。本计划承接 [Apple Silicon 平台适配计划](M1_Apple_Silicon_Adaptation_Plan.md)。

首个交付目标是在已连接的 Android 手机上抓取 Unity Vulkan 帧，退出 Player 后，在 Mac 的 qrenderdoc 中重新打开保存的 `.rdc`，由同一台手机执行回放，核对目标 draw 的输入纹理和输出像素。预计 3–7 人日，包含 Android 原生样例和 Unity 两个阶段。

## 起点与风险

| 已核查项 | 对执行的影响 |
| --- | --- |
| 当前提交已有 Metal 三角形、Metal compute 写纹理和 MoltenVK 三角形的[macOS 基线证据包][zip-baseline] | 用作驱动改动后的回归基线。Android 真机结果见 A1、A1-GLES 和 A2。 |
| ADB 已识别 PLC110，Android 16 / API 36，arm64-v8a，设备声明支持 Vulkan 1.3 | 首次核查时 arm64 服务版本为 `2fc0bc04`。A1 已更新为与主机一致的 `96ad080d5` 并完成远程回放。参见[A1 证据包][zip-A1]（已安装 APK 的版本和哈希 `installed-apks.txt`）。 |
| 本机已安装 Unity 6000.7.1f1 及其 Android SDK、NDK 和 OpenJDK | A1 已构建 arm64 服务 APK，A2 已用 Unity 的 Vulkan 和 GLES Player 在 PLC110 上完成回放。 |
| 本机已找到 UE 5.6.0 和 5.7.4 的编辑器二进制 | 两套 Android 工具链均已通过各自引擎的 SDK 检查。UE 5.7.4 的 Development 游戏和 PLC110 Vulkan 回放已通过 A3。 |
| Metal 后端已补齐 M1 样例使用的预编译 shader 库、索引绘制及深度模板状态 | 独立样例重开后，同深度片元在 Less 下被拒绝、在 Always 下覆盖前景。[M1 证据包][zip-M1]（逐事件读数 `depth-indexed/verified.json`） |

## 里程碑与验收

以下为单人有效开发时间。每项通过后勾选，并在文末登记证据。Unity 和 Unreal 分别验收。

| 完成 | 编号与目标 | 操作与通过条件 | 初估 |
| --- | --- | --- | --- |
| ☑ | A1 · Android Vulkan 样例 | 构建并连接同提交的 arm64 服务。用 qrenderdoc 启动自有可调试 Vulkan 样例，抓一帧并将文件保存到 Mac。退出样例，选择手机远程上下文，重新打开该文件。选中目标 draw，验证前景像素从清屏色变为三角形颜色，背景保持清屏色。 | 1–3 人日 |
| ☑ | A1-GLES · Android OpenGL ES 3.0 样例 | 复用 A1 的 arm64 服务，记录 EGL 上下文的实际 GL 版本和渲染器。保存一帧 GLES 捕获，退出样例，从 Mac 文件在同一手机重开，核对目标 draw 前后的中心与背景像素。 | 已完成 |
| ☑ | A2 · Unity Android Player | 用 Unity 6000.7.1f1 为同一带纹理索引网格分别构建 Vulkan 和 OpenGL ES 3 Development Player，记录实际后端。每份捕获都在 Player 退出后从 Mac 文件重开，由 PLC110 回放。在目标 draw 上核对索引缓冲区、片元阶段绑定的输入纹理，以及绘制前后的颜色附件像素。 | 2–4 人日 |
| ☑ | A3 · Unreal Android 游戏 | 用 UE 5.7.4 的 Mobile Forward 游戏在 PLC110 上抓取 Vulkan 帧。退出游戏后通过 Mac qrenderdoc 在同一手机重开，核对目标 draw 的索引、输入纹理和输出像素。 | 已通过 |
| ☑ | M1 · Unity macOS Metal Player | 从最小独立 Player 验证库加载、窗口帧边界和呈现。对首个阻断点制作最小复现，补齐后用带深度测试的纹理索引网格复验。保存并重开捕获，确认目标 draw 及像素。 | 已通过 |
| ☑ | M2 · Unreal macOS Metal 游戏 | 用 UE 5.7.4 构建 arm64 Development 独立游戏并复用 A3 网格。在 Mac 上用 qrenderdoc 抓取 Metal 帧，退出游戏后重开，校验目标 draw 的索引、输入纹理与绘制前后像素。 | 已通过 |
| ☑ | E1 · Unity Editor | 从项目菜单抓取 Play Mode 的 Game View，自动打开 qrenderdoc。退出编辑器后重新打开同一文件，定位目标索引 draw，核对输入纹理与绘制前后的回放像素。 | 已通过 |
| ☑ | E2 · Unreal Editor | 从 UE 5.7.4 的活动 Level Viewport 用 RenderDoc 插件抓取 Metal 帧并自动打开 qrenderdoc。退出 Editor 后重开同一文件，核对网格索引、输入纹理与绘制前后像素。 | 已通过 |

**可选的脱机验收 X1**：如果需要拔掉手机后继续分析，将 A2、A3 的同一份文件分别切换到 Mac 本地 MoltenVK 回放。逐份记录所需 Vulkan 特性、扩展和纹理格式，并复用原验收的事件与像素坐标。按捕获文件分别登记兼容结果，待拿到真机文件后估算工期。

## 如何复核一次验收

1. 固定场景、相机、分辨率、纹理和材质。选择远离边缘的前景及背景坐标，记录颜色附件的格式、线性或 sRGB 空间、预期值和允许误差。纯色 RGBA8 样例按字节精确比较；引擎场景在读取回放结果前确定容差和设备端参考值。
2. 每次登记分支提交、引擎版本、应用构建、图形 API、设备及驱动、回放设备。保留原始 `.rdc`、捕获与回放日志、事件 ID、附件及子资源、取样坐标、预期值和实测值。事件 ID 以本次捕获为准。
3. Android 阶段退出原应用，从 Mac 保存的文件重新打开；报告写明实际执行回放的手机。逐个检查目标 draw 前后的像素，并记录 qrenderdoc 选中该事件时的视图。截图用于定位，像素读数用于判定。
4. 修改驱动后重跑已有 Metal 三角形、Metal compute、Vulkan 三角形及现有单测，在同一条记录中附结果。遇到阻塞时记录首个失败步骤、日志及最小复现，保留里程碑的待验收状态。

2026-12-27 的验收产物已按里程碑发布到 [GitHub Release][release]。下文给出包内相对路径，五份引擎与真机验收捕获也可单独下载。每个 ZIP 内的 `ARCHIVE-SHA256SUMS` 可逐文件校验；发布附件的摘要见 [SHA256SUMS.txt][checksums]。

2026-12-28 通过的 E1 随 [macOS arm64 新版 Release](https://github.com/nodegetout/renderdoc/releases/tag/v1.48-renderdoc-mac.2) 发布。下载 [E1 完整验收包](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.2/validation-E1.zip) 可取得 Game View 捕获、截图、源码及测试日志。原始证据在包内 `docs/validation/E1/`，只读挂载 DMG 后的重开记录在 `release-validation/`。[附件 SHA-256](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.2/SHA256SUMS.txt)

A3 的 UE 5.7.4 Development APK、PLC110 原始捕获、截图、构建和回放日志已随 [v1.48-renderdoc-mac.3](https://github.com/nodegetout/renderdoc/releases/tag/v1.48-renderdoc-mac.3) 发布。[A3 完整验收包](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.3/validation-A3.zip) · [单独下载游戏 APK](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.3/A3-UE5.7.4-Development-arm64.apk) · [附件 SHA-256](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.3/SHA256SUMS.txt)

M2 已随 [v1.48-renderdoc-mac.4](https://github.com/nodegetout/renderdoc/releases/tag/v1.48-renderdoc-mac.4) 发布。游戏包内含已烘焙的 arm64 macOS Development 独立游戏。完整验收包同时包含游戏、原始 RDC、截图、工程、回放报告及测试日志。[完整验收包](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.4/validation-M2.zip) · [独立游戏](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.4/M2-UE5.7.4-Development-macOS-arm64.app.zip) · [原始 Metal RDC](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.4/M2-UE5.7.4-macOS-Metal.rdc) · [测试日志](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.4/M2-test-logs.zip) · [附件 SHA-256](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.4/SHA256SUMS.txt)

已从 GitHub 公开下载地址重新取回本版 9 个附件，各文件的 SHA-256 均与上传前一致。独立游戏 ZIP 为 `bf5e7ca14dac95cceb120d3bdb9e96a0207e5e7ab6e22aefad6aa1ac9b2e59e3`，完整 M2 验收包为 `f63b48d91b0e29845cc46073e6d50d019065c1be54d35becad12eefe0795a781`；包内 43 个证据文件及日志包的 22 项记录也分别通过校验。

| 日期 | 编号 | 提交与运行环境 | 结果 | 捕获、日志与像素报告位置 | 阻塞或后续工作 |
| --- | --- | --- | --- | --- | --- |
| 2026-12-27 | A1 | `96ad080d5`，arm64 Mac 主机，OnePlus PLC110 / Android 16，Mali-G925-Immortalis MC12，驱动 49.1 | **通过**。第 34 帧，EID 8，四次像素读数与预期逐字节一致。 | [下载 RDC](https://github.com/nodegetout/renderdoc/releases/download/renderdoc-mac-validation-db63acfed/A1-android-vulkan-triangle.rdc) · [A1 证据包][zip-A1]（捕获与回放日志 `qrenderdoc-capture-replay.log`、GUI 验收报告 `gui-validation.json`） | 下一项为 A2。 |
| 2026-12-27 | A1-GLES | `96ad080d5`，arm64 Mac，PLC110 / Android 16，ARM Mali-G925-Immortalis MC12，OpenGL ES 3.2 | **通过**。第 29 帧，EID 3，四次 RGBA8 读数均与真机参考完全一致。 | [下载 RDC](https://github.com/nodegetout/renderdoc/releases/download/renderdoc-mac-validation-db63acfed/A1-GLES-android-gles-triangle.rdc) · [A1-GLES 证据包][zip-A1-GLES]（回放报告 `gui-validation.json`、qrenderdoc 远程日志 `qrenderdoc-capture-replay.log`） | 此条覆盖 GLES 3.0 接口和 GLSL ES 3.00 的三角形路径。 |
| 2026-12-27 | A2 | Unity 6000.7.1f1，构建主机与 arm64 服务均为 `96ad080d5`，PLC110 / Android 16 | **Vulkan 和 OpenGL ES 3 均通过**。两次独立抓帧、退出 Player 后远程回放，核对索引、片元输入纹理与 128×128 输出像素。 | [Vulkan 捕获](https://github.com/nodegetout/renderdoc/releases/download/renderdoc-mac-validation-db63acfed/A2-unity-android-vulkan.rdc) · [GLES 捕获](https://github.com/nodegetout/renderdoc/releases/download/renderdoc-mac-validation-db63acfed/A2-unity-android-opengles.rdc) · [A2 证据包][zip-A2]（双后端独立核验 `independent-verification.json`） | 后续 A3 验证 Unreal Android。 |
| 2026-12-27 | M1 | `ba21c7c92` 的源码（构建时基线 `96ad080d5`），Unity 6000.7.1f1，arm64 / Apple M4 Pro | **通过**。第 180 帧，目标索引 draw 为 EID 36，绘制前后各 16,384 个像素全部匹配。 | [捕获](https://github.com/nodegetout/renderdoc/releases/download/renderdoc-mac-validation-db63acfed/M1-m1-narrow_frame180.rdc) · [M1 证据包][zip-M1]（qrenderdoc 报告 `qrenderdoc-narrow/qrenderdoc-report.json`） | 验收覆盖当前样例的 Metal 路径。 |
| 2026-12-27 | E1 初测 | Unity 6000.7.1f1，原签名 arm64 编辑器 / Metal | **阻塞**。内置入口和项目插件两条路径都经过实测；启动预加载后，Game View 的设备仍有 0 个捕获器。 | [E1 证据包][zip-E1]（Game View 证据 `preload/README.md`） | 次日复验见下行。 |
| 2026-12-28 | E1 | `88fb3501a`，Unity 6000.7.1f1 原签名 arm64 Editor，macOS 27.2.1 / Apple M4 Pro | **通过**。Game View 抓一帧后自动打开 qrenderdoc。退出 Editor 后再次打开文件，EID 11 的索引、输入纹理和绘制前后各 16,384 个 RGB 像素均匹配。 | [Game View 捕获](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.2/E1-unity-editor-game-view.rdc) · [自动打开及事件选择](https://raw.githubusercontent.com/nodegetout/renderdoc/02f93d96ea0e0a3cf6493defad5e9c831b6d1da5/docs/validation/E1/auto-open.json) · [退出后回放](https://raw.githubusercontent.com/nodegetout/renderdoc/02f93d96ea0e0a3cf6493defad5e9c831b6d1da5/docs/validation/E1/replay-after-exit.json) | 入口为 Unity 项目菜单；回放使用本分支的 qrenderdoc 和 Apple `gpudebug`。 |
| 2026-12-29 | A3 | UE 5.7.4 Development，Mac qrenderdoc 和手机服务 `02f93d96e`，PLC110 / Vulkan | **通过**。第 141 帧，MobileBasePass 的 EID 332。游戏退出后从 Mac 文件在手机上回放，六个索引与纹理的 16 字节均匹配，绘制前后各验证 16,384 个像素。 | [Vulkan 捕获](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.3/A3-PLC110-unreal-vulkan.rdc) · [选中目标 draw](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.3/A3-PLC110-EID332.png) · [独立校验](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/replay/independent-verification.json) | 右上象限的蓝通道较理论值高 1，在预设容差内，与游戏自身 GPU 读回一致。 |
| 2026-12-29 | M2 | UE 5.7.4 arm64 Development，Apple M4 Pro / Metal，RenderDoc `f814dc43c` | **通过**。第 143 帧，EID 10；六个索引、四个纹素均匹配，绘制前后各 16,384 个像素零差异。 | [原始 RDC](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.4/M2-UE5.7.4-macOS-Metal.rdc) · [逐事件回放记录](https://raw.githubusercontent.com/nodegetout/renderdoc/2fe37359ed78503c8ba5376186a3721db813fa2c/docs/validation/M2/replay/replay-report.json) | 覆盖独立游戏中使用 A3 网格的专用 UE RHI pass；编辑器视口另见 E2。 |
| 2026-12-29 | E2 | UE 5.7.4 arm64 Development Editor，Apple M4 Pro / Metal，RenderDoc `9b20d2317` | **通过**。活动 Level Viewport 抓帧并自动打开。编辑器进程退出后从磁盘重开，选中 EID 229。六个索引、输入纹理 16 字节、绘制前后各 16,384 个 RGBA8 像素均匹配。 | [原始 RDC](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.5/E2-UE5.7.4-Level-Viewport-Metal.rdc) · [退出后回放报告](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/replay/reopen/replay-report.json) · [复现步骤](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/README.md) | 入口为活动视口的插件命令，覆盖该网格专用 UE RHI pass。 |

### M1 · Unity macOS Metal Player

arm64 Development Player 在 Apple M4 Pro 上以 Metal 运行。首个阻塞来自指定最大命令缓冲数的队列创建，随后补齐 Unity 实际使用的呈现帧边界、预编译着色器及函数常量、纹理初态、采样器、索引与深度状态，以及在 render pass 中间停下时的颜色保存。Player 自检通过、发起抓帧并以状态 0 退出。独立回放进程和 Mac qrenderdoc 分别从磁盘打开同一份 .rdc。[M1 证据包][zip-M1]（可重建工程 `m1-project-source.zip`、队列最小复现 `repro-command-queue.mm`、Player 日志 `m1-narrow-player.log`、捕获所用库哈希 `m1-narrow-library.sha256`）

| 第 180 帧的核验项 | 实测 |
| --- | --- |
| 事件定位 | qrenderdoc Event Browser 选中 EID 36，显示 `drawIndexedPrimitives(6, Buffer 27267)`。Present 为 EID 97。 |
| 索引与输入 | 按 Metal 调用参数读取缓冲区 27267，UInt16 索引为 `2,0,3,3,0,1`。片元槽 0 的资源 27257 为 2×2 RGBA8，16 个字节与样例一致。 |
| 输出与深度 | 颜色附件 27258 为 128×128 RGBA8，深度附件为 27259。按样例预期逐像素对照 EID 35、36、40，三次均为 **0 / 16,384 个差异**。目标 draw 写出四色纹理，中心遮挡区仍为 RGBA8 `188,32,208,255`，背景为 `16,32,48,255`。 |
| 回归 | 核心 58 例、qrenderdoc 6 例、Python 绑定一致性、Metal 三角形、Metal compute 和 MoltenVK 三角形全部通过。 |

[M1 证据包][zip-M1]（独立回放及原始字节 `replay-narrow/replay-report.json`、事件浏览器截图 `qrenderdoc-narrow/event-36.png`、绘制前 `qrenderdoc-narrow/before-draw.png`、绘制后 `qrenderdoc-narrow/after-draw.png`、最终构建回归证据 `regression/`）

捕获日志对部分其他纹理报告了不支持的初态快照格式。索引和片元绑定取自结构化 Metal 调用，数据从对应资源读回。事件截图中可见选中的 draw 和 RT0 输出缩略图，中心大视图区为空；像素判定依据是实际颜色附件的读回。回放证据、样例工程和日志已归档至 M1 证据包。[M1 证据包][zip-M1]（捕获日志 `m1-narrow-renderdoc.log`、本轮产物校验和 `M1-SHA256SUMS`）

### UE 与 Android 工具链实机核查

| 编辑器安装位置 | Android 工具链 | 引擎实测 |
| --- | --- | --- |
| UE 5.6.0，`/Volumes/Workshop/UnrealEngine/UE_5.6`，编辑器含 arm64 和 x86_64 | android-34，Build Tools 34.0.0，NDK r25b（25.1.8937393） | Turnkey 的 VerifySdk 返回 Valid。[M1 证据包][zip-M1]（日志 `ue56-turnkey.log`） |
| UE 5.7.4，`/Volumes/Workshop/GitReps/UE5SourceCodeLearning`，arm64 编辑器 | android-34，Build Tools 35.0.1，NDK r27c（27.2.12479018） | UnrealBuildTool 的 ValidatePlatforms 返回 Android VALID r27c。[M1 证据包][zip-M1]（日志 `ue574-ubt.log`） |

两次验证在各自进程内指定 SDK 根目录 `/Volumes/Workshop/AndroidSDK`、对应 NDK 和 Temurin JDK 21.0.8。CMake 为 3.22.1。ADB 36.0.0 已识别 PLC110（Android 16 / API 36）。此处记录的是 2026-12-27 的工具链检查，A3 的执行结果见下节。[M1 证据包][zip-M1]（环境清单 `environment.json`）

### M2 · Unreal macOS Metal 独立游戏

**2026-12-29 通过。** UE 5.7.4 源码 `ee5227ad6` 构建了 arm64 macOS Development 独立游戏 `A3Fixture.app`。游戏在 Apple M4 Pro、macOS 27.2.1 上报告 `Development=1 ARM64=1 RHI=Metal`，窗口标题为 `SF_METAL_SM5`。复核了 A3 的 OBJ、原始 PNG 和五个 UE 场景及资源文件，两份工程中的对应文件逐字节相同。[样例工程及构建脚本](https://raw.githubusercontent.com/nodegetout/renderdoc/2fe37359ed78503c8ba5376186a3721db813fa2c/docs/validation/M2/unreal-project-source.zip) · [原生游戏日志](https://raw.githubusercontent.com/nodegetout/renderdoc/2fe37359ed78503c8ba5376186a3721db813fa2c/docs/validation/M2/native/game.log) · [游戏窗口](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.4/M2-UE5.7.4-game.png)

**捕获与重开。** qrenderdoc 和捕获库使用 `f814dc43c`。游戏从 UE Metal RHI 获取实际设备和图形队列，注册后在渲染帧边界调用 `RENDERDOC_TickMetalCaptureQueue`。首轮捕获有场景和 Slate 事件，但缺少目标 pass。样例随后在帧边界前提交已有命令并等待 RHI 线程，在验收 pass 结束后同样提交，Metal 使用同步提交模式。qrenderdoc（PID 40095）从运行中的独立游戏（PID 40100）请求并保存了第 143 帧；游戏退出，采集窗口关闭。新启动的 qrenderdoc（PID 40208）在同一台 Mac 上重开文件并选中 EID 10。原始文件为 115,470,059 字节，SHA-256 为 `f9d8a3711430d1865f36eb3cd7788b252750c2353d788e7cf39c584ef70bdd06`。[原始 RDC](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.4/M2-UE5.7.4-macOS-Metal.rdc) · [抓帧和退出记录](https://raw.githubusercontent.com/nodegetout/renderdoc/2fe37359ed78503c8ba5376186a3721db813fa2c/docs/validation/M2/capture/capture-gui.json) · [选中目标 draw 的 qrenderdoc 窗口](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.4/M2-qrenderdoc-EID10.png)

**索引与纹理。** 在独立游戏的 `M2_A3_IndexedTexturedQuad_128` RHI pass 中，EID 9 是写入左上角单像素的检查点，EID 10 使用 UE 烘焙网格的实际索引缓冲区和原始纹理绘制四边形。顶点位置和 UV 来自同一个烘焙网格，转为 UE 屏幕着色器的顶点布局。游戏视口同时显示常规场景和验收附件的预览。EID 10 是单实例索引三角形绘制，base vertex 和字节偏移均为 0；回放读出六个 UInt16 索引 `0, 1, 2, 2, 1, 3`。片元纹理槽 0 的 `A3_Quadrants_RGBA8` 为 2 × 2、线性 BGRA8，转换为 RGBA8 后四个纹素的 16 字节与 A3 PNG 完全一致。[事件及绑定读数](https://raw.githubusercontent.com/nodegetout/renderdoc/2fe37359ed78503c8ba5376186a3721db813fa2c/docs/validation/M2/replay/replay-report.json) · [回放导出的输入纹理](https://raw.githubusercontent.com/nodegetout/renderdoc/2fe37359ed78503c8ba5376186a3721db813fa2c/docs/validation/M2/replay/fragment-texture.png)

**绘制前后。** RT0 是线性 `B8G8R8A8_UNORM`、128 × 128 的 `A3_Offscreen_RGBA8_128`。下表以左上为原点，给出 qrenderdoc 的 RGBA8 十六进制读数。绘制前后各比较 16,384 个像素，均与独立参考图逐像素相同；绘制后的结果也与未加载 RenderDoc 的游戏从 GPU 读回的 65,536 字节完全一致，SHA-256 为 `0b7fcfc276de61231569e3f3a303308d92554990749b1f6001d8d175931b4bd4`。本样例的 alpha 均为 FF。[绘制前](https://raw.githubusercontent.com/nodegetout/renderdoc/2fe37359ed78503c8ba5376186a3721db813fa2c/docs/validation/M2/replay/before-draw.png) · [绘制后](https://raw.githubusercontent.com/nodegetout/renderdoc/2fe37359ed78503c8ba5376186a3721db813fa2c/docs/validation/M2/replay/after-draw.png) · [原生 GPU 读回](https://raw.githubusercontent.com/nodegetout/renderdoc/2fe37359ed78503c8ba5376186a3721db813fa2c/docs/validation/M2/native/target.rgba)

| 附件坐标 | EID 9 后 | EID 10 后 |
| --- | --- | --- |
| (44, 44) 左上 | `00 00 00 FF` | `28 C8 48 FF` |
| (84, 44) 右上 | `00 00 00 FF` | `F0 C0 38 FF` |
| (44, 84) 左下 | `00 00 00 FF` | `E0 30 20 FF` |
| (84, 84) 右下 | `00 00 00 FF` | `28 58 E8 FF` |
| (8, 8) 背景 | `00 00 00 FF` | `00 00 00 FF` |
| (0, 0) 检查点 | `E0 30 20 FF` | `E0 30 20 FF` |

qrenderdoc 事件浏览器已选中 EID 10，RT0 缩略图可见四个色块。此版本的 Texture Viewer 主画布在本次重开后空白，且时间线显示 Frame #0；上面的第 143 帧取自采集端记录。逐事件像素来自回放控制器的附件读回与 PickPixel。另行解压归档并启动新 qrenderdoc 后，得到相同的 EID、绑定和像素。[归档重开校验](https://raw.githubusercontent.com/nodegetout/renderdoc/2fe37359ed78503c8ba5376186a3721db813fa2c/docs/validation/M2/replay/package-check.json)

同提交的 58 个核心用例、6 个 GUI 用例和 Python 绑定一致性检查通过。Metal 三角形、Metal compute、MoltenVK 三角形以及既有 Unity M1、E1 捕获均通过回放回归。[复核步骤](https://raw.githubusercontent.com/nodegetout/renderdoc/2fe37359ed78503c8ba5376186a3721db813fa2c/docs/validation/M2/README.md) · [回归记录](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.4/M2-test-logs.zip) · [构建与捕获日志](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.4/M2-test-logs.zip)

### A3 · Unreal Android Development 游戏

2026-12-29 使用 UE 5.7.4 源码提交 `ee5227ad6` 构建了可调试的 arm64 Android Development 游戏 `org.renderdoc.a3unreal`。Mobile Forward 场景用 2 × 2 纹理绘制带六个索引的四边形，正交相机捕捉 128 × 128 图像。项目启用 Vulkan ES3.1，关闭 OpenGL ES 与 Mobile HDR。完整的 Android_ASTC 烘焙、UnrealPak 和 UAT 打包均通过。该纹理由 UE 以未压缩 BGRA8 保存。APK 包含 AArch64 的 `libUnreal.so` 和嵌入式游戏数据，共 138,621,884 字节，SHA-256 为 `56cf03f369689459d902b182e56ea07bf5b37e5934c46e9285bf8387d0759680`。[样例项目与构建脚本](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/unreal-project-source.zip) · [APK 核验](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/packaging/apk-verification.json) · [包内数据](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/packaging/apk-payload.json)

抓帧前从 Android 烘焙文件独立读出六个 UInt16 索引 `0, 1, 2, 2, 1, 3`、顶点位置、UV 及纹理字节。Mac 端使用 `02f93d96e` 发行版 qrenderdoc，PLC110 的 arm64 服务 APK 与该发行版逐字节一致。UE 源码工作区缺少的两个 libunwind 头文件已从本机同版本 UE 源码包补齐。[烘焙数据及哈希](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/reference/cooked-buffer-reference.json) · [构建环境](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/packaging/environment.json) · [头文件记录](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/packaging/android-libunwind-headers.json) · [手机服务版本](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/packaging/service-installed.txt)

**真机抓帧与重开。** PLC110 实际运行日志记录 `UE=5.7.4`、`Development=1`、`RHI=Vulkan`、`MobileShadingPath=0`。Mac 的 qrenderdoc 从该手机抓取第 141 帧并将 15,131,606 字节的文件保存到本地，SHA-256 为 `65dd0ec15e38bf8be61ab6edef3e24fbc170b58c81af7b124d638bf1dd3222ee`。GameActivity 主进程 PID 为 25621；退出后查询该包已无 PID，GUI 此时尚未打开捕获。随后 qrenderdoc 将同一份 Mac 文件传回 PLC110，以 Vulkan 远程回放并选中 EID 332。Unreal 的内部帧标记为 `Frame 140`，qrenderdoc 的捕获帧号为 141。[原始 RDC](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.3/A3-PLC110-unreal-vulkan.rdc) · [退出记录](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/replay/player-after-exit.txt) · [远程 GUI 报告](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/replay/gui-validation.json) · [事件截图](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.3/A3-PLC110-EID332.png)

**目标 draw。** 在 `A3_OffscreenMobileForward → MobileBasePass` 内，EID 332 是网格 `A3_IndexedTexturedQuad` 的单实例 `vkCmdDrawIndexed`。从绑定的索引缓冲区偏移 3264 读出 12 字节，六个 UInt16 值及顺序与烘焙数据一致。片元阶段 descriptor set 1、binding 1 的输入是 2 × 2 的 `A3_Quadrants_RGBA8`，格式为 `B8G8R8A8_UNORM`，四个纹素的全部 16 字节与原图一致。[输入纹理](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/replay/sampled-texture.png) · [抓帧前保存的参考值](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/verify/fixture-reference.json)

**绘制前后。** 读取 RT0 的 `SceneColor`，格式为 `B8G8R8A8_UNORM`，大小 128 × 128，mip、层、样本均为 0。下表按左上原点及 RGBA8 给出十进制值。EID 331 为绑定索引缓冲区后的状态，EID 332 为绘制后的状态。[绘制前](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/replay/before-draw.png) · [绘制后原始 RGBA](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/replay/after-draw.png) · [绘制后 RGB 预览](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/replay/after-draw-rgb-preview.png)

| 附件坐标 | EID 331 | EID 332 | 游戏 GPU 读回 |
| --- | --- | --- | --- |
| (44, 44) 左上 | (0, 0, 0, 255) | (101, 226, 135, 0) | (101, 226, 135, 0) |
| (84, 44) 右上 | (0, 0, 0, 255) | (247, 221, 120, 0) | (247, 221, 120, 0) |
| (44, 84) 左下 | (0, 0, 0, 255) | (239, 111, 90, 0) | (239, 111, 90, 0) |
| (84, 84) 右下 | (0, 0, 0, 255) | (101, 150, 243, 0) | (101, 150, 243, 0) |
| (8, 8) 背景 | (0, 0, 0, 255) | (0, 0, 0, 255) | (0, 0, 0, 255) |

独立解码导出的 PNG 后，绘制前的 16,384 个像素均与清屏值完全相同。绘制后 9,984 个背景像素保持不变，四个前景象限各有 1,600 个像素。右上象限的蓝通道为 120，抓帧前计算的理论值为 119，符合为片元输出预设的 RGB 每通道 ±1 容差；其余通道与区域逐值匹配。游戏另行在手机上读回的五处像素与回放零差异。[独立全图校验](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/replay/independent-verification.json) · [游戏日志](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/replay/player-logcat.log) · [复现步骤](https://raw.githubusercontent.com/nodegetout/renderdoc/9399f2258ef62b9816a325ac32e31f1e36589900/docs/validation/A3/README.md)

### E1 · Unity Editor Game View

**2026-12-28 通过。** Unity 6000.7.1f1 在 Apple M4 Pro 上以 Metal 运行带纹理的索引网格。Play Mode 中，项目菜单 `Tools → RenderDoc → Capture Game View (E1)` 从相机渲染回调抓取一帧。编辑器保存了 10,540,645 字节的 `.rdc`，并自动打开 qrenderdoc。验收脚本在事件浏览器中选中 EID 11。该测试 Editor 正常退出后，另一个 qrenderdoc 进程从磁盘重开同一文件，再次选中 EID 11。捕获 SHA-256 为 `5a62316d630cee1b873fbeb26865e34639613716ded80872d81be8b8b6b2d6c5`。[捕获文件](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.2/E1-unity-editor-game-view.rdc) · [编辑器捕获及启动日志](https://raw.githubusercontent.com/nodegetout/renderdoc/02f93d96ea0e0a3cf6493defad5e9c831b6d1da5/docs/validation/E1/editor-capture.txt) · [退出记录](https://raw.githubusercontent.com/nodegetout/renderdoc/02f93d96ea0e0a3cf6493defad5e9c831b6d1da5/docs/validation/E1/editor-exit.txt) · [重开后的 GUI 报告](https://raw.githubusercontent.com/nodegetout/renderdoc/02f93d96ea0e0a3cf6493defad5e9c831b6d1da5/docs/validation/E1/reopened-gui.json)

**捕获器为 0 的原因。** 初测中，Unity 内置的 RenderDoc 入口报告 `IsSupported=False`。即使项目原生插件已在图形初始化前加载 RenderDoc，编辑器最终选用的原生 Metal 设备仍未注册帧捕获器。检查此版本的编辑器二进制可见，`CreateMetalGfxDevice → UnityGetMetalDevice → GetMetalDevice` 会通过 `MTLCopyAllDevices` 枚举设备，另有显示器偏好及系统默认设备等选择路径。运行记录确认选中了 Apple M4 Pro，具体返回设备的分支无法仅凭日志判定。`UnityGetMetalCommandQueue` 在所选设备上调用 `newCommandQueueWithMaxCommandBufferCount:` 并缓存队列。[原始初测证据包][zip-E1] · [设备与队列调用记录](https://raw.githubusercontent.com/nodegetout/renderdoc/02f93d96ea0e0a3cf6493defad5e9c831b6d1da5/docs/validation/E1/device-path.txt)

**项目侧接入。** 在 Game View 渲染线程上通过 Unity 的公开接口 `IUnityGraphicsMetalV2` 取得当前设备、队列及命令缓冲区，用新增的 `RENDERDOC_RegisterMetalCaptureQueue` 注册该队列。捕获开始、结束两处均核对了队列所属设备、命令缓冲区所属队列和设备。日志记录捕获状态为 1，Unity 提交了同一命令缓冲区，随后 RenderDoc 成功保存。该路径使用 `MTLCaptureManager` 录制队列，并将 Apple GPU trace 嵌入 RDC；在配有 `gpudebug` 的 Mac 上用本分支构建回放。验收覆盖示例相机的 Built-in Render Pipeline 和二维 RGBA8 颜色附件。旧版 Release 早于该捕获格式。[项目源码与构建脚本](https://raw.githubusercontent.com/nodegetout/renderdoc/02f93d96ea0e0a3cf6493defad5e9c831b6d1da5/docs/validation/E1/unity-project-source.zip) · [Unity Game View 截图](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.2/E1-unity-game-view.png) · [qrenderdoc 选中 EID 11](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.2/E1-qrenderdoc-event11.png)

**事件和像素。** EID 10 的三个索引绘制红色背景小三角。EID 11 在同一张 128 × 128 的 `A2_Offscreen_RGBA8_128` 上绘制带纹理的四边形。回放读回六个 UInt16 索引 `2, 0, 3, 3, 0, 1`，片元槽 0 的 2 × 2 纹理 `A2_Quadrants_RGBA8` 与原始 16 字节一致。EID 15 将结果绘入最终 Game View。下表使用验收脚本的附件坐标，各通道以十六进制 RGB8 表示。两个事件的完整 RGB 图像分别与独立录制的 Apple GPU 回放逐像素一致，容差为零。[索引、纹理与完整图像校验](https://raw.githubusercontent.com/nodegetout/renderdoc/02f93d96ea0e0a3cf6493defad5e9c831b6d1da5/docs/validation/E1/replay-after-exit.json) · [EID 10 图像](https://raw.githubusercontent.com/nodegetout/renderdoc/02f93d96ea0e0a3cf6493defad5e9c831b6d1da5/docs/validation/E1/event10.png) · [EID 11 图像](https://raw.githubusercontent.com/nodegetout/renderdoc/02f93d96ea0e0a3cf6493defad5e9c831b6d1da5/docs/validation/E1/event11.png) · [最终 Game View 颜色附件](https://raw.githubusercontent.com/nodegetout/renderdoc/02f93d96ea0e0a3cf6493defad5e9c831b6d1da5/docs/validation/E1/game-view-blit.png)

| 附件坐标 | EID 10 后 | EID 11 后 |
| --- | --- | --- |
| (44, 44) | `10 20 30` | `E0 30 20` |
| (84, 44) | `10 20 30` | `28 C8 48` |
| (44, 84) | `10 20 30` | `28 58 E8` |
| (84, 84) | `10 20 30` | `F0 C0 38` |
| (7, 64)，小三角内 | `E0 30 20` | `E0 30 20` |
| (8, 8)，背景 | `10 20 30` | `10 20 30` |

核心单测通过 58 个用例，qrenderdoc 单测通过 6 个用例，Python 绑定一致性检查通过。原有 Metal 三角形、Metal compute 和 MoltenVK 三角形均已重新抓取并通过回放校验。[E1 验收包](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.2/validation-E1.zip)（回归日志与报告 `docs/validation/E1/regression/`） · [复现步骤与校验和](https://raw.githubusercontent.com/nodegetout/renderdoc/02f93d96ea0e0a3cf6493defad5e9c831b6d1da5/docs/validation/E1/README.md)

### E2 · Unreal Editor Level Viewport

**发行与下载核验。** [v1.48-renderdoc-mac.5](https://github.com/nodegetout/renderdoc/releases/tag/v1.48-renderdoc-mac.5) 对应提交 `6c7791079`。从公开地址重新下载全部 12 件附件，逐一与本地 SHA-256 比对通过。[完整 E2 验收包](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.5/validation-E2.zip) 包含插件补丁、原始 RDC、截图和日志。也可分别下载[抓帧时的 Level Viewport 截图](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.5/E2-Level-Viewport.png)、[原始测试日志](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.5/E2-test-logs.zip)和[校验清单](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.5/SHA256SUMS.txt)。两份选中 EID 229 的窗口截图字节相同，两次会话的区别见下文的进程记录与回放报告。

**macOS 最低版本。** [Apple Silicon 安装包](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.5/RenderDoc-1.48-renderdoc-mac.5-arm64.dmg) 的部署目标为 macOS 15.0，使用 ad-hoc 签名，未经 Apple 公证。只读 DMG 中的 105 个 Mach-O 均为 arm64，最低系统版本均为 15.0 或更低。安装包 SHA-256 为 `6c2e96be0c2a58c45bd75c5b356d6d8537f7b1f1808cf2f598f01a89de296178`。在 M4 Pro、macOS 27.2.1 上从该 DMG 启动 qrenderdoc，重开本次 UE 原始 RDC 后，EID 229 的索引和输入纹理吻合，EID 228、229 的附件逐像素比对均通过。[安装包审计与 E2 回放证据](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.5/E2-release-validation.zip)

在 arm64 macOS 15.1.1（24B91）虚拟机中，使用同一份只读 DMG 启动了命令行、Qt Cocoa 界面和内置 Python。普通 Metal 三角形回放的 4,096 个像素全部匹配。使用随包的 Vulkan loader 和 MoltenVK 在虚拟 GPU 新抓的三角形也能重开回放，EID 5 的四个 RGBA8 采样点全部匹配。另一个在 M4 Pro 上捕获的 Vulkan 帧在虚拟 GPU 上因显存分配大小不同而无法回放。该 15.1.1 系统缺少 `/usr/bin/gpudebug`，因此这份 UE Level Viewport 的嵌入式 Apple GPU trace 无法在该系统回放。15.0 为二进制部署下限，本次最低实测版本为 15.1.1。[macOS 15 运行日志与回放证据](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.5/E2-macOS15-runtime.zip)

**2026-12-29 通过。** UE 5.7.4 arm64 Development Editor 在 Apple M4 Pro 上以 Metal RHI 打开 M2 的地图。项目的五个 UE 资源及原始 OBJ、PNG 与 M2 逐字节相同。在编辑器世界 `/Game/A3Fixture/A3FixtureMap` 的活动 Perspective Level Viewport 中，先用未加载 RenderDoc 的独立进程读回 GPU 基准图。正式抓帧时使用 UE 自带插件的控制台命令 `renderdoc.CaptureFrame`，延迟 20 秒后抓取活动视口的一次重绘，未进入 PIE。验证 pass 直接绑定网格的 LOD0 索引缓冲区与原始纹理，产生的四色图在 Level Viewport 可见。[工程与源码](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/unreal-project-source.zip) · [资源摘要](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/build/fixture-assets.json) · [独立视口截图](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/native/level-viewport.png) · [独立 GPU 读回](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/native/target.rgba)

**自动打开与退出后重开。** Editor PID 85410 在原生 Metal 图形队列上保存了 52,032,006 字节的 RDC，SHA-256 为 `d43880129b92875cb1a644a3d05b077c1477d633b1d29113f39d96ec05ce2406`。由 Editor 启动的 qrenderdoc 子进程 PID 85569 打开该文件后选中目标 draw。对这一轮采集进程发送 SIGTERM 时，UE 在 TaskGraph 关闭阶段等待，随后用 SIGKILL 结束了这个测试 Editor。确认 PID 消失后，全新的 qrenderdoc PID 86396 从磁盘打开同一路径、同一 SHA-256 的文件，在 Mac 上完成 Metal 本地回放。[原始 RDC](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.5/E2-UE5.7.4-Level-Viewport-Metal.rdc) · [插件日志](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/capture/viewport-and-capture.txt) · [进程父子关系](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/capture/processes-before-editor-exit.txt) · [自动打开截图](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.5/E2-qrenderdoc-auto-EID229.png) · [编辑器退出记录](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/capture/editor-exit.txt) · [独立重开截图](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.5/E2-qrenderdoc-reopened-EID229.png)

**编辑器正常关闭的补验。** 另起独立 Editor 尝试通过 UE 的 `CLOSE_SLATE_MAINFRAME` 正常关闭。启动期间，存放 UE 的外置 AppleRAID 条带卷 `Workshop` 离线，系统列出一块成员盘为 `Missing/Damaged`。该次补验未取得正常退出码。上面的原始捕获、退出后重开及像素结果均已在卷离线前完成，并归档到 Mac 内置盘。[卷状态](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/normal-exit/volume-status.txt) · [补验运行记录](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/normal-exit/result.txt)

**索引与纹理。** 该帧列出 251 个事件。Metal render encoder `E2_A3_IndexedTexturedQuad_128` 内，EID 228 绘制单像素检查点，EID 229 是绘制网格的单实例 `drawIndexedPrimitives`。在 `MTLBuffer 363` 偏移 0 处读取 12 字节，得到六个 UInt16 索引 `0, 1, 2, 2, 1, 3`。片元槽 0 的 `A3_Quadrants_RGBA8` 为 2 × 2 的 `B8G8R8A8_UNORM`，转换为 RGBA8 后，四个纹素为 `E03020FF 28C848FF 2858E8FF F0C038FF`，与 M2 原图完全一致。[索引原始字节](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/replay/reopen/indices.uint16le) · [片元输入](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/replay/reopen/fragment-texture.png) · [完整回放报告](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/replay/reopen/replay-report.json)

**绘制前后。** 颜色附件 `A3_Offscreen_RGBA8_128` 为单采样 128 × 128 的 `B8G8R8A8_UNORM`，读取 mip 0、层 0、样本 0。下表按左上原点列出 RGBA8 十六进制值。回放的全图数据与预期在绘制前、后各有 **0 / 16,384 个差异**。绘制后还与独立 Editor 的 GPU 读回逐字节相同。回放未在后续七个 draw 中列出同一资源的直接片元绑定，因此最终视口合成以 Editor 截图为证，逐像素结论限于这个附件。[EID 228 图像](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/replay/reopen/event-228-before.png) · [EID 229 图像](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/replay/reopen/event-229-after.png) · [未注入 Editor 的全图校验](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/native/pixel-check.txt)

| 坐标 | EID 228 后 | EID 229 后与独立 GPU 读回 |
| --- | --- | --- |
| (44, 44) | `00 00 00 FF` | `28 C8 48 FF` |
| (84, 44) | `00 00 00 FF` | `F0 C0 38 FF` |
| (44, 84) | `00 00 00 FF` | `E0 30 20 FF` |
| (84, 84) | `00 00 00 FF` | `28 58 E8 FF` |
| (8, 8) | `00 00 00 FF` | `00 00 00 FF` |
| (0, 0) | `E0 30 20 FF` | `E0 30 20 FF` |

**UE 插件。** UE 5.7.4 源码提交 `ee5227ad6` 的 RenderDoc 插件和第三方头文件规则原先未启用 Mac。适配后的插件加载指定的 `librenderdoc.dylib`，从 UE Metal RHI 取得设备与图形队列。单视口捕获在渲染线程提交完已有工作后开始，在选中视口完成一次重绘并提交 GPU 工作后结束；随后用应用 API 将保存的 RDC 路径传给 qrenderdoc。工具栏绑定其所属的 Level Viewport，控制台命令 `renderdoc.CaptureFrame` 使用当前活动视口。[UE 5.7.4 插件补丁](https://github.com/nodegetout/renderdoc/releases/download/v1.48-renderdoc-mac.5/E2-UE5.7.4-macos-renderdoc.patch) · [安装与抓帧步骤](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/plugin/README.md)

**Mac 回放界面。** `e5663c57a` 修复了 `LaunchReplayUI` 在 macOS 工程目录及已安装应用包中查找 qrenderdoc 的路径，含空格的捕获文件名可作为单个参数传递。`9b20d2317` 修复了 Texture Viewer 主画布在 M2 中显示为空白的问题。修复前中央画布的 Metal drawable 为 0 × 0；修复后同一份 M2 捕获在 1068 × 977 点的画布上得到 2136 × 1954 个 backing pixels，实际显示了四个色块。单独调整窗口大小后，drawable 也随视图重新定尺寸。58 个核心用例、6 个 GUI 用例及 Python 绑定一致性检查通过。Metal 三角形、Metal compute、MoltenVK 三角形及 E1 已保存捕获的回放也通过。[主机版本和二进制摘要](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/host/environment.json) · [窗口尺寸复核](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/host/viewer-regression.json) · [截图及主机回归日志](https://raw.githubusercontent.com/nodegetout/renderdoc/6c7791079b850198c153f70285829ad5b764463c/docs/validation/E2/host/host-regression.zip)

### A1 真机复核记录

Mac 上的 qrenderdoc 从 `OnePlus PLC110` 远程上下文启动可调试样例 `org.renderdoc.a1triangle`，抓取一帧并保存到 Mac。样例退出前 PID 为 `11941`，退出后查无进程。此时 GUI 尚未打开捕获；随后从本机文件复制回同一手机并打开，报告中的 `source_file_local` 和 `remote_replay` 均为 `true`。本机文件为 52,221 字节，SHA-256 为 `59da8455b6bca5caa9d25fc2aa6a8f937e1f89ba1e0e4aff5665162b22ebe776`。[A1 证据包][zip-A1]（事件选择截图 `gui-remote-draw.png`）

EID 8 是三顶点 `vkCmdDraw`。通过 `ReplayController.GetTextureData` 读取手机回放的颜色附件 `ResourceId::406`，格式为 `R8G8B8A8_UNORM`，大小为 2659 × 1272，子资源为 mip 0、层 0、样本 0。下表为十六进制 RGBA8；对导出的两张 PNG 另行解码，再次得到相同读数。[A1 证据包][zip-A1]（绘制前 `before-draw.png`、绘制后 `after-draw.png`、独立核验 `independent-verification.json`）

| 采样点 | EID 7 实测 | EID 8 实测 | 预期变化 |
| --- | --- | --- | --- |
| 三角形中心 (1329, 636) | `33 33 33 FF` | `00 FF 00 FF` | 灰色变为绿色 |
| 背景 (332, 159) | `33 33 33 FF` | `33 33 33 FF` | 保持灰色 |

服务包 `org.renderdoc.renderdoccmd.arm64` 的 `versionCode` 为 148，`versionName` 与主机完整提交 `96ad080d5557aaaf80ad57270dd012f07b810b71` 一致。服务和样例的已安装 APK 均与 Mac 上各自的构建产物 SHA-256 相符。[A1 证据包][zip-A1]（服务 APK `service/bin/org.renderdoc.renderdoccmd.arm64.apk`、服务构建日志 `service/build.log`、ABI 与签名核验 `service/verify.log`、样例 APK `sample/out/a1-triangle-arm64-debug.apk`）

复现此样例时使用 Vulkan 1.1，在 manifest 的 `<queries>` 声明 arm64 服务包，并关闭 NativeActivity 的系统 UI 硬件加速。前三次启动分别遇到系统 HWUI 初始化失败、样例查不到捕获层、Vulkan 1.0 设备创建时缺少 device-group 呈现入口。上述配置通过了 PLC110 实测，三角形仍通过 Vulkan swapchain 呈现。[A1 证据包][zip-A1]（样例源码和构建脚本 `sample/`、GUI 验证脚本 `validate-a1-gui.py`、GUI 验证参数 `gui-config.json`）

### A1-GLES 真机复核记录

复用了 A1 已安装的 arm64 服务，版本为 148，提交为 `96ad080d5557aaaf80ad57270dd012f07b810b71`。安装包 SHA-256 与 Mac 上原始 APK 一致。样例通过 EGL 请求 ES 3 上下文，以 GLSL ES 3.00 绘制一个三角形。PLC110 实际返回 **OpenGL ES 3.2**，`GL_VENDOR=ARM`，`GL_RENDERER=Mali-G925-Immortalis MC12`，驱动版本串以 `v1.r49p1-03bet0` 开头。EGL 为 Android META-EGL 1.5，默认颜色附件为线性 RGBA8、无 MSAA。样例的 `glGetString` 与本机 RDC 的驱动初始化记录给出了相同的 GL 版本和渲染器。[A1-GLES 证据包][zip-A1-GLES]（服务核验 `service-before.txt`、样例源码与构建脚本 `sample/`、样例 APK `sample/out/a1-gles-triangle-arm64-debug.apk`、样例运行日志与完整 GL 版本 `sample-device.log`、RDC 结构化导出 `capture.xml`）

Mac qrenderdoc 保存第 29 帧后，结束样例 `org.renderdoc.a1gles` 并确认 PID `13221` 已退出。随后将 Mac 上保存的文件传回同一台 PLC110，重新打开并选中 **EID 3**。手机服务创建了 OpenGLES 回放设备，事件序列为 EID 2 清屏、EID 3 `glDrawArrays(GL_TRIANGLES, 0, 3)`、EID 4 `eglSwapBuffers`。本机 RDC 为 50,180 字节，SHA-256 为 `ff4101c789b7612fbb2488da98d937f42547eb539c7f497e8d151090cff8e7d1`。[下载 RDC](https://github.com/nodegetout/renderdoc/releases/download/renderdoc-mac-validation-db63acfed/A1-GLES-android-gles-triangle.rdc) · [A1-GLES 证据包][zip-A1-GLES]（选中 draw 与颜色附件的截图 `gui-remote-draw.png`、GUI 报告 `gui-validation.json`、远程设备日志 `replay-device.log`）

以下坐标以 2659 × 1272 颜色附件的左上角为原点。真机样例首帧的 `glReadPixels`、第 29 帧远程回放的 `GetTextureData` 和导出 PNG 独立解码的读数逐字节相符，通道容差为零。

| 采样点 | EID 2 清屏后的 RGBA8 | EID 3 绘制后的 RGBA8 |
| --- | --- | --- |
| 中心 (1329, 636) | `33 33 33 FF` | `00 FF 00 FF` |
| 背景 (332, 159) | `33 33 33 FF` | `33 33 33 FF` |

[A1-GLES 证据包][zip-A1-GLES]（绘制前 PNG `before-draw.png`、绘制后 PNG `after-draw.png`、独立复核报告 `independent-verification.json`、GUI 验证脚本 `validate-a1-gles-gui.py`）

复现时向 qrenderdoc 进程提供 Android SDK 路径，并将其 `platform-tools` 加入 `PATH`。Mac 的 OpenGL 预览代理记录了纹理格式查询兼容性问题；本次颜色附件已在手机读回并通过上述核验。[A1-GLES 证据包][zip-A1-GLES]（完整捕获与回放日志 `qrenderdoc-capture-replay.log`）

### A2 Unity Android 双后端复核记录

Unity 6000.7.1f1（修订号 `d6f3d73be958`）从同一项目分别构建 Vulkan-only 和 OpenGLES3-only 的 arm64 IL2CPP Development Player。两次运行均由 Player 的 `SystemInfo` 报告实际后端，`Debug.isDebugBuild` 为真。Mac qrenderdoc 通过 A1 的同一 arm64 服务在 OnePlus PLC110 上捕获，确认对应 Player 已退出，再将 Mac 保存的文件传回该手机回放。原始捕获、手机端服务和已安装 Player 都做了 SHA-256 核对。[A2 证据包][zip-A2]（可重建 Unity 工程 ZIP `unity-a2-source.zip`、构建与签名记录 `player/apk-verification.txt`、服务核验 `service.txt`）

| Player 和实测图形 API | 本机捕获与目标 draw | 证据 |
| --- | --- | --- |
| [A2 证据包][zip-A2]（Vulkan APK `player/a2-unity-vulkan.apk`），Mali-G925-Immortalis MC12，Vulkan 1.1.0，驱动 49.1.0 | 第 78 帧，EID 54，`vkCmdDrawIndexed`，411,810 字节。捕获时 Player PID 25173，重开前已退出。 | [RDC](https://github.com/nodegetout/renderdoc/releases/download/renderdoc-mac-validation-db63acfed/A2-unity-android-vulkan.rdc) · [A2 证据包][zip-A2]（Player 真机读数 `vulkan/a2-evidence.txt`、远程回放报告 `vulkan/gui-reinspection.json`、选中 draw 的截图 `vulkan/gui-remote-draw.png`） |
| [A2 证据包][zip-A2]（GLES APK `player/a2-unity-gles3.apk`），同一 GPU，Unity 后端 OpenGLES3，驱动实际返回 OpenGL ES 3.2 | 第 76 帧，EID 73，`glDrawElements`，773,004 字节。捕获时 Player PID 26563，重开前已退出。 | [RDC](https://github.com/nodegetout/renderdoc/releases/download/renderdoc-mac-validation-db63acfed/A2-unity-android-opengles.rdc) · [A2 证据包][zip-A2]（Player 真机读数 `gles/a2-evidence.txt`、远程回放报告 `gles/gui-reinspection.json`、选中 draw 的截图 `gles/gui-reinspection-draw.png`） |

**索引与输入纹理。** 在标记 `A2_IndexedTexturedQuad` 下选中目标 draw，通过各 API 的管线状态定位索引缓冲。两边的字节偏移、首索引和基顶点均为 0。前 12 字节 `02 00 00 00 03 00 03 00 00 00 01 00` 解码为六个 UInt16 索引 `[2, 0, 3, 3, 0, 1]`。从该 draw 的片元阶段实际使用的采样绑定定位到 `A2_Quadrants_RGBA8`，两边均为 2×2，mip 0、层 0，16 个字节相同。Vulkan 的反射绑定名为 `res13`，GLES 为 `_MainTex`。[A2 证据包][zip-A2]（索引与纹理核验脚本 `inspect-a2.py`）

**输出像素。** 颜色附件为线性、单采样的 `A2_Offscreen_RGBA8_128`。下表采用 Unity `ReadPixels` 的左下原点坐标，颜色均为十六进制 RGBA8。绘制前分别取 Vulkan EID 53 和 GLES EID 72，均读到清屏色 `10 20 30 FF`。

| 采样位置 | 输入纹理 texel | 两后端绘制后的输出 |
| --- | --- | --- |
| 左下 (44, 44) | (0, 0) | `E0 30 20 FF` |
| 右下 (84, 44) | (1, 0) | `28 C8 48 FF` |
| 左上 (44, 84) | (0, 1) | `28 58 E8 FF` |
| 右上 (84, 84) | (1, 1) | `F0 C0 38 FF` |
| 网格外背景 (8, 8) | — | `10 20 30 FF` |

为复核图像方向，在各自 draw 上读取顶点着色器输出的位置、UV 和实际视口。此场景中 UV (0, 0) 与 (1, 1) 对应原生窗口坐标 (24, 24) 与 (104, 104)。换算到左上原点 PNG 时，Unity 采样点 `(x, y)` 在 Vulkan 图中为 `(x, y)`，在 GLES 图中为 `(x, 127-y)`。独立解码两套绘制前后 PNG，并按该几何及纹理预测每个像素。每张图的 16,384 个像素均逐字节相符；绘制后每种纹理色各占 1,600 个像素，其余 9,984 个为背景。[A2 证据包][zip-A2]（独立核验结果 `independent-verification.json`、复核脚本 `verify-a2.py`）

**复现说明。** 初版最小项目的 IL2CPP 裁剪移除了 Unity 启动所需的内容加载模块，普通启动也复现了崩溃。最终项目通过 `Assets/link.xml` 保留该模块，两份 Player 均完成真机自检。Vulkan 回放在 EID 5 报告内存区域重叠并采用较慢的写入处理路径；此次 draw 的索引、纹理和像素均通过核验。[A2 证据包][zip-A2]（启动诊断 `player/startup-diagnosis.md`、Vulkan 诊断日志 `vulkan/qrenderdoc-reinspection-diagnostic.log`、GLES 诊断日志 `gles/qrenderdoc-reinspection-diagnostic.log`）

执行参考：[Android 真机抓帧](docs/how/how_android_capture.rst) · [远程回放](docs/how/how_network_capture_replay.rst) · [Android 构建](docs/CONTRIBUTING/Compiling.md#android) · [Unity 集成](https://docs.unity3d.com/6000.0/Documentation/Manual/RenderDocIntegration.html) · [Unreal 集成](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-renderdoc-with-unreal-engine)

[release]: https://github.com/nodegetout/renderdoc/releases/tag/renderdoc-mac-validation-db63acfed
[checksums]: https://github.com/nodegetout/renderdoc/releases/download/renderdoc-mac-validation-db63acfed/SHA256SUMS.txt
[zip-baseline]: https://github.com/nodegetout/renderdoc/releases/download/renderdoc-mac-validation-db63acfed/validation-baseline.zip
[zip-A1]: https://github.com/nodegetout/renderdoc/releases/download/renderdoc-mac-validation-db63acfed/validation-A1.zip
[zip-A1-GLES]: https://github.com/nodegetout/renderdoc/releases/download/renderdoc-mac-validation-db63acfed/validation-A1-GLES.zip
[zip-A2]: https://github.com/nodegetout/renderdoc/releases/download/renderdoc-mac-validation-db63acfed/validation-A2.zip
[zip-M1]: https://github.com/nodegetout/renderdoc/releases/download/renderdoc-mac-validation-db63acfed/validation-M1.zip
[zip-E1]: https://github.com/nodegetout/renderdoc/releases/download/renderdoc-mac-validation-db63acfed/validation-E1.zip
