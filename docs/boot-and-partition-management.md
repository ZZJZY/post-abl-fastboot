# 启动流程、菜单与分区状态管理

[返回 README](../README.md)

本文档提供 PABL-FB 启动链路、Fastboot 菜单、`misc` 分区布局、尾随内核容器与分区状态保护的全局概览，以及后续阅读源码的入口索引。扩展命令见 [Fastboot 扩展命令与安全门控](fastboot-commands.md)，重启路径见 [重启矩阵](reboot-matrix.md)，联想私有结构与偏移见 [联想设备适配速查](adaptation/lenovo.md)。

## 整体启动流向

```mermaid
flowchart LR
    ABL["原厂 ABL"] --> LL["LinuxLoader.efi"]
    LL --> MISC["读取 misc (+0x1000)"]
    MISC --> CHK{"按住快捷键 /<br/>一次性标志 / Recovery?"}
    CHK -- "进菜单" --> UI["Fastboot UI & USB"]
    CHK -- "自动引导" --> TB["Trailing Boot (Android / Recovery)"]
    CHK -- "引导 ESP" --> ESP["UEFI ESP"]
    UI -- "START / continue" --> TB
    UI -- "Reboot >" --> RST["冷重启 / EDL 暖重启 / 关机"]
```

## 核心源码入口

| 模块职责 | 主要源文件（位于 `src_overlay/Platforms/QcomModulePkg/`） |
| --- | --- |
| 启动入口、VerifiedBoot / `devinfo` 只读回退 | `Library/BootLib/LinuxLoaderLib.c`、`Application/LinuxLoader/LinuxLoader.c` |
| Fastboot 磁贴菜单、设备信息表与按键处理 | `Library/BootLib/FastbootMenu.c`、`Library/BootLib/MenuKeysDetection.c` |
| 2D Canvas 渲染引擎、双色主题、双语抗锯齿字库与开机横幅 | `Library/BootLib/PablCanvas.c`、`Library/BootLib/DrawUI.c`、`Resources/pabl_i18n.json` |
| 重启原因、`PM_PON_SOFT_SPARE` 与 EDL 触发 | `Library/BootLib/ShutdownServices.c` |
| 尾随内核容器规划、读写与校验 | `Library/BootLib/TrailingBoot.h`、`Library/BootLib/TrailingBoot.c` |
| `DeviceInfo` 只读读取与数据源记录 | `Library/BootLib/DeviceInfo.h`、`Library/BootLib/DeviceInfo.c` |
| OEM 扩展信息与 A/B 槽位重试保护 | `Library/BootLib/Board.c`、`Library/BootLib/PartitionTableUpdate.c` |
| Fastboot 协议命令与 USB 描述符 | `Library/FastbootLib/FastbootCmds.c`、`Library/FastbootLib/UsbDescriptors.c` |

## BDS 与图形化 Fastboot 菜单

BDS 阶段移除多余启动项，直接引导 `LinuxLoader.efi`。图形化 Fastboot 界面基于 `PablCanvas.c` 自研 2D 离屏 Canvas 与 `GOP->Blt` 脏矩形局部提交实现，设计语言对齐 OTA Bridge WebUI 的 Breed 极简控制台风格（直角单双线边框、紧凑顶栏矢量徽章与底部 1/3 屏幕黑底串口终端区共存）：

