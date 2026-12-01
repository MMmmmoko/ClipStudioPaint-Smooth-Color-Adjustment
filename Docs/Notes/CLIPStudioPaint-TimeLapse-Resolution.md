# 缩时摄影记录尺寸与 MP4 编码等级

调查日期 2026-11-27。对照 CLIP STUDIO PAINT 5.1.5.0 与优动漫 PAINT EX 4.0.5.0 的 Windows x64 主程序。静态检查使用磁盘原始代码，无界面编码实验使用本机 Windows Media Foundation 和合成帧。

## 结论

- 记录端使用独立的 `.clip` 缩时摄影数据，包括 V1、V2、WebP 编码路径。H.264 的 `MaxFS` 不限制记录。两版 WebP 记录分支都按传入离屏图像的尺寸处理图像，已追踪的代码没有 `1280` 或 `36,864` 宏块的记录上限。尚未用大画布 `.clip` 样本覆盖两种记录模式和所有源图生成分支，记录阶段的绝对最大尺寸和全画布原生细节保留情况待测。
- 导出端使用 Windows Media Foundation Sink Writer。两版设置的是 H.264 Main Profile（77），输出类型没有显式指定 Level。当前机器上，给同类 Sink Writer 的 H.264 **输出**媒体类型新增 `MF_MT_MPEG2_LEVEL=60` 或 `62`，可把超出 Level 5.x 尺寸边界的 I420 帧写成正常 MP4。`7680×4320 @ 30 fps` 由 Windows 自带的 `mfh264enc.dll` 完成编码。CSP 内注入该参数后的端到端导出待验证。

## 版本与定位

| 主程序 | SHA-256 |
| --- | --- |
| `C:\Software\CLIP STUDIO 1.5\CLIP STUDIO PAINT\CLIPStudioPaint.exe` | `6e17cfe61ce6af1151b1d97747856c0447eac4d78435df76266db9583c75b02e` |
| `C:\Software\UDMPaintEX4\UDMPaint\UDMPaintEX.exe` | `a7add7fcaa5fd51387974a0de882b699586224e8141c961354dbfce1fe87f9a9` |

表内位置均为 RVA。两个 PE 的首选映像基址均为 `0x140000000`。REA 验证了 CSP PE 的身份，反编译提供程序未配置（`ev_10d6a876c282deb4778bf3c1776310aa49f5baf6e98268f69bead10b218b1e3e`）。以下调用和数据由 `llvm-objdump`、PE 节内 GUID 搜索、RIP 相对引用和 MSVC RTTI 复核。可用 `llvm-objdump -d --start-address=<基址+RVA> --stop-address=<结束VA> <exe>` 重查。[REA 原始记录](TimeLapseEvidence/REA-Evidence.json)。

| 特征 | CSP 5.1.5 | UDM 4.0.5 |
| --- | --- | --- |
| CSPMOD 当前 `TimeLapseExport_Func`，读取对象 `+0xA0` 的视频尺寸并写入 `timelapseexport` 配置 | `010C88C0` | `00F7F6F0` |
| 缩时摄影按比例适配矩形并处理偶数尺寸的函数 | `03693260` | `02EFF1D0` |
| 引用 `messagetimelapseminvideosize` 的 UI 回调，检查边长 `0x80` | `010C74B0` | `00F7E2E0` |
| 记录路径创建内部编码器的 `Make` 分派，分别调用 V1/V2/WebP 工厂 | `036939A0` | `02EFF990` |
| V1 / V2 / WebP 工厂 | `036A62E0` / `036A8A90` / `036AA2B0` | `02F13900` / `02F16140` / `02F178D0` |
| WebP 记录差分处理，调用相同的两组离屏图像宽高 getter 并逐一比较 | `036AA6A0` | `02F17CC0` |
| 缩时摄影调用视频写入封装的指令 | `010D77F0 → 029907A0` | `00F8D89B → 02B62C00` |
| H.264 视频流初始化函数 | `029A14D0` | `02B73DC0` |
| 动态查找 `MFCreateSinkWriterFromURL` 的封装 | `029A30C0` | `02B6D1A0` |
| 设置 `MF_MT_MPEG2_PROFILE=77` 的 GUID 引用 | `029A18AB` | `02B74189` |
| 对 H.264 输出类型写入 `MF_MT_FRAME_SIZE` 的调用 | `029A1940` | `02B74221` |
| `IMFSinkWriter::AddStream` / `SetInputMediaType` 调用 | `029A19C1` / `029A19E0` | `02B742A2` / `02B742C1` |

