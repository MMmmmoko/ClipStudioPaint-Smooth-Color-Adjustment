# CSPMOD 与 CLIP STUDIO PAINT 空闲熄屏及睡眠调查

调查日期 2026-12-08。对照 CSP 5.1.5、5.2.0、5.2.1 原版主程序，以及优动漫 EX 4.0.5。CSPMOD 使用 `Share/CSPMOD` 中的四份正式发布包。反馈中的「关闭屏幕」可能指等待 Windows 自动熄屏、手动关显示器、合盖或主动选择睡眠。当前没有反馈设备的实测日志，版本差异和具体触发方式都待确认。

项目维护者已在自己的 Windows 10 笔记本上实测。打开安装了最新版 CSPMOD 的 CSP，通过「电源 → 睡眠」主动触发和等待空闲超时，两种方式都能进入睡眠。这台设备未复现反馈。所进入的具体系统电源状态及该时段的电源请求未采集。

## 1. CSPMOD 源码

- CSPMOD 和私有功能源码中未见直接调用 `SetThreadExecutionState`、`Power{Create,Set,Clear}Request`、`SetSuspendState` 或发送模拟键鼠输入来保持唤醒的逻辑。两个自建窗口的 `WM_SYSCOMMAND` 分支处理窗口最大化等窗口命令，未处理 `SC_MONITORPOWER` 或 `SC_SCREENSAVE`。此搜索以项目源码为边界，另查了发布 DLL 的机器码及第三方库路径。
- `CSPMOD::OnAttachCSP` 在 `AddressTable::LoadOrBuild()` 成功后调用 `SDL_Init(SDL_INIT_VIDEO)`，早于 UI 线程及各功能初始化。被检发布包在初始化前未设置 `SDL_HINT_VIDEO_ALLOW_SCREENSAVER`。SDL 头文件版本为 3.2.16，发布 DLL 中带有 SDL 实现，发布包没有独立 SDL DLL。[CSPMOD.cpp](../../CSPMOD/CSPMOD.cpp#L31) · [SDL 视频初始化](https://github.com/libsdl-org/SDL/blob/release-3.2.16/src/video/SDL_video.c#L645-L669)
- Windows 后端在默认路径提交 `SetThreadExecutionState(0x80000002)`，即 `ES_CONTINUOUS | ES_DISPLAY_REQUIRED`。这是持续的显示保持请求，能阻止系统按空闲计时自动熄屏，也可能影响依赖屏幕关闭进入低功耗阶段的 Modern Standby。这个参数不含 `ES_SYSTEM_REQUIRED`。合盖、电源按钮或开始菜单主动触发的睡眠需独立验证。SDL 后端恢复分支使用 `0x80000000` 清除请求。[SDL Windows 后端](https://github.com/libsdl-org/SDL/blob/release-3.2.16/src/video/windows/SDL_windowsvideo.c#L69-L83) · [Windows 执行状态](https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-setthreadexecutionstate) · [Modern Standby 软件行为](https://learn.microsoft.com/en-us/windows-hardware/design/device-experiences/prepare-software-for-modern-standby)

## 2. CSP 中的装载与电源调用链

正常滤镜加载路径中，宿主加载插件 DLL 后，在同一个加载调用内触发插件的 `DLL_PROCESS_ATTACH`。发布包里的 AAload 和高斯模糊加载器是同一份二进制，入口在 RVA `0x1020`，按 `EDX == DLL_PROCESS_ATTACH` 分支引用 `CSPMOD.dll`，在 `0x1030` 调用 `LoadLibraryA`。动态模糊 DLL 同样在进程附加时加载 CSPMOD。宿主随后解析插件的 `TriglavPluginCall`，用选择器 `0x0101` 调用模块初始化。SDL 初始化属于 CSPMOD DLL 附加流程，启动时即可能触发。[高斯模糊 DLL 入口](../../SmoothFilter_GaussBlur/dllmain.cpp#L9) · [动态模糊 DLL 入口](../../SmoothFilter_MotionBlur/dllmain.cpp#L4) · [CSPMOD DLL 入口](../../CSPMOD/dllmain.cpp#L28)

稳定定位特征是从 ASCII `TriglavPluginCall` 的唯一代码交叉引用找到滤镜加载函数，验证前面的加载包装调用到 `LoadLibraryExW/LoadLibraryW`，后面的导出解析调用到 `GetProcAddress`。再确认原生初始化选择器 `0x0101`。5.1.5、5.2.0、5.2.1 的加载函数入口分别为 RVA `0x2D1D1E0`、`0x2DC8150`、`0x2DC7770`。优动漫的同一字符串引用位于 RVA `0x24BDD07`，所属函数入口为 `0x24BDA50`。以下 RVA 是对照样本的证据，定位时使用上述语义特征。

| CSP 与 CSPMOD 发布包 | `OnAttachCSP` → `SDL_Init(0x20)` 调用点 | 视频初始化引用 SDL hint | SDL 调用 Windows 电源 API |
| --- | ---: | ---: | ---: |
| 5.1.5 / 3.0.0 | `0x4D3B9F` | `0x73060D` | `0x73D727` |
| 5.1.5 / 3.0.1 | `0x4D2CFF` | `0x72F85D` | `0x73C977` |
| 5.2.0 / 3.1.0 | `0x4D91DF` | `0x747D5D` | `0x754E77` |
| 5.2.1 / 3.1.1 | `0x4D91DF` | `0x747D6D` | `0x754E87` |

每个 ZIP 内的 `CSPMOD.dll` 都实查了三处指令。由 `OnAttachCSP` 日志交叉引用找到建表成功分支，再验证 `mov ecx, 0x20` 调用导出 `SDL_Init`。视频初始化对 `SDL_VIDEO_ALLOW_SCREENSAVER` 使用默认值 0，并在取值为假时进入禁用分支。Windows 后端由 `SetThreadExecutionState` IAT 引用及同一个函数里的错误字符串定位，四个版本都在状态字节分支选择 `0x80000002` 或 `0x80000000`。因此 5.1.5 发布物也具备同一机制。各包的 AAload / 高斯模糊加载器 SHA-256 相同，均为 `17186fe683f4bf2cb8a79a3df5832d9a82426d4a840982b5be4f8686c9059427`。

[REA 导入证据](CLIPStudioPaint-5.2.x-Sleep-REA.json)记录的是本机 5.2.0 目录内的 AAload 和 CSPMOD。该目录内 CSPMOD 哈希为 `02d5b6d5a13a676a5db2b6e5b3391a2fbece41b2b33b2ebbd274ea2c9e201817`，与 3.1.0 发布 ZIP 内的 `c18a063c3c6cf22950ee92a967b5b2df1ff1b0511581b3522fcca00604aa5a6a` 不同，所以上表使用 ZIP 样本单独反汇编。IDA/LLVM 风格地址减去 PE ImageBase 即表中的 RVA。

## 3. CSP 自身的版本差异

CSP 主程序直接导入 `SetThreadExecutionState`，各版静态链一致。`TellHeartbeat` 回调检查布尔字段 `IdleTimerResetRequested`，值为真且相关对象有效时，经包装函数调用 `SetThreadExecutionState(0x3)`，即 `ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED`。这次调用重置两个空闲计时器。若持续收到该消息，仍可能反复推迟超时。当前没有进程内调用频率的观测，也未验证反馈设备在闲置时是否发出该消息。跨版本特征以两个字符串、布尔检查及 `mov ecx, 3` 后跳 IAT 为准。

| 原版主程序 | 回调入口 | 调用包装器的指令 | 传入 `0x3` 的末端 |
| --- | ---: | ---: | ---: |
| CSP 5.1.5 | `0xEF49D0` | `0xEF4B33` | `0x1B8AEB0` |
| CSP 5.2.0 | `0xF09FF0` | `0xF0A148` | `0x1BAAF90` |
| CSP 5.2.1 | `0xF09FC0` | `0xF0A118` | `0x1BAAFA0` |
| 优动漫 EX 4.0.5 | `0xDCC020` | `0xDCC183` | `0x1B5D420` |

额外核查了安装目录中的常规及延迟 PE 导入和相关 API 字符串。剔除 CSPMOD 装载器和补丁工具等文件后，成功解析 5.1.5 的 278 个、5.2.0 和 5.2.1 各 287 个、CLIP STUDIO 启动器目录 164 个 PE。优动漫解析 147 个，另有 `fbxsdk_20113_1_amd64.dll` 和 `QdLib.dll` 无 MZ 头。

5.2.0 和 5.2.1 开始随附并由主程序普通导入 `agora_rtc_sdk.dll`。两个样本中的该库哈希相同。库中 `CallNtPowerInformation` 动态解析点为 RVA `0xDD73FF`，后续两处调用（`0xDD7454`、`0xDD74C8`）传入 `ProcessorInformation = 11` 及空输入缓冲区，读取 CPU 电源信息。该点不形成睡眠阻止请求。对照范围内未发现 5.2.x 新增持续电源请求的证据。外部驱动、动态组件、RTC 活动及原生消息频率变化仍需运行数据判断。[Microsoft API 参数](https://learn.microsoft.com/en-us/windows/win32/api/powerbase/nf-powerbase-callntpowerinformation) · [CSP 5.2.0/5.2.1 发布说明](https://www.clipstudio.net/en/dl/release_note/latest/)

## 4. 反馈设备的最小复测

静态分析环境的 `powercfg /a` 报告 S3 与 S0 低电量待机都不可用，`powercfg /requests` 需要管理员权限。反馈设备尚无应用电源请求快照。复测时先记录反馈用户实际执行的动作、Windows 熄屏和睡眠超时、AC/电池状态及 CSP/CSPMOD 版本。只有空闲熄屏异常时才需要用下面的 SDL 开关对照来验证显示保持请求的影响。如果走的是电源菜单或合盖，则先按同一动作核对两台设备的结果，并查看系统睡眠记录。

同一电源计划、同一接电状态及同一空闲场景下，按下面顺序对照。每次先退出上一组 CSP，确保由新进程启动。在空闲计时开始前，从管理员终端分别记录 `powercfg /a` 和 `powercfg /requests`，或者把各组 `/requests` 输出写入带组名和时间的文本日志。命令操作结束后再开始空闲计时。

1. 原版 CSP 5.2.x。
2. 相同 CSP 5.2.x 加载 CSPMOD。
3. 相同 CSP 5.2.x 加载 CSPMOD，仅对新进程设置 `SDL_VIDEO_ALLOW_SCREENSAVER=1`。可在单独的 PowerShell 窗口执行以下命令，测试结束后关闭该终端。若 CSP 5.2.x 安装位置不同，以实际路径替换。
4. CSP 5.1.5 加载对应 CSPMOD，核实旧版也确实进入 CSPMOD 初始化。

```powershell
$env:SDL_VIDEO_ALLOW_SCREENSAVER = '1'
& 'C:\Software\CLIP STUDIO 1.5\CLIP STUDIO PAINT\CLIPStudioPaint.exe'
```

若第 2 组独有 CSP 的 `DISPLAY` 请求，且第 3 组请求消失并恢复自动熄屏，便能验证 SDL 路径在该设备上的实际影响。若第 3 组仍无法睡眠，记录原版是否同样复现及 `SYSTEM`、驱动、音频请求。若 `/requests` 没有持续请求、但计时疑似被反复重置，可在后续跟踪原生 `TellHeartbeat` 的次数和间隔。S0 设备可补存 `powercfg /sleepstudy` 报告，区分屏幕关闭和真正进入低功耗阶段。[SDL 环境变量](https://wiki.libsdl.org/SDL3/FAQUsingSDL) · [Powercfg 命令](https://learn.microsoft.com/en-us/windows-hardware/design/device-experiences/powercfg-command-line-options)

## 5. 从初始化入口避免 SDL 默认请求

在 `CSPMOD::OnAttachCSP` 首次调用 `SDL_Init(SDL_INIT_VIDEO)` 前，将 `SDL_HINT_VIDEO_ALLOW_SCREENSAVER` 设为 `"1"`。SDL 3.2.16 读取此值后跳过 `SDL_DisableScreenSaver()`，因此该初始化路径不会发出 `SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED)`，SDL 视频和显示器枚举仍可正常初始化。项目维护者已在当前工作树的初始化调用前加入 `SDL_SetHintWithPriority(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1", SDL_HINT_OVERRIDE)`，使该值优先于环境变量中的同名值。本次只读核对了源码位置。[CSPMOD.cpp](../../CSPMOD/CSPMOD.cpp#L47) · [SDL hint 文档](https://wiki.libsdl.org/SDL3/SDL_HINT_VIDEO_ALLOW_SCREENSAVER) · [SDL hint 优先级](https://wiki.libsdl.org/SDL3/SDL_SetHintWithPriority)

## 6. SDL 视频初始化的 Git 历史

本地 CSPMOD 仓库中，`SDL_Init(SDL_INIT_VIDEO)` 首次见于提交 `b4293fb96c5819a41e6bf0d8631e24098e5fd08e`（「妙妙工具」），作者时间和提交时间均为 2026-04-11 13:33:18 +08:00。改动在当时的 `CSPMOD/CSPMOD.cpp:35`，位于由 `DllMain` 的 `DLL_PROCESS_ATTACH` 调用的 `CSPMOD::OnAttachCSP`，当时在 UI 线程启动和版本检查之前执行。同一提交加入了 `ColWheelWnd` 色轮窗口。

首个工程提交 `c18fbb2629ceb004aeedb2305a6bac83e8baa262`（2025-11-23 22:42:23 +08:00）已经用 SDL3 获取设置路径和语言环境，例如 `SDL_GetPrefPath`、`SDL_GetPreferredLocales`。首个工程提交和引入视频初始化的直接父提交 `cd2599a23daae15f57154c175173b7fec477b73a` 均无此视频初始化调用。公共仓库由现有引用和 reflog 搜索 `SDL_Init` 与 `SDL_INIT_VIDEO`，再用对应快照与父提交差异核对。私有仓库现有引用也未命中更早的初始化调用。