- 一级主菜单采用横竖屏自适应的等尺寸 Metro 大磁贴布局（选中磁贴不作缩放变形，以纯高亮底色 + 前景反色标识焦点，并在加高后的底部详情行实时展示当前项说明；顶栏支持大号标题、矢量 Logo 与 Slogan 排版并在窄屏自动按分隔符换行；横屏设备按单行横向排布且磁贴高度占据顶栏到底部详情行之间空间的 85%，竖屏设备切换为紧凑半高全宽纵向堆叠磁贴），包含 5 个入口：`START`、`Reboot Options`、`RPMB Options`（`PcdPablNoAvbSupported == FALSE` 时隐藏）、`Device Info`、`PABL Settings`。
- `Reboot Options` 二级磁贴菜单收纳 `PABL-FB`、`Bootloader`、`Recovery`、`FastbootD`、`Android`、`UEFI ESP`、`9008 (EDL)`、`Power Off` 与 `Back`；磁贴超出视口时随音量键即时平移（横屏左右滚动、竖屏上下滚动，无过渡动画）并在边缘绘制方向指示角标。
- `Device Info` 二级页不再使用表格边框，改为逐行展示单个键与对应值并按最长键宽动态对齐场宽（含硬件规格、序列号、槽位、尾随启动、区域锁、Super 健康度与电池电压）；同时一级主菜单保留紧凑状态摘要并在触发低电量、OTA 更新或深夜提示时即时展示告警条。
- `PABL Settings` 二级磁贴菜单收纳 `Primary Boot OS`、`Language`、`UI Mode`、条件显示的 `AVB2 Passthrough` / `NO_AVB ORANGE` 开关、`User Agreement`（免倒计时查阅非商业许可协议，支持右上角切换中英阅读语言并返回设置页）、条件显示的 `Boot Prompt`（仅 `NO_AVB` 设备可见，在运行横幅与 AOSP 5 秒状态提示之间切换）以及 `Color Mode`（在 `Auto (RTC)`、`Dark`、`Light` 之间持久化循环切换并即时重绘主题）。
- 所有破坏性确认页（Bootloader 解锁/回锁、关键分区解锁/回锁、清零防回滚索引、切换区域锁、切换校验启动模式）、首次启动用户协议页（标题栏右上角含可循环聚焦的紧凑语言切换钮）及拒绝协议后的恢复原厂模式页均不使用磁贴布局，统一采用上半部 Breed 红色边框警告框 + 底部纵向堆叠矩形按钮。

### 双语抗锯齿字库与 RTC 日夜双色主题（`PablI18nLib` / `PablCanvas`）

所有屏幕文案集中定义于 `Resources/pabl_i18n.json`，构建时由 `scripts/gen_pabl_i18n.py` 调用 FreeType 从开源字体 `DejaVuSansMono`（ASCII 常体与粗体）与 `DroidSansFallbackFull`（非 ASCII / CJK 子集）离线烘焙 36px 基准 `4-bit`（16 级灰度 Alpha）抗锯齿紧凑包围盒字形表，运行时按目标字号双线性插值并 Alpha 混合上屏，完全不依赖 `HiiFont` 8x19 点阵字体。

全屏 GUI 界面默认采用 `Auto (RTC)` 色彩模式，根据 `misc + 0x2100` 的 `PABL_RTC_ANCHOR` 与 PMIC RTC 原始秒计数自动切换日夜双色主题：存在有效 RTC 锚点且本地时间处于 `07:00` 至 `17:59` 时启用浅色主题（`#EFEFEF` 背景 / `#FFFFFF` 卡片），无锚点或处于 `18:00` 至次日 `06:59` 时采用纯黑底深色主题（`#000000` 背景匹配原厂开机第一屏）；亦可在 `PABL Settings > Color Mode` 或通过 `fastboot oem set-color-mode` 手动固定为 `Dark` 或 `Light` 并持久化至 `misc + 0x1000`。正常启动阶段的 `Y = 76%` 第一屏开机叠加提示横幅固定采用纯黑底抗锯齿样式以无缝融入原厂开机 Logo。

全局界面语言默认英文，可在 `PABL Settings` 中运行时切换为简体中文并持久化至 `misc + 0x1000`；首次启动许可条款页默认以简体中文独立显示（点选不同意进入恢复原厂受限页时会在本次启动内存中继承条款页语言，点选同意后其余页面仍听从 `misc + 0x1000`）。语言切换仅影响屏幕 UI，所有 `fastboot getvar` / `oem` 协议应答与串口 / `logfs` 日志始终保持英文 ASCII。

### `RPMB Options` 二级菜单

在物理按键两步确认前提下提供常用 RPMB 管理入口，无需提前通过 USB 开启易失性 `oem allow-rpmb-operations`：

