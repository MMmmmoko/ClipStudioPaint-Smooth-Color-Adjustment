# CSP 5.2.0 跨版本地址矩阵

记录六份 PE 上的生产定位输出。所有地址均为十六进制 RVA。— 表示本次没有输出。右侧记录已单独追踪的 5.2.0 静态对应，尚未通过完整钩子验证。标注「候选」的地址仍需用途确认。计数、样本哈希和失败原因见 [调查笔记](CLIPStudioPaint-5.2.0-Address-Audit.md)。

本表保留初次扫描的基线。自由变换后续已越过命令目录检查，生产扫描在工具会话检查停止，仍输出 0 项。拖动、松手刷新和旋转采样的静态对应见[自由变换可用性与旋转点位](CLIPStudioPaint-5.2.0-Adaptation.md#自由变换可用性与旋转点位)。

## 地址表

| 点位 | CSP 4.2.0 | CSP 4.2.2 | CSP 5.0.0 | CSP 5.1.5 | CSP 5.2.0 | 优动漫 4.0.5 | 5.2.0 结果及静态对应 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `CSPCustomFilter_WindowPosToCanvasPos_Func` | 0294C1D0 | 0294BB60 | 029D6920 | 02AB5BC0 | — | 022888E0 | 生产扫描缺失 |
| `CSPHelper_Entrance` | 00399250 | 00399800 | 003B7090 | 003B1330 | — | 003857D0 | 生产扫描缺失。候选 `003D66D0`，状态比较和分支相似，调用者待查 |
| `CSPInfo_CanvasSize` | 051778E0 | 051777A0 | 0543E2D0 | 0556AE00 | 05F83C70 | 04CDB800 | 生产定位命中 |
| `CSPInfo_NativeWindowHandle` | 0517C5B0 | 0517C470 | 05442F90 | 0556F4F0 | — | 04CE0698 | 生产扫描缺失 |
| `CSPInfo_OnSetPanelShowStates_Func` | 01DDF430 | 01DDFA40 | 01DF2630 | 01E6EE10 | — | 0192CC80 | 生产扫描缺失。候选 `01E861F0`，含同一成员比较，面板事件归属待查 |
| `CSPInfo_UIColorTable` | 05178BE0 | 05178AA0 | 0543F5B0 | 0556A7E0 | 05F827A8 | 04CDCB00 | 生产定位命中 |
| `CSPNavigator_GetRectPos_CodeAddr` | 00697F6F | 0069855F | 006C75DF | 006CD326 | — | 006660AF | 生产扫描缺失。`0070DF40`，四次坐标转换及字段 |
| `CSPPaintColor_GetColorHost_Func` | — | — | 01C808B0 | 01CEC890 | — | 017C47D0 | 生产扫描缺失。候选 `01D1D5D0`，索引和记录寻址相同，获取及释放链待查 |
| `CSPPaintColor_OnColorChanged_Func` | 01DB0750 | 01DB0D60 | 01DC2B60 | 01E386E0 | — | 018F6E90 | 生产扫描缺失 |
| `CSPPaintColor_ReleaseColorHost_Func` | — | — | 01B91D70 | 01BFCF10 | — | 016D4FA0 | 生产扫描缺失 |
| `CSPPaintColor_SetColor_Func` | 01C722A0 | 01C728B0 | 01C83B50 | 01CEFDF0 | 01D20B60 | 017C6D50 | 生产定位命中 |
| `CSPPaintColor_SetWorkingColor_Func` | — | — | 01C82EB0 | 01CEEF70 | — | 017C6350 | 生产扫描缺失。候选 `01D1FD70`，函数体候选，调用链待查 |
| `ColorBalanceLayer_Dialog_Func` | 006F3DA0 | 006F43A0 | 00725390 | 0072D5C0 | — | 006ADA60 | 生产扫描缺失。候选 `0076DF00`，函数体候选，调用者待查 |
| `ColorBalance_BeforeDraw_Func` | 006F4D70 | 006F5370 | 00726360 | 0072E590 | — | 006AEA60 | 生产扫描缺失。`0076EE40`，回调携带同一事件及字段 |
| `ColorBalance_Dialog_Func` | 006F4390 | 006F4990 | 00725980 | 0072DBB0 | — | 006AE050 | 生产扫描缺失。候选 `0076E490`，函数体候选，调用者待查 |
| `ColorBalance_OnParamChange_Func` | 006F81C0 | 006F87C0 | 007297B0 | 007319E0 | — | 006B1E20 | 生产扫描缺失。候选 `00772C90`，函数体候选，事件链待查 |
| `ColorBalance_SkipTimer2` | 006F4D8A | 006F538A | 0072637A | 0072E5AA | — | 006AEA7A | 生产扫描缺失。`0076EE5A`，短跳为 74 34 |
| `CustomAdjustment_BindingDispatch` | 019CDAD0 | 019CE0E0 | 019DD3D0 | 01A415C0 | — | 01A213E0 | 生产路径依赖跳过 |
| `CustomAdjustment_BindingIconAdd` | 010D1C80 | 010D2280 | 010C1710 | 011117B0 | — | 00FC6C00 | 生产路径依赖跳过 |
| `CustomAdjustment_BindingIconRoot` | 0504CDC8 | 0504CC88 | 05312390 | 0543E168 | — | 04B93D10 | 生产路径依赖跳过 |
| `CustomAdjustment_BindingIconWrapper` | 010D1BD0 | 010D21D0 | 010C1660 | 01111700 | — | 00FC6B50 | 生产路径依赖跳过 |
| `CustomAdjustment_BindingNamespace` | 04111F30 | 04110F30 | 04337188 | 04435A48 | — | 03D114F8 | 生产路径依赖跳过。`04B589B0`，反相命令注册中的相同 GUID |
| `CustomAdjustment_BindingNativeIconReturn` | 010D75F9 | 010D7BF9 | 010C7017 | 011173A7 | — | 00FCC132 | 生产路径依赖跳过 |
| `CustomAdjustment_BindingToolbarMetadata` | 010D23A0 | 010D29A0 | 010C1E30 | 01111ED0 | — | 00FC7320 | 生产路径依赖跳过 |
| `CustomAdjustment_BindingToolbarRestore` | 010FA030 | 010FA630 | 010EA930 | 0113B5C0 | — | 00FEDCE0 | 生产路径依赖跳过 |
| `CustomAdjustment_BindingToolbarStatus` | 01960A00 | 01961010 | 019672A0 | 019CED70 | — | 019B8780 | 生产路径依赖跳过 |
| `CustomAdjustment_BindingToolbarStatusReturn` | 01DA0BE0 | 01DA11F0 | 01DB2E40 | 01E289C0 | — | 018E73B0 | 生产路径依赖跳过 |
| `CustomAdjustment_CatalogAppend` | 00F47220 | 00F47820 | 00F31FB0 | 00F80680 | — | 00E55060 | 生产路径依赖跳过 |
| `CustomAdjustment_CatalogGradientReturn` | 00F52A53 | 00F53053 | 00F3D72D | 00F8C33C | — | 00E5FD4F | 生产路径依赖跳过 |
| `CustomAdjustment_CatalogLabelConstruct` | 0200DE50 | 0200E450 | 020493C0 | 020EAF40 | — | 029CAC00 | 生产路径依赖跳过 |
| `CustomAdjustment_CatalogLabelDestroy` | 0200DE80 | 0200E480 | 020493F0 | 020EAF70 | — | 029CAC30 | 生产路径依赖跳过 |
| `CustomAdjustment_CatalogRead` | 00F47D50 | 00F48350 | 00F32AE0 | 00F811C0 | — | 00E55B20 | 生产路径依赖跳过 |
| `CustomAdjustment_CatalogRoot` | 05042580 | 05042440 | 05307AD0 | 05433860 | — | 04B8A5E8 | 生产路径依赖跳过 |
| `CustomAdjustment_CatalogWrapAppend` | 00F46F70 | 00F47570 | 00F31D00 | 00F803D0 | — | 00E54DB0 | 生产路径依赖跳过 |
| `CustomAdjustment_CommandDispatch` | 019CE2E0 | 019CE8F0 | 019DDBE0 | 01A41DD0 | — | 01A21B10 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_CommandLookup` | 01954DD0 | 019553E0 | 0197DE20 | 019E58F0 | — | 019A6A90 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_CommandToken` | 04FFE2E0 | 04FFE1A0 | 052C35A0 | 053EE8F0 | — | 04B4F470 | 核心 CreateInfo 中止，整组未输出。`05E04AD0`，反相命令注册 |
| `CustomAdjustment_ControllerRoot` | 051778E0 | 051777A0 | 0543E2D0 | 0556AE00 | — | 04CDB800 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_CreateReturn` | 02447A68 | 02448068 | 024C5868 | 025755D8 | — | 02002E68 | 核心 CreateInfo 中止，整组未输出。`02611058`，工厂的原生创建调用后 |
| `CustomAdjustment_CreateUndo` | 02D34290 | 02D33C20 | 02DF5340 | 02EF9B60 | — | 0264F2C0 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_DialogBeginCanvas` | 0292D750 | 0292D0E0 | 029B7B20 | 02A960E0 | — | 0226A460 | 生产路径依赖跳过 |
| `CustomAdjustment_DialogBeginModal` | 019DDD10 | 019DE320 | 019ED610 | 01A51970 | — | 01A30CF0 | 生产路径依赖跳过 |
| `CustomAdjustment_DialogEndCanvas` | 02918890 | 02918230 | 029A2B40 | 02A80B30 | — | 02256280 | 生产路径依赖跳过 |
| `CustomAdjustment_DialogEndModal` | 019DE000 | 019DE610 | 019ED900 | 01A51C60 | — | 01A30FE0 | 生产路径依赖跳过 |
| `CustomAdjustment_DialogGetToolManager` | 0291B230 | 0291ABD0 | 029A54D0 | 02A83530 | — | 022589D0 | 生产路径依赖跳过 |
| `CustomAdjustment_DialogTypeReturn` | 026AEF15 | 026AE8B5 | 02713335 | 027CF625 | — | 02A75085 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_Factory` | 02447B30 | 02448130 | 024C5930 | 025756A0 | — | 02002F30 | 核心 CreateInfo 中止，整组未输出。`02611120`，工厂分派及反相分支 |
| `CustomAdjustment_GetFormat` | 00F718A0 | 00F71EA0 | 00F5C610 | 00FAB420 | — | 00E7DAC0 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_GetLayer` | 028984A0 | 02897E40 | 02903F00 | 029DE210 | — | 021D7B70 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_GetLayerProperty` | 022F9DA0 | 022FA3A0 | 023721C0 | 02417050 | — | 01EBADC0 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_InfoVtable` | 042BE118 | 042BD118 | 044E60F8 | 045EB928 | — | 03DEA038 | 核心 CreateInfo 中止，整组未输出。`04D2B550`，工厂构造和销毁引用 |
| `CustomAdjustment_LayerNameSite` | 021B59DF | 021B5FDF | 02202C4F | 022A754F | — | 01D5C2FF | 生产路径依赖跳过 |
| `CustomAdjustment_LayerNameVtable` | 042ACA30 | 042ABA30 | 044D4200 | 045D9940 | — | 03E237C0 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuAppendItem` | 019C7910 | 019C7F20 | 019D7210 | 01A3B440 | — | 01A1B240 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuGetCommand` | 01A04CD0 | 01A052E0 | 01A13C90 | 01A750F0 | — | 01A57080 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuGetEventCommand` | 01AC7460 | 01AC8440 | 01AD6EB0 | 01B40E70 | — | 01B08140 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuGetItem` | 019C7DB0 | 019C83C0 | 019D76B0 | 01A3B8E0 | — | 01A1B6E0 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuGetSubmenu` | 01A04D40 | 01A05350 | 01A13D00 | 01A75160 | — | 01A570C0 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuItemCount` | 009F2630 | 009F2C30 | 009D6220 | 009E6560 | — | 0098B1A0 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuItemVtable` | 04271448 | 04270448 | 04496BF8 | 045998F8 | — | 03DC5408 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuMakeItem` | 01A05270 | 01A05880 | 01A14230 | 01A75690 | — | 01A575F0 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuResizeLabel` | 0200ED20 | 0200F320 | 0204A290 | 020EBE10 | — | 029CBAC0 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuSendCommand` | 019656D0 | 01965CE0 | 0196BF70 | 019D3A50 | — | 019BD400 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuStatusReturn_0` | 01A3F390 | 01A3F9A0 | 01A4E350 | 01AB4410 | — | 01A86880 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuStatusReturn_1` | 01AFE924 | 01AFF904 | 01B0E394 | 01B78634 | — | 01B266A4 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuStatusReturn_2` | 01A46393 | 01A469A3 | 01A55353 | 01ABB413 | — | 01A8DA63 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuToken_0` | 04FFE290 | 04FFE150 | 052C3550 | 053EE8A0 | — | 04B4F420 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuToken_1` | 04FFE2B8 | 04FFE178 | 052C3578 | 053EE8C8 | — | 04B4F448 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuToken_2` | 04FFE308 | 04FFE1C8 | 052C35C8 | 053EE918 | — | 04B4F498 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuToken_3` | 04FFE2E0 | 04FFE1A0 | 052C35A0 | 053EE8F0 | — | 04B4F470 | 生产路径依赖跳过。`05E04AD0`，反相命令注册，菜单链待查 |
| `CustomAdjustment_MenuToken_4` | 04FFE330 | 04FFE1F0 | 052C35F0 | 053EE940 | — | 04B4F4C0 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuToken_5` | 04FFE358 | 04FFE218 | 052C3618 | 053EE968 | — | 04B4F4E8 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuToken_6` | 04FFE380 | 04FFE240 | 052C3640 | 053EE990 | — | 04B4F510 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuToken_7` | 04FFE3A8 | 04FFE268 | 052C3668 | 053EE9B8 | — | 04B4F538 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuToken_8` | 04FFE3D0 | 04FFE290 | 052C3690 | 053EE9E0 | — | 04B4F560 | 生产路径依赖跳过 |
| `CustomAdjustment_MenuVtable` | 0426F3E0 | 0426E3E0 | 04494B90 | 04597AA0 | — | 03DC34A8 | 生产路径依赖跳过 |
| `CustomAdjustment_NotifyChange` | 02D33D70 | 02D33700 | 02DF4E20 | 02EF9640 | — | 0264EDA0 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_PaletteTypeReturn` | 004B7797 | 004B7D87 | 004D6A47 | 004D52C7 | — | 00494B27 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_QueryType` | 022FCB70 | 022FD170 | 02374F90 | 02419E20 | — | 01EBDB80 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_Read32` | 0201BB10 | 0201C110 | 02057440 | 020F8080 | — | 029DC6F0 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_RenderRows` | 023760E0 | 023766E0 | 023F0230 | 02496BC0 | — | 01F35C80 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_SetRender` | 02448AD0 | 024490D0 | 024C68D0 | 02576640 | — | 02003ED0 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_SetStreams` | 02448D90 | 02449390 | 024C6B90 | 02576900 | — | 02004190 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_SubmitUndo` | 01B549D0 | 01B54FE0 | 01B65870 | 01BD0140 | — | 016AAFA0 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_UndoDispatch` | 019CE2F0 | 019CE900 | 019DDBF0 | 01A41DE0 | — | 01A21B20 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_UndoToken` | 05175E90 | 05175D50 | 0543C860 | 05568D90 | — | 04CD9600 | 核心 CreateInfo 中止，整组未输出 |
| `CustomAdjustment_Write32` | 0201C820 | 0201CE20 | 02058170 | 020F8DB0 | — | 029DD400 | 核心 CreateInfo 中止，整组未输出 |
| `FreeTransform_Alpha` | 019C63D0 | 019C69E0 | 019D5CD0 | 01A39F00 | — | 01A19D40 | 命令目录中止，整组未输出 |
| `FreeTransform_AlphaBytes` | 019ADDE0 | 019AE3F0 | 019BCDA0 | 01A24760 | — | 01886D60 | 命令目录中止，整组未输出 |
| `FreeTransform_AlphaPitch` | 00887C80 | 00888280 | 0086B3A0 | 00877CB0 | — | 008305F0 | 命令目录中止，整组未输出 |
| `FreeTransform_AxisRaster` | 023B4750 | 023B4D50 | 0242ED60 | 024D56D0 | — | 01F72710 | 命令目录中止，整组未输出 |
| `FreeTransform_Begin` | 004E9750 | 004E9D40 | 00509450 | 005082F0 | — | 004C6400 | 命令目录中止，整组未输出。`0054C8D0`，transformfree 标签及模式 4 |
| `FreeTransform_Bilinear` | 02540190 | 02540790 | 025A0A00 | 026545A0 | — | 020F25D0 | 命令目录中止，整组未输出 |
| `FreeTransform_CanvasRefresh` | 02941E60 | 029417F0 | 029CC4E0 | 02AAB060 | — | 0227EA70 | 命令目录中止，整组未输出 |
| `FreeTransform_Color` | 0318C5A0 | 0318BFA0 | 032C58A0 | 033C8750 | — | 02C37A80 | 命令目录中止，整组未输出 |
| `FreeTransform_ColorBytes` | 019ADC00 | 019AE210 | 019BCBC0 | 01A248E0 | — | 0141D8A0 | 命令目录中止，整组未输出 |
| `FreeTransform_ColorPitch` | 019ADC10 | 019AE220 | 019BCBD0 | 01A24900 | — | 0141D9A0 | 命令目录中止，整组未输出 |
| `FreeTransform_DerivedDrag` | 02E00500 | 02DFFE90 | 02EE3C20 | 02FED770 | — | 027179B0 | 命令目录中止，整组未输出。`030738B0`，派生操纵器 RTTI 槽 24 |
| `FreeTransform_DerivedMove` | 02E005E0 | 02DFFF70 | 02EE3CF0 | 02FED840 | — | 02717A90 | 命令目录中止，整组未输出。`03073980`，派生操纵器 RTTI 槽 23 |
| `FreeTransform_Drag` | 029FEB40 | 029FE4D0 | 02A8BC20 | 02B6B020 | — | 02330850 | 命令目录中止，整组未输出。`02C4E350`，RTTI 槽 24 与模式读取 |
| `FreeTransform_End` | 02BD29F0 | 02BD2380 | 02C64E30 | 02D5A690 | — | 024F7DD0 | 命令目录中止，整组未输出 |
| `FreeTransform_ManipulatorModeInstruction` | 029FF0B0 | 029FEA40 | 02A8C190 | 02B6B590 | — | 02330DA7 | 命令目录中止，整组未输出 |
| `FreeTransform_Move` | 029FF3C0 | 029FED50 | 02A8C4A0 | 02B6B8A0 | — | 023310C0 | 命令目录中止，整组未输出。`02C4EB80`，基础操纵器 RTTI 槽 23 |
| `FreeTransform_Nearest` | 0253FE70 | 02540470 | 025A06E0 | 02654280 | — | 020F22B0 | 命令目录中止，整组未输出 |
| `FreeTransform_Oversample` | 0253F910 | 0253FF10 | 025A0180 | 02653D20 | — | 020F1D50 | 命令目录中止，整组未输出 |
| `FreeTransform_QuadCall` | 023B32A4 | 023B38A4 | 0242D8B4 | 024D4224 | — | 01F7126A | 命令目录中止，整组未输出 |
| `FreeTransform_RotatedRaster` | 023B3FD0 | 023B45D0 | 0242E5E0 | 024D4F50 | — | 01F71F90 | 命令目录中止，整组未输出 |
| `FreeTransform_SelectTile` | 0318C5D0 | 0318BFD0 | 032C58D0 | 033C8780 | — | 02C37AB0 | 命令目录中止，整组未输出 |
| `FreeTransform_TileHeight` | 01081310 | 01081910 | 01071B40 | 010C10E0 | — | 00F78110 | 命令目录中止，整组未输出 |
| `FreeTransform_TileWidth` | 00E45450 | 00E45A50 | 00E301D0 | 00E7E000 | — | 00D61540 | 命令目录中止，整组未输出 |
| `FreeTransform_ToolModeInstruction` | 02BD20A5 | 02BD1A35 | 02C644E5 | 02D59D45 | — | 024F7495 | 命令目录中止，整组未输出 |
| `FreeTransform_ToolSessionInstruction` | 02BD2A3A | 02BD23CA | 02C64E7A | 02D5A6DA | — | 024F7E1A | 命令目录中止，整组未输出 |
| `FreeTransform_ToolSlot` | 051E7D50 | 051E7C20 | 054B0B48 | 055DF678 | — | 04D10BA8 | 命令目录中止，整组未输出 |
| `FreeTransform_Wrapper` | 0253F7B0 | 0253FDB0 | 025A0020 | 02653BC0 | — | 020F1BF0 | 命令目录中止，整组未输出 |
| `HSV_SkipTimer` | 02C0B6A6 | 02C0B036 | 02C9DD16 | 02D938A6 | — | 02532A68 | 生产扫描缺失 |
| `LayerObject_Base` | 051778E0 | 051777A0 | 0543E2D0 | 0556AE00 | 05F83C70 | 04CDB800 | 生产定位命中 |
| `LayerObject_CreateLayer_Func` | 005752A0 | 00575890 | 005980F0 | 005987F0 | — | 0054C660 | 生产扫描缺失 |
| `LayerObject_Duplicate_Func` | 00573530 | 00573B20 | 00596380 | 00596A80 | — | 0054ACC0 | 生产扫描缺失 |
| `LayerObject_GetMenuFuncParam2_Func` | 0200DE50 | 0200E450 | 020493C0 | 020EAF40 | — | 029CAC00 | 生产扫描缺失 |
| `LayerObject_MergeDownPatchAddr` | 02CDE874 | 02CDE204 | 02D83754 | 02E86104 | — | 025FF724 | 生产扫描缺失 |
| `LayerObject_MergeDown_Func` | 0057C560 | 0057CB50 | 0059F3B0 | 0059FAB0 | — | 00552AE0 | 生产扫描缺失 |
| `LayerObject_MergeSelect_Func` | 0057C7C0 | 0057CDB0 | 0059F610 | 0059FD10 | — | 00552CF0 | 生产扫描缺失 |
| `LayerObject_MoveDown_Func` | 005E8F10 | 005E9500 | 0060FE60 | 00611E80 | — | 005BBA20 | 生产扫描缺失 |
| `LayerObject_MoveUp_Func` | 005E9520 | 005E9B10 | 00610470 | 00612490 | — | 005BC030 | 生产扫描缺失 |
| `LayerObject_ReleaseMenuFuncParam2_Func` | 0200DE80 | 0200E480 | 020493F0 | 020EAF70 | — | 029CAC30 | 生产扫描缺失 |
| `LayerObject_SelectThisLayer_Func` | 0059D180 | 0059D770 | 005C1890 | 005C1DE0 | — | 00572EF0 | 生产扫描缺失 |
| `LevelsPreview_EventId` | 01954DD0 | 019553E0 | 0197DE20 | 019E58F0 | — | 019A6A90 | 层事件注册验证中止，整组未输出 |
| `LevelsPreview_LayerChangedToken` | 05024FF0 | 05024EB0 | 052EA3F0 | 05415C48 | — | 04B73B68 | 层事件注册验证中止，整组未输出 |
| `LevelsPreview_LayerEvent` | 00B43500 | 00B43B00 | 00B27820 | 00B3EAC0 | — | 00ADA5A0 | 层事件注册验证中止，整组未输出。`00B5F1B0`，RTTI 与同一回调注册 |
| `LevelsPreview_PixelEvent` | 00B43880 | 00B43E80 | 00B27BA0 | 00B3EE40 | — | 00ADA950 | 层事件注册验证中止，整组未输出。`00B5F550`，同一 200 ms 延迟及所属函数 |
| `LevelsPreview_PixelGate` | 00B43ABF | 00B440BF | 00B27DDF | 00B3F07F | — | 00ADAB8F | 层事件注册验证中止，整组未输出。`00B5F78F`，加载共享的 200 ms 延迟 |
| `LevelsPreview_TimerToken` | 05174D60 | 05174C20 | 0543C4A8 | 055689E8 | — | 04CD8CA8 | 层事件注册验证中止，整组未输出 |
| `TimeLapseExport_AddStream` | 0285D8D7 | 0285D277 | 028C7917 | 029A19A7 | — | 02B74288 | 生产扫描缺失。`02A46B6F`，GUID 和 COM 槽位 |
| `TimeLapseExport_DurationCopy` | 02005D20 | 02006320 | 020503F0 | 020F1030 | — | 029D33B0 | 生产扫描缺失。`02188870`，由导出入口调用，复制体等价 |
| `TimeLapseExport_Func` | 01088AF0 | 010890F0 | 01079320 | 010C88C0 | — | 00F7F6F0 | 生产扫描缺失。`010D2D10`，实参及三个设置字段 |
| `TimeLapseExport_WriterReturn` | 010986D0 | 01098CD0 | 010881F0 | 010D77F5 | — | 00F8D8A0 | 生产扫描缺失 |
| `TimeLapseExport_WriterReturnAlt` | — | — | — | — | — | 00F8E661 | 优动漫样本中的可选项 |
| `TimerAddrs` | 003F960C, 006F3D04, 00B40A3D, 0109E58D, 02C0AF87 | 003F9BFC, 006F4304, 00B4103D, 0109EB8D, 02C0A917 | 004172DC, 007252F4, 00B24DDD, 0108E0AD, 02C9D5F7 | 004114CC, 0072D524, 00B3C07D, 010DD83D, 02D93187 | 0045A270, 0076DE64, 00B5C62D, 010E6ADD, 02E41747 | 003DE584, 006AD9D4, 00AD7A9D, 00CABD79, 00F9403D, 0253231B | 生产定位命中 |
| `ToneCurveLayer_Dialog_Func` | 0109E690 | 0109EC90 | 0108E1B0 | 010DD940 | — | 00F94160 | 生产扫描缺失 |
| `ToneCurve_BaseAddr` | 05179110 | 05178FD0 | 0543FAE0 | 0556AF18 | — | 04CDCFA0 | 生产扫描缺失 |
| `ToneCurve_BeforeDraw_Func` | 010A04C0 | 010A0AC0 | 0108FF20 | 010DF6B0 | 010E88F0 | 00F95FD0 | 生产定位命中 |
| `ToneCurve_Dialog_Func` | 0109E980 | 0109EF80 | 0108E4A0 | 010DDC30 | — | 00F94470 | 生产扫描缺失。候选 `010E6EF0`，函数体候选，调用者和栈上局部变量待查 |
| `ToneCurve_OnParamChange_Func` | 01CC3D30 | 01CC4340 | 01CD59E0 | 01D426F0 | 01D6D2D0 | 01817AE0 | 生产定位命中 |
| `ToneCurve_PatchAddr1` | 010A0633 | 010A0C33 | 01090093 | 010DF823 | 010E8A63 | 00F96143 | 生产定位命中 |
| `ToneCurve_PatchAddr2` | 010A0673 | 010A0C73 | 010900D3 | 010DF863 | 010E8AA3 | 00F96183 | 生产定位命中 |
| `ToneCurve_PatchAddr3` | 010A0641 | 010A0C41 | 010900A1 | 010DF831 | 010E8A71 | 00F96151 | 生产定位命中 |
| `ToneCurve_PatchAddr4` | 0109FF28 | 010A0528 | 0108F988 | 010DF118 | — | 00F95A33 | 生产扫描缺失。`010E837D`，同一更新函数中的条件分支 |
| `ToneCurve_UpdatFunc` | 0109FDB0 | 010A03B0 | 0108F810 | 010DEFA0 | 010E8200 | 00F958A0 | 生产定位命中 |
| `UDMPluginUnlockAddrVec` | 命中 2 处 | 命中 2 处 | 命中 2 处 | 命中 2 处 | — | — | 生产扫描缺失 |

## 图层行与刷新（独立定位）

| 点位 | CSP 4.2.0 | CSP 4.2.2 | CSP 5.0.0 | CSP 5.1.5 | CSP 5.2.0 | 优动漫 4.0.5 | 5.2.0 结果及静态对应 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `LayerPalette_DrawSlot` | 0414E1A8 | 0414D1A8 | 043724A0 | 0446F138 | — | 03D4C298 | 依赖行定位，生产路径跳过。`04B97798`，RTTI 槽 45 |
| `LayerPalette_End` | 00AB91C7 | 00AB97C7 | 00A9D207 | 00AB26D7 | — | 00A51047 | 行定位失败。`00ADA09C`，模式分支的原始目标 |
| `LayerPalette_Invalidate` | 01963A10 | 01964020 | 0196A2B0 | 019D1D90 | — | 019BB790 | 依赖行定位，生产路径跳过。`019F5F30`，槽 52 清除悬停后的调用 |
| `LayerPalette_Mode` | 00AB90B6 | 00AB96B6 | 00A9D0F6 | 00AB25C6 | — | 00A50F36 | 行定位失败。`00AD9F97`，相同 mode 字段 |
| `LayerPalette_Name` | 00AB8AFD | 00AB90FD | 00A9CB3D | 00AB200D | — | 00A5097D | 行定位失败 |
| `LayerPalette_Opacity` | 00AB8E1A | 00AB941A | 00A9CE5A | 00AB232A | — | 00A50C9A | 行定位失败。`00AD9CF2`，相同 opacity 字段 |
| `LayerPalette_SingleLine` | 00AB8BD7 | 00AB91D7 | 00A9CC17 | 00AB20E7 | — | 00A50A57 | 行定位失败 |

## 已停用或不同版本特有的项目

- `ColorBalance_SkipTimer1`、`LayerObject_GetMenuFuncParam3_Func` 和 `LayerObject_ReleaseMenuFuncParam3_Func` 的生成代码在 `#if 0` 内。旧版的 `LayerObject_SetVisible_Func` 扫描已注释。六份样本均未输出这些键。
- `TimeLapseExport_WriterReturnAlt` 是优动漫样本出现的第二个调用者返回点。5.1.5 表中的两个插件限制检查命中在 5.2.0 均缺失。
