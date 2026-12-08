# CSP 5.2.0 菜单与滤镜加载

2026-12-03。REA 对当前安装的 `CLIPStudioPaint.exe` 读取到的 SHA-256 为 `4363ae9de259378fd1618da93ac90a7da4fcdbf6867b2dc52ded73c321ca33c0`。以下宿主地址均为 RVA。

## 画布移动时 CSPMOD 菜单消失

- 原来用 `ui::Menu(nullptr)` 创建无父窗口的 Duilib 弹窗，显示后才通过 `GWLP_HWNDPARENT` 关联宿主。Duilib 的 `Menu::OnKillFocusMsg` 会在焦点交给菜单窗口组以外的窗口时关闭整组菜单。这个关闭路径与报告的现象相符。静态排查没有采集到鼠标进入画布时具体由哪条宿主消息触发了焦点变化。
- 现由 CSP 主窗口所在的线程调用 `TrackPopupMenuEx` 跟踪 Win32 菜单，动作在菜单关闭后执行。「帮助 → 流畅调色」「帮助 → 初步了解」和命令栏均先投递同一个任务，等当前输入分派结束再打开。入口仍使用 [适配笔记](CLIPStudioPaint-5.2.0-Adaptation.md) 中通过教程与帮助令牌、命令目录和共享引用 ABI 验证的定位链。
- 菜单使用现有中、英、日文资源。应用后期组在功能不可用时显示为禁用。私有版视觉色轮要求有有效试用或付费授权且宿主支持，激活项在未付费时显示。公开版不生成这两项。执行动作前再次读取同样的可见性与可用状态。
- 公开和私有配置的模拟验证通过，覆盖任务的延后执行、点击时坐标、禁用、授权显隐、菜单内状态变化、重入、取消和宿主线程校验。两种 Release x64 配置均构建成功。私有版部署至 5.2.0，构建产物和安装版 SHA-256 均为 `02F8709E7DC10DC4717FA23568EE0E9B2D049C589AF42F8B6AB2A76EEBC3700F`。首次链接遇到 LNK1101，移开旧构建 PDB 后通过。链接仍报告第三方 PDB 和 CRT 库警告。

[模拟日志](../../out/csp520-address-audit/menu-focus/verification.log) · [私有版构建日志](../../out/csp520-address-audit/menu-focus/release-retry.log) · [公开版构建日志](../../out/csp520-address-audit/menu-focus/public-build.log) · [部署记录](../../out/csp520-address-audit/menu-focus/install.log) · [宿主实操记录表](../../out/csp520-address-audit/menu-focus/host-verification.txt)

### 恢复 Duilib 菜单

用户实测上一版在深色界面显示为白色。新版恢复 Duilib 菜单和 `HelperMenu.xml` 的面板、文字、悬停与禁用配色，并保留延后打开的三处入口。Duilib 在窗口创建后通过 `ResizeMenu` 显示并激活弹窗。原实现显示后才设置 `GWLP_HWNDPARENT`，这次将宿主归属提前到窗口初始化。弹窗获得前台焦点时捕获同线程的鼠标输入，菜单外按键关闭菜单。其他应用获取焦点时仍走 Duilib 的关闭路径。 [Microsoft 对窗口归属的说明](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-setwindowlongptrw) · [鼠标捕获的适用范围](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-setcapture)

公开和私有配置的模拟测试通过，覆盖显示前关联宿主、捕获和菜单外单击、动作禁用、授权显隐。私有版 Release x64 已部署到 5.2.0，两处 DLL 的 SHA-256 同为 `944250AA5857200FBE7E44F3342C05D0BEF51638C6837EA314E55682D278895B`。宿主内需复测深浅主题以及从菜单划过画布后移回、外部单击和 Esc。若画布移入仍触发关闭，则改为「帮助 → 流畅调色」的 CSP 原生子菜单。

[模拟日志](../../out/csp520-address-audit/menu-duilib/verification.log) · [构建日志](../../out/csp520-address-audit/menu-duilib/release-build.log) · [部署记录](../../out/csp520-address-audit/menu-duilib/install.log)

#### 悬浮高亮