| 菜单项 | 作用 |
| --- | --- |
| `Reset Rollback` | 校验 `devinfo-source == rpmb` 后清零 `rollback_index[0..31]`，完成后返回菜单不重启 |
| `Toggle Region` | 仅在启用 `PcdOemLenovoHasRpmbRegion` 的设备上显示，确认后在 `PRC` / `ROW` 间切换并刷新显示 |
| `OEM Unlock: Off / On` | 就地翻转 `frp` 分区末字节 LSB，与 `fastboot oem toggle-oem-unlock <0|1>` 及 `fastboot flashing get_unlock_ability` 实时同步 |
| `Unlock / Lock BL`、`Unlock / Lock Critical` | 按当前锁态动态显示；解锁需 `devinfo-source == rpmb` 且 `frp` 允许，确认后按 AOSP 逻辑写入并重启进入 Recovery 擦除数据 |

## 重启机制：`PM_PON_SOFT_SPARE` 与 EDL

- 定向 `PM_PON_SOFT_SPARE` 写入：为使 `Reboot > Bootloader` 与 `fastboot reboot bootloader` 能冷重启进入原厂 ABL Fastboot，系统保留启动期 `SPMIDxe` / `PmicDxe` 的全部 PMIC 写屏蔽补丁不动，仅在 `ShutdownServices.c` 的 `RebootDevice()` 即将重启前通过 `gQcomSpmiProtocolGuid` 按需写入 `PMK8550 SDAM_2` 地址 `0x7148`（仅操作 `bits[7:1]`）；`NORMAL_MODE` 且对应位域已清零时不额外写入。
- Reboot to EDL（高通 9008）：通过 `Reboot > EDL` 或 `fastboot oem reboot-edl` 统一调用 `RebootDevice(EMERGENCY_DLOAD)`，在锁定态与解锁态下均无额外门控。流程跳过 `0x7148` 写入、刷盘日志后经 `EfiResetPlatformSpecific(L"EDL")` 交由原厂 `ResetRuntimeDxe` 暖重启进入 9008。该模式不改写闪存，误触发时长按电源键 + 音量下键约 10 至 15 秒即可硬复位退出。

> [!CAUTION]
> **请勿移除启动期 PMIC 写屏蔽补丁或向未验证的 PMIC / SPMI 寄存器执行写操作，错误的电源管理寄存器写入可能导致供电异常或永久损坏设备硬件。**

## `misc` 分区布局与启动提示

UFS `misc` 分区按偏移物理隔离各类跨层状态（完整字节偏移表、内部保留字段、剩余空间与扩展分配核查清单详见 [`misc` 分区布局与空间规划](misc-partition-layout.md)）：

| 偏移 | 区域 / 结构 | 读写方 | 用途 |
| --- | --- | --- | --- |
| `0x0000` | AOSP BCB | 标准 / PABL-FB | `Recovery` 与 `FastbootD` 引导标志 |
| `0x1000` | `POST_ABL_MISC_CFG`（`'PABL'`） | PABL-FB 读写 / `pabld` 读写 | 默认启动目标（`pabl` / `esp` / `android`）、屏幕日志开关、早期内核日志开关（`ramoops`）、界面语言、UI 模式、色彩模式、开机提示枚举（`0x00` 运行横幅 / `0x01` AOSP 5 秒状态提示）、`AVB2 Passthrough` / `NO_AVB ORANGE` 开关、一次性跳转标志（启动后即清零） |
| `0x2000` | `PABL_UPDATE_HINT`（`'PABU'`） | `pabld` 写 / PABL-FB 只读 | 远端最新版本与忽略版本，驱动开机更新提示横幅与菜单 `[Update: ...]` 标记 |
| `0x2100` | `PABL_RTC_ANCHOR`（`'PABR'`） | `pabld` 写 / PABL-FB 只读 | 配合 PMIC RTC 原始计数器推算本地时间，驱动 GUI 日夜双色主题（`07:00–17:59` 浅色，其余时段或无锚点纯黑深色）并在 `00:00–05:59` 显示深夜刷机提示 |
| `0x2200` | `PABL_BOOT_VER_STAMP`（`'PABV'`） | PABL-FB 写 / `pabld` 只读 | 跨层传递当前 PABL-FB 版本，避免向全局可读的 `ro.boot.*` 暴露引导器特征（内容未变时跳过写盘） |
| `0x3000` | `PABL_NO_AVB_VBH_STORE`（`'PVH2'`） | `pabld` 写 / PABL-FB 只读 | NO_AVB 场景下 A/B 双槽原厂整链 VerifiedBootHash 协调记录（兼容升级旧版 `'PVH1'`） |
| `0x4000` | AOSP `WIPE_PACKAGE` | Android `uncrypt` / Recovery | A/B 设备恢复出厂与擦除暂存区（原厂保留） |
| `0x8000` | AOSP `SYSTEM_SPACE`（Virtual A/B 等） | Android | 原厂保留 |