### 记录数据与画面尺寸

- 两个 PE 都含 `TimeLapseRecord`、`TimeLapseBlob`、`TimeLapseCodec` 和 `PWCanvasModelTimeLapseRecorder`。CSP `02C0A270`、`02C0A860` 和 UDM `022EAD60`、`022EB350` 均创建 `PWTimeLapseEncoder`，由同一套 `PWTimeLapseEncoderV1/V2/WebP` RTTI 和工厂形态定位。V2 路径还有 `TimeLapseCodecV2SparseMatrix` RTTI。
- WebP 路径处理当前及前一张图像，比较输入图像自身的宽高。CSP 的两个 getter 分别读取 `+0x60` 和 `+0x64`，调用对为 `036AA6F3/036AA6FD` 和 `036AA70E/036AA718`。UDM 对应调用为 `02F17D0F/02F17D19` 和 `02F17D2A/02F17D34`。这些比较用于判断能否与前一帧作差。邻近 `cmp ..., 0x1000` 的操作数是 16 字节元素的容器分配字节数，不能据此认定 4096 像素上限。
- 原生导出对话框给的 `1280/1080/720` 属于导出设置。现有 `TimeLapseExport.cpp` 修改尺寸和时长再调用原函数。导出层存在最小尺寸检查及按比例适配，两者与 `.clip` 记录尺寸、H.264 的宏块约束各自独立。参考 [CELSYS 缩时摄影手册](https://help.clip-studio.com/en-us/manual_en/210_file/Timelapse.htm)。

### V1 和 V2 的负载

`V1`、`V2`、`WEBP` 是 `TimeLapseCodec` 工厂识别的内部格式名。两版字符串表和工厂均可复核。下面的图像压缩方式是对内部记录负载的观察，外层帧记录仍由 CSP 自己组织。

| 格式 | 已追踪的记录写入方式 | CSP 5.1.5 RVA | UDM 4.0.5 RVA |
| --- | --- | --- | --- |
| `V1` | 按内部类型值分派。`0x45433032` 使用离屏图像序列化，`0x45433033` 选择 PNG，`0x45433034` 选择 JPEG。 | `036A6720` 分派，`036A6938` 引用 `png`，`036A681F` 引用 `jpg` | `02F13D50` 分派，`02F13F68` 引用 `png`，`02F13E4F` 引用 `jpg` |
| `V2` | `TimeLapseCodecV2SparseMatrix` 组织稀疏图像变化。已追踪的图像块写入路径做颜色通道差值变换，调用图像编码器写 PNG 负载。 | `036B4761` 起做通道差值，`036B44F1` 引用 `png`，`036B454E` 调用图像写入 | `02F226B1` 起做通道差值，`02F22131` 引用 `png`，`02F2218E` 调用图像写入 |

跨版本先找 `V1\0\0V2\0\0WEBP\0`，两版位置为 `046562D0` 和 `03F1B76C`。V1 的分派基值为 `0x45433032`，两个图像分支分别引用 `png`、`jpg`。V2 通道差值指令 `45 0F B6 47 01 41 0F B6 0F 41 0F B6 57 02 41 2B C8 41 2B D0` 在两版 `.text` 均唯一命中，可结合 `TimeLapseCodecV2SparseMatrix` RTTI 和 PNG 写入调用核对。此处核实了写入路径，尚未逐字段解析 V1/V2 样本或比较还原像素。

### 导出媒体类型与跨版本定位

- 两版都解析 `MFCreateSinkWriterFromURL`，以 `.mp4` 创建 Sink Writer，设置 `MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS=1` 和 `MF_SINK_WRITER_DISABLE_THROTTLING=1`。使用 I420 输入与 H.264 输出。`MF_MT_FRAME_SIZE` 的 `UINT64` 由实际宽和高分别移入高、低 32 位。
- 跨版本可用 `.mp4` 和 `MFCreateSinkWriterFromURL` 字符串定位封装。调用方应同时引用 I420 / H264 subtype、`MF_MT_FRAME_SIZE`（`1652c33d-d6b2-4012-b834-72030849a37d`）和 `MF_MT_MPEG2_PROFILE`（`ad76a80b-2d5c-4e0b-b375-64e520137036`），随后通过 vtable `+0x18/+0x20` 添加流、设置输入类型。Profile 引用点上游是 `mov r8d, 0x4d`，下游经 `IMFAttributes::SetUINT32`（vtable `+0xA8`）写属性。这些 GUID、参数和调用顺序在两目标一致。当前两版 `.text` 各唯一命中 `FF 90 C0 00 00 00 48 8B 4C 24 30 48 8B 01 41 B8 4D 00 00 00 48 8D 15 ?? ?? ?? ?? FF 90 A8 00 00 00`，RVA 分别为 `029A1897` 与 `02B74175`。校验 RIP 相对地址中的 Profile GUID 可确认命中含义。
- 两版本主程序的非资源 PE 节均未命中 `MF_MT_MPEG2_LEVEL` GUID（`96f66574-11c5-4015-8666-bff516436da7`），两处 H.264 类型构造也未见写入该属性。若以后做 CSPMOD 验证，参数应在 H.264 输出类型构造完成后、`AddStream` 前新增。输入类型仍是 I420。SDK `codecapi.h` 给出的 6.0、6.1、6.2 数值分别为 `60`、`61`、`62`。参考 [Media Foundation H.264 编码器参数](https://learn.microsoft.com/en-us/windows/win32/medfound/h-264-video-encoder) 和 [eAVEncH264VLevel](https://learn.microsoft.com/windows/win32/api/codecapi/ne-codecapi-eavench264vlevel)。

### 无界面验证

本机 Windows 11 build 26200，`mfreadwrite.dll` 和 `mfh264enc.dll` 均为 `10.0.26100.9818`。使用 H.264 Main、30 fps、16 Mbps、I420、方形像素，成功项提交两帧并 `Finalize`。读取 MP4 的 `avc1` 宽高、`stsz` 样本数和 `avcC` 内 SPS 的 `level_idc` 及裁剪后的可见尺寸。下表为打开硬件转换选项的结果，关闭选项也复现相同的成功和失败边界。

| 尺寸 | 宏块/帧 | 省略 Level | 显式 52 | 显式 60 / 62 |
| --- | ---: | --- | --- | --- |
| 3072×3072 | 36,864 | 成功，SPS Level 5.2 | 成功 | 均成功 |
| 3074×3072 | 37,056 | `SetInputMediaType` 返回 `0xC00D36B4` | 同左 | 均成功，NVIDIA `nvEncMFTH264x.dll` |
| 7680×4320 | 129,600 | `SetInputMediaType` 返回 `0xC00D36B4` | 同左 | 均成功，系统 `mfh264enc.dll` |

Sink Writer 省略 Level 时的协商结果与直接实例化微软软件编码器的结果有区别。后者在相同的超限尺寸可自动生成 SPS Level 6.0。编码器选择和自动定级结果取决于调用路径和系统环境。错误码 `0xC00D36B4` 为 `MF_E_INVALIDMEDIATYPE`。复现脚本和原始结果见 [MediaFoundation-Probe.py](TimeLapseEvidence/MediaFoundation-Probe.py) 和 [MediaFoundation-Probe.txt](TimeLapseEvidence/MediaFoundation-Probe.txt)。

逐行帧的宏块数为 `ceil(W/16) × ceil(H/16)`。Level 5.1 与 5.2 同为 `36,864`，单凭尺寸拐点无法区分两者。6.0、6.1、6.2 同为 `139,264`。三者的宏块处理速率上限分别为 `4,177,920`、`8,355,840`、`16,711,680` 宏块/秒，选择时也要考虑帧率、宽高和码率。参考 [ITU-T H.264 Annex A 表 A-1](https://www.itu.int/rec/dologin_pub.asp?id=T-REC-H.264-202408-I%21%21PDF-E&lang=e&type=items)。

### 仍需在应用内取证的项目

如需验证实际记录的分辨率，由人类在每个版本分别新建大画布（例如 7680×4320），以两种记录质量各记录几笔 1 像素线条并保存 `.clip`。记录端应采样送入 `PWTimeLapseEncoder` 的离屏图像宽高，重开文件后在导出重采样前再采样解码图像宽高，保留画布尺寸、模式、输入/解码宽高和局部细节。只读取导出的 MP4 宽高无法区分记录原生细节和放大后的像素。应用内参数验证应使用相同素材、尺寸和帧率，只切换 H.264 输出类型的 Level，同时保存 Sink Writer 的 HRESULT、实际编码器和 `avcC` SPS。

## CSPMOD 接入与验证（2026-11-28）

官方导出设置使用 `+0x88` 表示有效时长，`+0x90` 起是原生时长对象，`+0x98` 存放有符号纳秒数，`+0xA0` 是视频尺寸。选择原长后官方代码清除有效标记，因此单写纳秒数会被渲染参数构造忽略。CSPMOD 对话框确认正数秒后，用宿主构造函数初始化原先为空的时长对象，再设置有效标记。原长预设下保留 0 会继续使用原长。应用仍采用自定义时长与原长中的较小值。

| 定位或核对点（RVA） | CSP 5.1.5 | UDM 4.0.5 |
| --- | --- | --- |
| 官方设置构造有效时长的条件分支 | `010C4683` | `00F7B6C3` |
| 原生时长拷贝构造函数 | `020F1030` | `029D33B0` |
| 导出计算读取有效标记与时长 | `010C0564` | `00F77597` |
| `AddStream` 参数装载起点 | `029A19A7` | `02B74288` |
| 缩时摄影调用影片写入器后的返回地址 | `010D77F5` | `00F8D8A0`、`00F8E661` |

两版共用同一套时长分支和拷贝构造函数特征。AddStream 补丁精确校验机器码并覆盖其 29 字节参数装载和调用，按原调用约定传入输出媒体类型，然后回到宿主的 `SetInputMediaType`。宿主其他导出也可以走同一写入器，因而以缩时摄影调用影片写入器的返回地址限定作用范围。等级选择使用 Media Foundation 输出媒体类型的实际帧尺寸、帧率与平均码率，逐级检查 MaxFS、单边宏块数及 MaxMBPS。只有超出 5.2 且可用 6.x 表达时才设置 Level。地址表已更新版本，定位失败的宿主继续走对应的原生路径。

Release x64 构建退出码为 0。链接器报告了运行库混用的 LNK4098 和依赖库缺少 PDB 的 LNK4099。无界面测试直接运行本次 C++ 定位器扫描两份原始 PE，核对上表地址。时长钩子使用模拟的官方对象和对话框，覆盖原长改为 10 秒、预设时长改为 15 秒、保留 0 和取消。另以带 Win64 展开信息的汇编测试函数放入宿主的 AddStream 和 SetInputMediaType 指令，安装同一 C++ 补丁，并连接真正的 Media Foundation Sink Writer。下表由实际 MP4 的 SPS 及样本数复核。

| 30 fps 测试 | 5.2 内 3072×3072 | 超限 3074×3072 | 7680×4320 |
| --- | --- | --- | --- |
| 缩时摄影作用域且功能开启 | 自动 5.2，2 帧 | 6.0，2 帧 | 6.0，2 帧 |
| 非缩时摄影作用域 | — | `0xC00D36B4`，保持自动定级 | — |
| 功能关闭 | — | `0xC00D36B4`，保持自动定级 | — |

媒体类型单测还覆盖了 8K 60 fps 选择 6.1、8K 120 fps 选择 6.2 和 I420 保持原属性。它们验证的是等级选择，实际写帧验证采用 30 fps。上表未启动两款宿主。

人工复测使用已有记录长于 10 秒的素材。每版在官方对话框明确选“原长”，CSPMOD 对话框填 10 秒，记录 MP4 时长及 `TimeLapseExport: requested size` 日志。再用大方形画布和原始比例分别导出 3072×3072 与 3074×3072，记录 SPS 等级和 `TimeLapseExport: ... H.264 level` 日志。对于已达到 5.2 边界以下的输出，CSPMOD 不会打印设置等级的日志。