Duilib 的 `Window::OnMouseMoveMsg` 仅在 `!IsCaptured()` 时调用悬浮命中检测。CSPMOD 菜单打开期间持有鼠标捕获，先前因此跳过了悬浮高亮。菜单现在在捕获期间用 Duilib 的命中检测更新普通项和悬浮项的状态，保留按下态、禁用态和 XML 的原有配色。两种配置的模拟测试通过，覆盖移入、换行、移出、禁用项及按下时移动。私有版 Release x64 已部署，SHA-256 为 `111DA7D58166B5FDF3BA33B8893D28C383A539718EC6073CDBD47D4D9C8F0587`。实际宿主需复测逐项悬浮和划过画布后移回。

[模拟日志](../../out/csp520-address-audit/menu-hover/verification.log) · [构建日志](../../out/csp520-address-audit/menu-hover/release-build.log) · [部署记录](../../out/csp520-address-audit/menu-hover/install.log)

#### 命令栏「流畅调色」按钮置灰

- CSP 5.2.0 在 `1E4250C` 调用 `19F2EE0`，读取命令事件结果的 `+0x14`，通过回调 `1E418B0` 写入按钮的 `+0x2C0`。鼠标处理在 `1E41EA7` 检查这一字段，零值退出点击分支。旧定位找到的 `19F2DF0` 读取 `+0x18`，写入控制选中外观的 `+0x2C4`。
- 定位器现在核对命令令牌查询、事件命令 ID 写入函数、`+0x14` 的读取函数和消费返回值的按钮可用性回调。命令分派安装成功时，独立的 `cspmodhelpermenu` 在命令栏查询中报告可用，不依赖当前画布或授权。其他调用者仍使用各自的原生查询。地址表 schema 为私有版 53、公开版 54。
- 离线验证覆盖 CSP 4.2.0、4.2.2、5.0.0、5.1.5、5.2.0 和优动漫 EX 4.0.5。旧样本的查询地址保持原值。修改 5.2.0 内存样本的结果字段或可用性回调两次均让定位器拒绝该组，菜单分派仍能定位。模拟测试覆盖无画布、分派不可用、其他命令和调整图层分支。私有版 Release x64 已部署，SHA-256 为 `AC4FDA84173A3AA00A6173D9F2C5C0BB9C04AB97A7A571DD3F495937D72747AE`。宿主内需重启后核对已有按钮能显示为可用并打开菜单，再打开画布重复确认。

[六版定位和负向验证](../../out/csp520-address-audit/helper-toolbar/locator-verification.log) · [分派模拟](../../out/csp520-address-audit/helper-toolbar/verify-runtime.log) · [构建日志](../../out/csp520-address-audit/helper-toolbar/release-build.log) · [部署记录](../../out/csp520-address-audit/helper-toolbar/install.log)

#### 2026-12-05 帮助菜单转发

- 用户在 CSP 5.2.1 确认转发后菜单可以正常打开。旧路径在发送入口直接投递插件弹窗，原生帮助菜单仍然活动。两次异常采样均确认插件弹窗的 Win32 owner 为 CSP 主窗口，随后宿主通过 `SetActiveWindow` 恢复主窗口，插件弹窗收到 `WM_KILLFOCUS` 后关闭。延时一秒仍能复现，提前手动关闭原生帮助菜单后弹窗能停留。
- `SendMenuCommand()` 把「帮助 → 流畅调色」的执行命令换成 `helptutorial` 并交回原生发送函数，保留发送对象和模式。CSP 将该令牌显示为「初步了解」，优动漫显示为「遇到问题」。原生教程入口仍通过 Duilib 的 `PostTask` 打开 CSPMOD 菜单。最终版本已移除诊断记录、占位项和固定延时。
- 离线复扫确认三版都由同一个命令查询入口解析 `helptutorial`，执行分支比较命令 ID 后同步调用教程入口。CSP 5.2.0 的原生发送函数和教程入口分别为 `0x19F7B80`、`0x3D66D0`，CSP 5.2.1 为 `0x19F7B90`、`0x3D66A0`，优动漫 EX 4.0.5 为 `0x19BD400`、`0x3857D0`。优动漫的令牌和调用点分别为 `0x4B4C4F0`、`0x301B2F`。地址均为 RVA，跨版本以令牌查询及原生教程调用验证。
- 普通 Release x64 已部署到 CSP 5.2.0、CSP 5.2.1 和优动漫 EX 4.0.5。产物和三处安装文件的 SHA-256 均为 `02D5B6D5A13A676A5DB2B6E5B3391A2FBECE41B2B33B2EBBD274EA2C9E201817`。优动漫已完成离线点位验证，菜单实操待验证。