启动判定与提示要点：

- 进菜单快捷键默认 `Vol Down`（小米设备覆写为 `Vol Up + Vol Down`）。当检测到 BCB 或原厂 ABL 传递的 Recovery 特征且未按住快捷键或触发 `oem reboot-post-abl` 时，无论默认启动项为何，均直接尝试通过尾随内核引导 Recovery。
- 启动早期会先备份原厂开机 Logo 并默认保持屏显静默；`misc+0x1000` 开机提示支持三种枚举：`0x00`（`executing`，默认绘制 `PABL-FB Executing` 底部运行横幅）、`0x01`（`state-warn`，仅 `NO_AVB` 模式生效，启动 Android/Recovery 交接内核前以纯黑无图形元素的 AOSP 英文点阵体复用 `v3.0.0` 同款 `Edk2Ascii8x19` 8×19 字模与 `sysfont` 缩放参数显示阻塞 5 秒的 `GREEN STATE` 全绿或 `ORANGE STATE` 全黄提示，按一次电源键可立即继续启动，倒计时期间持续喂狗并结束后自动恢复原厂 Logo；AVB2 Passthrough 设备不支持该项并回退为 `executing`）、`0x02`（`none`，跳过开机运行横幅与状态提示，保持原厂 Logo 不动）。交接 Linux 内核前恢复纯净 Logo 以清除运行提示与屏显日志，若检测到有效且未忽略的更新，再居中绘制黄色更新提示横幅。
- 版本名与线性提交计数版本号生成规则见 [编译与刷机指引](build-and-flashing.md)。

## 尾随内核容器布局（`boot_a` / `boot_b`）

为在不修改 GPT 分区表的前提下实现 PABL-FB 与 Android/Linux 内核共存，96 MiB 物理 `boot_a` / `boot_b` 分区采用固定分界布局（`TrailingBoot.h` / `TrailingBoot.c`）：

| 字节偏移区间 | 大小 | 用途 |
| --- | --- | --- |
| `0x000000 .. 0x7FEFFF` | `8 MiB - 4 KiB` | 前置 PABL-FB UEFI 镜像（单独刷写尾随内核时保持只读） |
| `0x7FF000 .. 0x7FFFFF` | `4 KiB` | `PABL_TRAILING_BOOT_META` 元数据块（魔数 `'PABT'`、偏移、大小、CRC32 与无损 AVB 还原参数） |
| `0x800000 .. PartitionSize` | `88 MiB`（TB522FU） | 剥离中间零填充后的尾随 `ANDROID!` 内核镜像（含可选紧凑型 `AVB0` VBMeta 与重写 `AVBf` footer） |

关键边界与保护规则：

- 操作 `boot[_a|_b|_ab]` 时，`fastboot flash boot` 与 `erase boot` 固定重定向至尾随区（并拒绝写入 PABL-FB 自身）；`fastboot flash pabl_fb` 仅写前段且不触碰 `0x7FF000` 元数据与尾随内核（`erase pabl_fb` 被拒绝），刷入前会强制校验镜像 BootImg v4 头命令行中的 `pabl_fb.device=` 与当前运行固件的设备标识完全一致（无强制跳过开关），并拒绝非 UEFI/PABL-FB 镜像；整分区还原或擦除物理 `boot` 须显式使用 `raw_boot[_a|_b|_ab]`。
- PABL-FB 引导 Android 时会从原厂 ABL 透传的 `/chosen/bootargs` 中剥离 `pabl_fb.device=` 与 `pabl_fb.aliases=`，避免在 Android `/proc/cmdline` 中残留额外参数。
- 写入或擦除尾随区前均校验前段已存在有效 PABL-FB；擦除时先清零并刷盘元数据区，再分块清零尾随区；写入时最后落盘元数据块以保证掉电安全。
- 对带 AVB 的镜像会剥离中间零填充并紧凑保留 `AVB0` VBMeta 与重写后的 `AVBf` footer，既让 `NoAVB KeyMint` 读取真实公钥与 `VBH`，也支持 OTA 桥接服务无损还原完整原厂 `boot.img`。

