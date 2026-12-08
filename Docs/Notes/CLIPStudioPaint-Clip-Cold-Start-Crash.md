# 双击 `.clip` 冷启动崩溃

2026-12-07，CSP 5.2.1 的七份现场转储确认，崩溃发生在 CSPMOD 枚举自定义调整图层子菜单时。CSPMOD 将宿主当前的键盘分派器当成主应用内嵌的分派器，从固定偏移读取画布控制器。在启动打开作品的路径中，这个假设失效，读出的数据被当成共享引用使用。故障发生前，主窗口句柄已经可用。

## 现场证据

- `C:\Users\10737\AppData\Local\CrashDumps` 有当天七份转储，与 WER 报告按 PID 对应。七份转储里的进程命令行均含 `.clip` 参数。WER 时间为北京时间，集中在 17:21:29 至 17:34:45。宿主文件版本为 5.2.1.0，PE 时间戳为 `6B0FC145`，SHA-256 为 `7BC7853A7D059CF523DB43DAFBF533DB8B2C8904F79EEC1A4096093A3552DAB7`。
- 七份转储加载的 `CSPMOD.dll` 时间戳均为 `6B13FE53`。安装 DLL 与 Release 构建产物的 SHA-256 均为 `9CB6D4E851465F9FC7A14FAD407E7A42C11D9C8CD7D8CEABBF55532721F37766`。匹配的私有 PDB GUID 为 `D2EABBEC-37CD-4B37-B695-9CFBC565418C`，Age 为 `20`。
- 七份转储都经过 `CustomAdjustmentLayer::ReadSubmenu+0x4C6 → HasLayerForCreation`。宿主在 `CLIPStudioPaint+0x1A70032` 发起子菜单查询，返回点是 `+0x1A70037`。它会递归枚举子菜单，因此可以在用户打开任何菜单之前经过这段代码。[七份异常和调用栈](../../out/clip-startup-crash/crash-stacks.txt) · [启动参数核对](../../out/clip-startup-crash/dump-controller-fields.txt)

| 样本 PID | `0xC0000005` 故障指令 | 现场数据 |
| --- | --- | --- |
| 28820、28232、27420、17872、23184、10560 | `CLIPStudioPaint.exe+0x2AFDC4E` | CSPMOD 对控制器加引用成功后调用 `GetLayer`。原生代码从 `controller+0x100` 取到宿主映像中的地址，继续以共享对象布局读取。五份转储的伪控制块值为 `0x4464436342624161`，另一份为 `0x480974D285482824`。两者均无法作为引用计数地址。 |
| 5840 | `CSPMOD.dll+0x4FF7F0` | `HasLayerForCreation` 内联的 `Retain` 当场失败。栈里被当作控制器对象和引用计数控制块的两个地址均落在 `windows_storage.dll` 映像中，计数写入触发访问冲突。 |

在宿主故障的六例里，`CustomAdjustment_GetLayer` 从 `controller+0x100` 取得对象后，在 `0x2A82BFD` 调用 `0x2AFDC30`。这个函数顺序读取对象的 `+0xA0/+0xA8`，并对第二项所指控制块的 `+8` 执行 `lock inc`。转储的调用栈、异常寄存器和磁盘反汇编相符。[栈上的共享引用副本](../../out/clip-startup-crash/dump-stack-pair.txt)

## 指针来源与跨版本核对

故障版的 `GetController` 读出 `CustomAdjustment_ControllerRoot` 指向的分派器，把 `分派器 + 0x1D0` 解释成 `SharedInfo`。主应用 `URApplication` 内嵌的分派器位于应用对象 `+0x148`，因此仅在根恰好指向该内嵌对象时，`+0x1D0` 才对应应用的 `+0x318/+0x320`。`IsPtrValid` 检查的是页状态、可读权限和范围，可读的其他对象或只读映像也能通过。六例里 CSPMOD 对第一层引用计数的写入成功，说明单加控制块可写检查仍会漏掉这组故障。 [主应用布局证据](CLIPStudioPaint-5.2.0-Adaptation.md)