## SmoothFilter DLL 加载与菜单注册

- 安装目录中 `AAload.dll` 和 `SmoothFilter_GaussBlur.dll` 的 SHA-256 同为 `17186FE683F4BF2CB8A79A3DF5832D9A82426D4A840982B5BE4F8686C9059427`。它们是同一构建，导出相同的滤镜入口并报告相同的模块 ID。高斯和移动模糊两份源码均已在 `DLL_PROCESS_ATTACH` 加载 `CSPMOD.dll`，因此只要 CSP 实际映射了任一模块，它就具备启动 CSPMOD 的路径。
- 从 `TriglavPluginCall` 导出名的代码引用定位加载函数 `2DC8150`。函数先加载模块，再在 `2DC85E4` 调用 SDK 模块初始化选择器 `0x101`。安装目录的扫描函数 `2DC7120` 在此后核对内部的内置模块分类，再检查 SDK 模块 ID 是否为空或重复。另一条扫描函数 `2DC7BD0` 也使用同一顺序。分类使用单独的宿主元数据。SDK 的模块初始化记录只公开主机版本读取、模块 ID 和模块类型设置。
- 启动函数 `311EE0` 分开调用两种扫描。安装目录通过资源 ID `F0546` 取得 `.:PlugIn:PAINT`，扫描 `.dll`。自定义插件扫描用另外两组目录资源，将 `cpm` 扩展名交给两条扫描路径。其中 `2DC6450 → 2DC7690` 核对初始化结果及模块 ID 并去重，随后把列表交给另一个注册入口。SDK 随附的 HSV 项目也产生 `.cpm`。这条自定义插件扫描覆盖的目录与当前安装位置不同，单独改文件后缀无法接入。
- 跨版本辨识应从导出名引用定位模块加载和初始化，再沿其调用者核对分类、非空 ID 和去重的顺序。旧定位把周边栈槽、寄存器及条件跳转编码绑在一起。离线旧表在 CSP 4.2.0、4.2.2、5.0.0、5.1.5 均各命中 2 处，在 CSP 5.2.0 和优动漫 EX 4.0.5 均为 0 处。5.2.0 安装日志重复了 `Plugin Unlock Address Not Found!`，同轮窗口到画布坐标转换已找到。
- 加载顺序上，DLL 代码和 SDK 初始化确实早于菜单注册。因此滤镜有机会在同一轮启动 CSPMOD。若以后改用 SDK 回调启动，可以在 `LoadLibrary` 返回后显式调用 CSPMOD 的一次性初始化，使滤镜和 CSPMOD 的主体初始化都避开加载器锁。启动位置本身不改变内置目录的分类。当前两份滤镜在 SDK 模块初始化入口报告状态，功能检查窗口的这一标记只能证明进过回调。[Microsoft 的 DLL 加载指南](https://learn.microsoft.com/en-us/windows/win32/dlls/dynamic-link-library-best-practices)
- 后续运行验证可区分模块初始化、滤镜初始化和最终出菜单三个阶段。滤镜初始化选择器 `0x0201` 在 `2DD0AE4` 分派。原生元数据读取和滤镜运行都会调用这一分派，所以收到此回调仍需核对实际菜单条目。

保留现有目录的另一种设计是沿用 CSPMOD 的宿主菜单命令注册，由 CSPMOD 自己调度两个滤镜。现有模糊滤镜依赖 Triglav 提供图层数据、属性和预览服务，这条设计还需实现并验证对应的宿主调用。本轮未找到在原目录通过 SDK 完成注册的入口，滤镜 DLL 和 AALoad 保留在原路径。CELSYS 公开的 [滤镜插件 SDK](https://www.clipstudio.net/ja/sdk/) 面向 PAINT EX。

### 2026-12-04 官方 DLL 字节对照

取本机 5.1.5 与 5.2.0 安装目录中同名 DLL 的交集。两边文件名集合相同，共 40 项。排除项目的 `AAload.dll` 和两份 `SmoothFilter_*.dll` 后，37 份随宿主分发的模块的整文件 SHA-256 与 `.text` 节哈希均发生变化。三份 CSPMOD 相关模块逐字节相同。抽样从排序后的 37 个文件名固定种子 520 随机取六项，再用文件大小完全相同的 Mosaic 补作对照。下表大小单位为字节。

| DLL | 5.1.5 大小 | 5.2.0 大小 | SHA-256 前 12 位，从旧到新 |
| --- | ---: | ---: | --- |
| `Dust.dll` | 156568 | 156056 | `687e2d2a8616 → cb687c95c68c` |
| `ExportPSD.dll` | 869784 | 879000 | `c66c85b36335 → 1097fe764457` |
| `Smoothing.dll` | 168344 | 166808 | `a3e42a209d0a → d532bebf3363` |
| `UnSharpMask.dll` | 168856 | 161176 | `644d60e259dd → dbfa47690fbb` |
| `ImportPDFX.dll` | 3414936 | 13652376 | `ac1d3d96bac9 → ea0d33d042ff` |
| `TPPAddNoise.dll` | 565656 | 556952 | `f6f332dd402e → b39fb16a0a50` |
| `Mosaic.dll` | 151960 | 151960 | `4c4fd3de2857 → a54fbe198f57` |

上述对照文件的两版签名均由 Windows 报告为 `Valid`，签名者为 CELSYS。两版 SmoothFilter 均为 `NotSigned`。REA 对照两版 Mosaic 的 PE 证书表均为 13720 字节，证书表载荷哈希不同。REA 证书解析证据 ID 分别为 5.1.5 的 `ev_624bec1244e775e0a993eea08b41af54eb84311a2b8bb229c83a79237dcd3d4a`、5.2.0 的 `ev_2b0e1347e133a25f81d1e6775332d1e381884581dac18c00bcc67eb54fbfa192` 和 5.2.0 自定义高斯的 `ev_e67c39fa8a4919ec2deb6f3a00871cd461179483380a98de64aba281e8e5f606`。证书状态来自 Windows 独立签名检查。

[抽样日志](../../out/csp520-address-audit/plugin-admission/compare-files.log) · [各版本文件和节哈希](../../out/csp520-address-audit/plugin-admission/plugin-files.json) · [Windows 签名检查](../../out/csp520-address-audit/plugin-admission/authenticode.csv)

### 2026-12-04 内置 DLL 条件与同目录接入

- 两版宿主都在成功完成 `TriglavPluginCall` 的模块初始化后，检查内置模块身份，再检查 SDK 模块 ID 为空或重复的情况。两版官方 GaussBlur 与 5.2.0 的官方 MotionBlur 通过初始化记录中额外的私有回调提供该身份。回调验证运行时数据一致性，把通过校验的身份写入初始化结果。已追踪链路独立于文件的 Authenticode 签名，也未发现密码学签名验证。公开 SDK 暴露的三个初始化接口足以提交版本、ID 和类型信息，其中没有提交内置身份的接口。
- 因此旧扫描特征失配与内置分类机制是两件事。两版用了同样的身份规则，重做旧特征仍然只会定位到分类附近。单独签名、提前加载 CSPMOD、保留 Windows 导出名，均无法让公开 SDK DLL 走完该目录的内置模块注册。没有在公开资料或已核对的两版二进制里找到把这个目录作为公开 SDK 模块来源的接口。 [身份来源对照](../../out/csp520-address-audit/plugin-admission/official-identity-flow.md) · [CELSYS SDK](https://www.clipstudio.net/ja/sdk/)
- 同目录适配点是 CSPMOD 的命令注册和菜单分派。可以复用 `ReadSubmenu`、`SendMenuCommand` 和 `DispatchCommandBinding`，用宿主的 `filterparent` 令牌定位「滤镜」，添加由 CSPMOD 自己调度的命令。六个样本都用相同的命令令牌注册形态，且通过与帮助菜单共用的查询函数读取 `filterparent`。5.2.0 的令牌数据为 `5E4AC68`，命令目录引用为 `FA1299`，现有子菜单读取为 `1A998D0`。这些是菜单接入点，和 DLL 身份检查属于独立调用链。 [六版令牌与引用](../../out/csp520-address-audit/plugin-admission/filter-menu-tokens.log)
- 对项目自己的两个模糊模块，可在原目录保留 DLL，为已明确接入的模块增加 CSPMOD 接口，复用现有 GPU 算法。两份滤镜的入口目前依赖 Triglav 的离屏像素和属性服务，执行侧还需接通选区、预览、确认、取消和撤销。私有的 `SetUpPluginInfo` 仅转发 ReplaceColor 的 Triglav 回调，不提供上述服务。任意现成的 SDK 插件则需要更完整的兼容宿主。上述为设计调查，尚未实现或在宿主运行。