> [!CAUTION]
> 尾随内核存储格式会剥离 `boot` 分区的 AVB 签名与 `AVBf` footer。**在通过 `boot_<slot>` 恢复写入完整原厂签名镜像之前，切勿执行回锁 Bootloader 操作，否则设备将因校验失败无法启动且可能失去 Fastboot 恢复能力。**

## VerifiedBoot、设备信息与状态展示

- `DeviceInfo` 只读约束：`DeviceInfoInit()` 通过 `QCOM_VERIFIEDBOOT_PROTOCOL` 读取状态，失败时只读回退解析 GPT `devinfo` 分区（若分区内 `is_unlocked == 0` 而原厂 ABL 交接参数 `IsStockAblUnlockedHandoff()` 已表明设备处于解锁态，则在内存中只读提升 `is_unlocked = TRUE`，兼容小米等将真实锁态仅存于 RPMB 的机型在 `AVB2` 透传下的状态展示），严禁触发 `WRITE_CONFIG`；同时记录实际命中的数据源（`rpmb` / `devinfo-part` / `defaults` / `unknown`）。
- USB 描述符：`UsbDescriptors.c` 使用标准 Android Fastboot VID/PID `0x18D1:0xD00D`（`Google` / `Android` / `fastboot`）。
- OEM 扩展信息：联想机型的 `oemowninfo` 字段、`DeviceInfo` 3352 字节扩展与 `OemRegionInfo` 布局详见 [联想设备适配速查](adaptation/lenovo.md)。
- 屏幕状态行：中部信息区（定义于 `FastbootMenu.c`）集中展示 `Trailing Boot`（尾随内核存在性与 OEM 公钥匹配状态）、`RPMB/oemowninfo Region`（地区一致性）、`Super Partition`、`Battery Voltage`（由 `gChargerExProtocolGuid` 每 30 秒刷新，读取失败时告警并放行刷入以免阻断恢复）以及深夜动态提示行。

> [!CAUTION]
> Fastboot 界面的 `Battery Voltage` 与 `OK` / `LOW` 状态仅反映基于只读 I2C 电量计的电压阈值判断（`3150 mV`）；由于 `QcomChargerDxeLA.efi` 在 Post-ABL 环境下跳过 `BATT_THERM` ADC 查询并恒定返回 `25` °C，UEFI 阶段不具备软件电池过温/低温监测与保护能力。**请勿在高温、低温、散热受阻或无人值守状态下长时间停留在 Post-ABL Fastboot / UEFI 界面连接电源或充电，以免发生电池过热、鼓包、永久硬件损坏或人身伤害事故**。

## A/B 槽位重试计数保护

原厂 `abl` 每次启动都会扣减 LUN4 GPT 中的 `RetryCount`，连续重启 7 次未标记成功将触发切槽。`PartitionTableUpdate.c` 恢复了 GPT 属性写回并在 `LinuxLoader` 启动时调用 `MarkCurrentSlotSuccessful()`：

- 当前槽位已处于已验证态（`Successful == 1`）时，幂等地将 LUN4 主/备 GPT 属性维持为 `Successful=1`、`RetryCount=7`、`Unbootable=0`。
- 当前槽位处于 Virtual A/B OTA 后首次启动的待验证态（`Successful == 0`）时，保持只读不动，将最终标记成功与回滚判定交由 Android 侧 `update_engine` / `update_verifier` 与原生 XBL/ABL 机制处理。