四个安装样本都通过同一语义核对。由地址表找到选层函数，跟随 `controller+0x100` 的非空分支，核对两个共享字段和原子引用计数。反查全局根的写入，构造分支从同一函数的虚表取得 `Planeswalker::PWKeyboardDispatcher` RTTI。它把旧节点保存到新节点 `+0x18`，并把新节点写到旧节点 `+0x20` 后更新全局根。5.2.1 的移除路径还会把前一节点恢复为根。这是可切换的活动分派器链首。 [生产地址定位](../../CSPMOD/CustomAdjustmentLayerLocator.cpp#L371)

| 宿主 | 活动分派器全局根 | 分派器构造中的根写入 | 选层调用入口 | 嵌套共享引用计数 |
| --- | --- | --- | --- | --- |
| CSP 5.2.1 | `5F82A30` | `1AAC639` | `2A82BC0` | `2AFDC4E`，`lock inc` |
| CSP 5.2.0 | `5F83C70` | `1AAC629` | `2A835A0` | `2AFE62E`，`lock inc` |
| CSP 5.1.5 | `556AE00` | `1A8959B` | `29DE210` | `2B0232F`，`lock xadd` |
| 优动漫 EX 4.0.5 | `4CDB800` | `1A4206B` | `21D7B70` | `22DB9FF`，`lock xadd` |

故障版的 `LayerObject` 也从同一个全局根按 `+0x1D0` 读共享控制器。七份转储都来自调整图层菜单路径。小型转储保留了已读到栈上的引用和异常寄存器，缺少活动分派器的堆内存，具体切到了哪一种分派器实例仍待运行时观测。优动漫及旧版 CSP 做了静态交叉核对。

## 修复和验证

自定义调整图层与 `LayerObject` 共用 `GetCanvasController`。读取限制在宿主主窗口线程。从活动分派器沿 `+0x18` 前驱回溯，同时核对前驱 `+0x20` 回链。只有内嵌分派器及其外层 `URApplication` 的虚表均匹配时，才从应用的 `+0x318/+0x320` 取控制器。空链、断链、无控制器或引用计数所在内存无法写入时返回空。调整图层子菜单、命令栏状态和命令执行均走此读取。地址表私有版更新到 schema 57，公开版更新到 58。控制器定位缺失时仍安装自定义调整图层工厂，已有作品保留原有的加载支持。 [控制器读取](../../CSPMOD/LayerObject.cpp#L161) · [定位代码](../../Common/AddressGenerator/AddressGenerator_LayerObject.cpp#L78)

生产定位器在 CSP 4.2.0、4.2.2、5.0.0、5.1.5、5.2.0、5.2.1 和优动漫 EX 4.0.5 的 PE 上均输出相同意义的三个点位。离线脚本通过 PE RTTI 独立校验两个虚表的完整类型，另确认定制的 5.2.1 `_Patched.exe` 获得相同点位。分别破坏内嵌成员偏移、控制器字段、前驱字段和全局链首写入目标后，定位器拒绝输出控制器点位，调整图层工厂与图层函数仍可独立定位。执行生产读取代码的十二项模拟覆盖真实应用在链首、临时分派器在链首、断链、环链、不可读节点、空文档、只读计数和非宿主线程。 [七版定位与拒绝用例](../../out/clip-startup-crash/repair-locator-versions.txt) · [控制器读取回归](../../out/clip-startup-crash/repair-runtime.txt)

私有版和公开版 Release x64 均构建成功。私有验证版已安装到本机 CSP 5.2.1，安装与构建产物 SHA-256 均为 `AC2149DC0A790AB552FA877E9B0D41705D19EF46AAC1F8B1C7516DF8F6F6F3A7`。原版 DLL 已按原始哈希备份。 [私有版构建日志](../../out/clip-startup-crash/repair-release.log) · [公开版构建日志](../../out/clip-startup-crash/repair-public-release.log) · [原版 DLL](../../out/clip-startup-crash/CSPMOD-5.2.1-before-cold-start-fix.dll)

2026-12-07，用户确认 CSP 5.2.1 双击 `.clip` 冷启动闪退问题已修复。

日后回归可用同一份 `.clip` 对照冷启动与先启动再打开。每次冷启动前退出 CSP，双击作品并确认画布显示。首次启动重建地址表时，`CSPAddrTable.build.log` 应出现 `Canvas controller: verified URApplication and the keyboard dispatcher chain.`。若有闪退，按时间核对 `C:\Users\10737\AppData\Local\CrashDumps` 的新增转储。调整图层功能可在文档载入后核对子菜单、命令栏按钮和新建命令，并在关闭文档后核对命令状态。
