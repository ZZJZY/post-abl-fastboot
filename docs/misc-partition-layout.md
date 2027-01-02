# `misc` 分区布局与空间规划

[返回 README](../README.md) · [启动流程、菜单与分区状态管理](boot-and-partition-management.md)

本文档汇总 PABL-FB（UEFI 侧）与 `pabld`（Android OTA Bridge 侧）在 UFS `misc` 分区中当前占用的全部偏移、结构体字段、读写方、剩余可用空间及扩展核查清单，供后续新增跨层持久化功能时核对偏移与最大化空间利用率。

## 空间概览与利用率汇总

在标准高通 UFS 平台上，物理扇区大小为 `4 KiB`（`0x1000` 字节），`misc` 分区常见容量为 `1 MiB`（`0x100000` 字节 = `1,048,576 B` = 256 个 4 KiB 扇区；已在 TB522FU 原厂 `rawprogram0.xml` 与 `misc.img` 实测确认）。AOSP `bootable/recovery/bootloader_message/include/bootloader_message/bootloader_message.h` 规范定义的标准布局范围为前 `64 KiB`（`0x0000 .. 0xFFFF`）。

PABL-FB 遵循 AOSP 契约，将持久化数据限定在 `VENDOR_SPACE`（`0x0800 .. 0x3FFF`）中与 4 KiB 扇区对齐的 `LBA 1 .. LBA 3`（`0x1000 .. 0x3FFF`，共 `12 KiB` = `12,288 B`）内。当前该 `12 KiB` 核心区与整分区空间利用率如下：

| 区域 | 偏移范围 | 总容量 | 已分配结构体 | 结构体内部保留字节 | 结构体外剩余空间 | 状态与说明 |
| --- | --- | --- | --- | --- | --- | --- |
| LBA 0（BCB + 低 2 KiB） | `0x0000 .. 0x0FFF` | `4,096 B`（4 KiB） | — | — | `0 B`（不可用） | AOSP BCB 与 LBA 0 共享尾区，禁止存放 PABL-FB 私有数据 |
| LBA 1（配置块） | `0x1000 .. 0x1FFF` | `4,096 B`（4 KiB） | `32 B`（0.78%） | `10 B` | `4,064 B`（99.22%） | 立即可用；双端写入均执行 4 KiB RMW |
| LBA 2（跨层元信息块） | `0x2000 .. 0x2FFF` | `4,096 B`（4 KiB） | `256 B`（6.25%） | `87 B` | `3,840 B`（93.75%） | 立即可用（含 `3,520 B` 连续尾区 + `320 B` 间隙）；双端写入均执行 4 KiB RMW |
| LBA 3（NO_AVB VBH 块） | `0x3000 .. 0x3FFF` | `4,096 B`（4 KiB） | `1,588 B`（38.77%） | `8 B` | `2,508 B`（61.23%） | 暂不可直接复用；当前写路径整块清零且读路径整块判零，需先改造为局部 RMW 后释放 |
| PABL-FB 核心区小计（LBA 1..3） | `0x1000 .. 0x3FFF` | `12,288 B`（12 KiB） | `1,876 B`（15.27%） | `106 B` | `10,412 B`（84.73%） | 立即可用 `7,904 B`（64.32%）+ 结构体内部保留 `106 B` + 改造后可回收 `2,508 B` |
| LBA 4..7（AOSP Wipe Package） | `0x4000 .. 0x7FFF` | `16,384 B`（16 KiB） | — | — | `0 B`（禁止占用） | AOSP `WIPE_PACKAGE_OFFSET_IN_MISC`，恢复出厂 / OTA 擦除会覆写 |
| LBA 8..15（AOSP System Space） | `0x8000 .. 0xFFFF` | `32,768 B`（32 KiB） | — | — | `0 B`（禁止占用） | AOSP `SYSTEM_SPACE_OFFSET_IN_MISC`（Virtual A/B、MTE、kcmdline 等），严禁触碰 |
| LBA 16..255（高地址扩展尾区） | `0x10000 .. 0xFFFFF` | `983,040 B`（960 KiB） | `0 B`（0.00%） | `0 B` | `983,040 B`（100%） | 超出 AOSP 64 KiB 契约；按 1 MiB 分区计全零未用，仅建议用于大于 4 KiB 的大块数据且须运行时校验分区容量 |

## `misc` 分区完整偏移映射表

下表按字节偏移升序覆盖整块 `misc` 分区，无遗漏空洞，可用于新增功能前快速核对偏移冲突：

| LBA（4 KiB） | 偏移区间（Hex） | 大小（字节） | 归属与结构体 / 区域名 | 魔数 / 版本 | 写方 / 读方 | RMW 安全性 | 当前状态与复用建议 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| LBA 0 | `0x0000 .. 0x07FF` | `2,048` | AOSP `bootloader_message`（BCB） | 文本命令 | AOSP / 原厂 ABL / PABL-FB 读写 | 按块写 LBA 0 | 系统占用；PABL-FB 仅通过标准 BCB 接口读写 `boot-recovery`、`boot-fastboot`、`--wipe_data`、`ffbm` / `qmmi` 及清理小米 `--show_version_mismatch` |
| LBA 0 | `0x0800 .. 0x0FFF` | `2,048` | AOSP `VENDOR_SPACE` 低 2 KiB（可选 `bootloader_message_ab`） | — | 原厂 ABL / AOSP 保留 | 与 BCB 共用 LBA 0 | 禁止占用；UFS 4 KiB 写 `WriteToPartition` 写 BCB 时会整扇区覆盖 LBA 0 |
| LBA 1 | `0x1000 .. 0x101F` | `32` | `POST_ABL_MISC_CFG` / `pabl_misc_cfg_t` | `'PABL'`（`0x4C424150`）/ v1 | PABL-FB 读写；`pabld` 读写（`OneShotAction`、`BootSplashMode`） | 安全（双端 4 KiB RMW） | 已占用；结构体含 `10 B` 内部保留字节（`+18..+27`），小布尔/枚举配置优先落在此处 |
| LBA 1 | `0x1020 .. 0x10FF` | `224` | LBA 1 建议扩展缓冲带 | — | 未使用 | 安全（4 KiB RMW） | 建议预留给 `POST_ABL_MISC_CFG` v2 原地扩容；如确认无需扩容也可按 64 B 对齐分配 |
| LBA 1 | `0x1100 .. 0x1FFF` | `3,840` | LBA 1 空闲区 | — | 未使用 | 安全（4 KiB RMW） | 立即可用；适合存放与 PABL-FB 本地启动/菜单配置相关的扩展结构体 |
| LBA 2 | `0x2000 .. 0x207F` | `128` | `PABL_UPDATE_HINT` / `pabl_update_hint_t` | `'PABU'`（`0x55424150`）/ v1 | `pabld` 读写；PABL-FB 只读 | 安全（双端 4 KiB RMW） | 已占用；结构体含 `36 B` 内部保留字节（`+88..+123`） |
| LBA 2 | `0x2080 .. 0x20FF` | `128` | LBA 2 间隙 1（`PABU` 与 `PABR` 之间） | — | 未使用 | 安全（4 KiB RMW） | 立即可用；可作为 `PABU` 扩容缓冲，或存放不大于 `128 B` 的小型定长结构体 |
| LBA 2 | `0x2100 .. 0x213F` | `64` | `PABL_RTC_ANCHOR` / `pabl_rtc_anchor_t` | `'PABR'`（`0x52424150`）/ v1 | `pabld` 读写；PABL-FB 只读 | 安全（双端 4 KiB RMW） | 已占用；结构体含 `36 B` 内部保留字节（`+24..+59`） |
| LBA 2 | `0x2140 .. 0x21FF` | `192` | LBA 2 间隙 2（`PABR` 与 `PABV` 之间） | — | 未使用 | 安全（4 KiB RMW） | 立即可用；可作为 `PABR` 扩容缓冲，或存放不大于 `192 B` 的小型定长结构体 |
| LBA 2 | `0x2200 .. 0x223F` | `64` | `PABL_BOOT_VER_STAMP` / `pabl_boot_ver_stamp_t` | `'PABV'`（`0x56424150`）/ v1 | PABL-FB 写；`pabld` 只读 | 安全（双端 4 KiB RMW） | 已占用；结构体含 `15 B` 内部保留字节（`+13..+15` 与 `+48..+59`） |
| LBA 2 | `0x2240 .. 0x22FF` | `192` | LBA 2 建议扩展缓冲带（`PABV` 后） | — | 未使用 | 安全（4 KiB RMW） | 建议预留给 `PABV` 扩容，或从 `0x2280` 起按 64 B 对齐紧凑排布 |
| LBA 2 | `0x2300 .. 0x2FFF` | `3,328` | LBA 2 连续空闲尾区 | — | 未使用 | 安全（4 KiB RMW） | 立即可用；适合作为跨层（Android `pabld` <-> UEFI）通信记录的首选扩展区 |
| LBA 3 | `0x3000 .. 0x3633` | `1,588` | `PABL_NO_AVB_VBH_STORE`（兼容读 328 B `PVH1`） | `'PVH2'`（`0x32485650`）/ v2 | `pabld` 读写；PABL-FB 只读 | 当前为整 4 KiB 覆盖 | 已占用；双槽各含 `4 B` `Reserved0`（共 `8 B`），用于 NO_AVB 整链 VBH 协调 |
| LBA 3 | `0x3634 .. 0x3FFF` | `2,508` | LBA 3 尾区（当前被 `PVH2` 独占） | — | `pabld` 写入时清零；UEFI 解析时判零 | 不安全（见下方说明） | 当前禁止存放其他数据；改造 `NoAvbStockVbhRecord.c` 与 `pabld_misc_ops.c` 后可释放 `0x3800 .. 0x3FFF`（`2,048 B`） |
| LBA 4..7 | `0x4000 .. 0x7FFF` | `16,384` | AOSP `WIPE_PACKAGE` | — | Android `uncrypt` / Recovery | 外部整区覆写 | 禁止占用；恢复出厂或 A/B OTA 擦除会覆写 |
| LBA 8..15 | `0x8000 .. 0xFFFF` | `32,768` | AOSP `SYSTEM_SPACE`（Virtual A/B 等） | `0x56740AB0` 等 | Android `update_engine` / `init` / `snapuserd` | 外部框架独占 | 禁止占用；TB522FU 原厂实测 `0x8000 .. 0x80C4` 含有效 Virtual A/B 数据 |
| LBA 16..255 | `0x10000 .. 0xFFFFF` | `983,040` | 64 KiB 以上高地址扩展尾区（以 1 MiB 计） | — | 未使用（TB522FU 原厂全零） | 依赖机型分区大小 | 仅建议在 LBA 1..3 确实不足或单对象大于 4 KiB 时启用，且必须动态检查分区容量与各机型原厂镜像 |

注：宿主机 UI 模拟器 `tools/fastboot_ui_sim/shim/sim_core.c` 中虚拟 `misc` 内存 `SIM_MISC_BYTES` 当前为 `16,384 B`（`0x0000 .. 0x3FFF`），恰好覆盖 LBA 0..3；若未来新增影响模拟器界面的高偏移数据结构，须同步增大 `SIM_MISC_BYTES`。

## PABL-FB 各结构体字节布局与内部保留空间

### 1. `POST_ABL_MISC_CFG`（`misc + 0x1000`，`32 B`，魔数 `'PABL'`）

定义位置：
- UEFI 权威定义：`src_overlay/Platforms/QcomModulePkg/Library/BootLib/PostAblMiscCfg.c`
- Android 镜像定义：`android_ota/src/common.h`（`pabl_misc_cfg_t`）
- 模拟器镜像：`tools/fastboot_ui_sim/shim/sim_core.c`

| 相对偏移 | 大小 | UEFI 字段名 | Android `common.h` 字段名 | 取值与用途 |
| --- | --- | --- | --- | --- |
| `+0 .. +3` | `4 B` | `Magic` | `magic` | `0x4C424150U`（`'PABL'`） |
| `+4 .. +5` | `2 B` | `Version` | `version` | `1U` |
| `+6` | `1 B` | `PrimaryBootEsp` | `primary_boot_esp` | 默认启动目标：`0=PABL-FB`，`1=UEFI ESP`，`2=Android` |
| `+7` | `1 B` | `OneShotAction` | `one_shot_action` | 一次性跳转标志：`0=无`，`1=PABL-FB`，`2=Android`，`3=ESP`（启动消费后立即清零） |
| `+8` | `1 B` | `DisableScreenLog` | `disable_screen_log` | 屏显日志禁用开关：`0=启用`，`1=禁用` |
| `+9` | `1 B` | `RecordEarlyKlog` | `record_early_klog` | 早期内核日志（`ramoops`）记录开关：`0=关`，`1=开` |
| `+10` | `1 B` | `UiLanguage` | `ui_language` | UI 语言：`0=EN`，`1=ZH` |
| `+11` | `1 B` | `BootWdogMode` | `boot_wdog_mode` | 启动硬件看门狗覆写：`0=默认`，`1=关`，`2=开` |
| `+12` | `1 B` | `Avb2Passthrough` | `avb2_passthrough` | AVB2 透传模式开关：`0=关`，`1=开` |
| `+13` | `1 B` | `NoAvbOrangeMode` | `no_avb_orange_mode` | NO_AVB ORANGE 模式开关：`0=关`，`1=开` |
| `+14` | `1 B` | `LicenseTermsAccepted` | `license_terms_accepted` | 非商业许可条款已同意标志：`0=未同意`，`1=已同意` |
| `+15` | `1 B` | `UiProfile` | `ui_profile` | Fastboot UI 模式：`0=Auto`，`1=Minimal`，`2=Console`，`3=Fancy`（预留） |
| `+16` | `1 B` | `ColorMode` | `color_mode` | 控制台色彩模式：`0=Auto (RTC)`，`1=Dark`，`2=Light` |
| `+17` | `1 B` | `BootSplashMode` | `boot_splash_mode` | 开机提示枚举：`0=PABL-FB Executing` 横幅，`1=AOSP 风格 5 秒阻塞状态提示`（`GREEN STATE` / `ORANGE STATE`，仅 `NO_AVB` 生效，AVB2 Passthrough 回退 `0`），`2=不显示`（跳过开机运行横幅与状态提示） |
| `+18 .. +27` | `10 B` | `Reserved[10]` | `reserved[10]` | 结构体内部空闲保留字节（新增 1 字节开关/枚举首选此处） |
| `+28 .. +31` | `4 B` | `Crc32` | `crc32` | 对 `+0 .. +27` 计算的 IEEE CRC32 |

维护注意事项：
- 跨端定义同步偏差：`android_ota/src/common.h` 的 `pabl_misc_cfg_t` 尚未具名展开 `+10 .. +14`（仍归在 `reserved[18]` 中）。当前 `pabl_arm_oneshot_pabl_fd()` 在原记录有效时会整结构体拷贝再改写 `one_shot_action` 并重算 CRC32，不会破坏 UEFI 侧字段；但若原记录为空或损坏，`pabld` 会以全零初始化新建记录。后续在 Android 侧读写这些字段前，应先同步具名定义。
- 对齐陷阱：`MenuKeysDetection.c` 中的 `POST_ABL_MISC_CFG` 未加 `#pragma pack(1)`，当前因前 15 字节后的 `Reserved[13]` 与末尾 `Crc32` 自然对齐至 32 字节（有 `STATIC_ASSERT(sizeof == 32)` 保护）。在 `+15`（奇地址）之后新增字段时，优先使用 `UINT8` 或显式加 `#pragma pack(1)`，避免引入编译器隐式填充破坏布局。
- 校验与重试：UEFI 写路径 `WriteMiscCfgAtOffset()` 固定执行 4 KiB RMW + `FlushBlocks()` + 逐字节回读校验（最多重试 3 次）；`fastboot flash misc` / `fastboot erase misc` 成功后会触发 `ReloadPostAblMiscCfg()`。

### 2. `PABL_UPDATE_HINT`（`misc + 0x2000`，`128 B`，魔数 `'PABU'`）

定义位置：`src_overlay/Platforms/QcomModulePkg/Include/Library/FastbootMenu.h` 与 `android_ota/src/common.h`（均带 1 字节打包与静态断言）。

| 相对偏移 | 大小 | 字段名 | 说明 |
| --- | --- | --- | --- |
| `+0 .. +3` | `4 B` | `Magic` | `0x55424150U`（`'PABU'`） |
| `+4 .. +5` | `2 B` | `StructVersion` | `1U` |
| `+6 .. +7` | `2 B` | `Flags` | `bit0=ENABLED`（`0x0001`），`bit1=MODULE_UPD`（`0x0002`），其余 14 位保留 |
| `+8 .. +11` | `4 B` | `LatestPablVerCode` | 远端最新 PABL-FB 版本号 |
| `+12 .. +15` | `4 B` | `DismissedVerCode` | 用户已忽略提示的最高版本号 |
| `+16 .. +19` | `4 B` | `LatestModVerCode` | 远端最新 OTA Bridge 模块版本号 |
| `+20 .. +23` | `4 B` | `CheckedUnixTime` | 上次检查更新的 Unix 时间戳 |
| `+24 .. +55` | `32 B` | `LatestPablVerName[32]` | 远端最新 PABL-FB 版本名（ASCII，NUL 结尾） |
| `+56 .. +87` | `32 B` | `LatestModVerName[32]` | 远端最新模块版本名（ASCII，NUL 结尾） |
| `+88 .. +123` | `36 B` | `Reserved[36]` | 结构体内部空闲保留字节 |
| `+124 .. +127` | `4 B` | `Crc32` | 对 `+0 .. +123` 计算的 IEEE CRC32 |

### 3. `PABL_RTC_ANCHOR`（`misc + 0x2100`，`64 B`，魔数 `'PABR'`）

定义位置：`src_overlay/Platforms/QcomModulePkg/Include/Library/FastbootMenu.h` 与 `android_ota/src/common.h`。

| 相对偏移 | 大小 | 字段名 | 说明 |
| --- | --- | --- | --- |
| `+0 .. +3` | `4 B` | `Magic` | `0x52424150U`（`'PABR'`） |
| `+4 .. +5` | `2 B` | `StructVersion` | `1U` |
| `+6 .. +7` | `2 B` | `Flags` | `bit0=VALID`（`0x0001`），其余 15 位保留 |
| `+8 .. +11` | `4 B` | `AnchorRtcRaw` | 硬件 `rtc0` 原始秒计数 |
| `+12 .. +15` | `4 B` | `TzOffsetSec` | 本地时区偏移秒数（`-43200 .. +50400`） |
| `+16 .. +23` | `8 B` | `AnchorUtcSec` | 锚点时刻系统 UTC 秒数（>= `1700000000`） |
| `+24 .. +59` | `36 B` | `Reserved[36]` | 结构体内部空闲保留字节 |
| `+60 .. +63` | `4 B` | `Crc32` | 对 `+0 .. +59` 计算的 IEEE CRC32 |

### 4. `PABL_BOOT_VER_STAMP`（`misc + 0x2200`，`64 B`，魔数 `'PABV'`）

定义位置：`src_overlay/Platforms/QcomModulePkg/Include/Library/FastbootMenu.h` 与 `android_ota/src/common.h`。

| 相对偏移 | 大小 | 字段名 | 说明 |
| --- | --- | --- | --- |
| `+0 .. +3` | `4 B` | `Magic` | `0x56424150U`（`'PABV'`） |
| `+4 .. +5` | `2 B` | `StructVersion` | `1U` |
| `+6 .. +7` | `2 B` | `Flags` | `bit0=VALID`（`0x0001`），`bit1=RECOVERY`（`0x0002`），其余 14 位保留 |
| `+8 .. +11` | `4 B` | `VerCode` | 当前启动的 PABL-FB 整数版本号 |
| `+12` | `1 B` | `BootSlot` | 启动槽位：`0=_a`，`1=_b`，`0xFF=无多槽` |
| `+13 .. +15` | `3 B` | `Reserved0[3]` | 结构体内部空闲保留字节（前段） |
| `+16 .. +47` | `32 B` | `VerName[32]` | 当前 PABL-FB 版本名（ASCII，NUL 结尾） |
| `+48 .. +59` | `12 B` | `Reserved[12]` | 结构体内部空闲保留字节（后段） |
| `+60 .. +63` | `4 B` | `Crc32` | 对 `+0 .. +59` 计算的 IEEE CRC32 |

注：`RecordPostAblBootVersionStamp()` 写入前先读取 `0x2200` 逐字节比对，内容未变时跳过写盘以降低 UFS 擦写；Android 侧 `pabld_util.c` 的 `read_misc_boot_ver_stamp()` 直接 `pread(..., 64, 0x2200)` 只读解析。

### 5. `PABL_NO_AVB_VBH_STORE`（`misc + 0x3000`，`1,588 B`，魔数 `'PVH2'`）

定义位置：`src_overlay/Platforms/QcomModulePkg/Include/Library/NoAvbStockVbhRecord.h`（UEFI 与 `pabld` 共用同一头文件，同时兼容读取旧版 `328 B` 单槽 `'PVH1'` 记录并自动升级到内存中的 v2 结构）。

| 相对偏移 | 大小 | 字段名 | 说明 |
| --- | --- | --- | --- |
| `+0 .. +3` | `4 B` | `Magic` | `0x32485650U`（`'PVH2'`） |
| `+4 .. +5` | `2 B` | `Version` | `2U` |
| `+6 .. +7` | `2 B` | `Flags` | `bit0=SLOT_A`（`0x0001`），`bit1=SLOT_B`（`0x0002`）；校验器当前拒绝未知位 |
| `+8 .. +15` | `8 B` | `UpdatedUnixTime` | 最近一次更新时间戳 |
| `+16 .. +799` | `784 B` | `Slots[0]` | `_a` 槽位 `PABL_NO_AVB_VBH_SLOT_RECORD`（含 `4 B` `Reserved0`、摘要、公钥哈希及最多 16 项 `SliceSizes` / `SliceNames[32]`） |
| `+800 .. +1583` | `784 B` | `Slots[1]` | `_b` 槽位 `PABL_NO_AVB_VBH_SLOT_RECORD`（结构同 `Slots[0]`，含 `4 B` `Reserved0`） |
| `+1584 .. +1587` | `4 B` | `Crc32` | 对 `+0 .. +1583` 计算的 IEEE CRC32 |
| `+1588 .. +4095` | `2,508 B` | 块尾未用区（当前锁定） | 见下方独占约束说明，现阶段不可放置其他结构体 |

为何 `0x3634 .. 0x3FFF`（`2,508 B`）当前不能直接复用：
1. 写入端整块清零覆写：`android_ota/src/pabld_misc_ops.c` 中的 `pabld_write_misc_vbh_store_path()` 直接对 4,096 B 缓冲区执行 `memset(blk, 0, sizeof(blk))` 后整扇区写回 `0x3000 .. 0x3FFF`（未做 RMW）；`pabld_clear_misc_vbh_slot_path()` 清除双槽时同样会整 4 KiB 写零。
2. 解析端整块判零：`src_overlay/Platforms/QcomModulePkg/Library/avb/NoAvbStockVbhRecord.c` 中的 `PablNoAvbVbhParseBlock()` 会遍历整个 `PABL_NO_AVB_VBH_MISC_BLOCK_SIZE`（4,096 B）判断是否全零以区分 `EMPTY` 与 `CORRUPT`。若 `PVH2` 尚未写入而 `0x3634 .. 0x3FFF` 存在任意非零字节，解析器会返回 `CORRUPT`（`unrecognized magic`），导致首次安装静态 VBH 兜底（仅在 `NOAVB_VBH_REC_NONE` 时触发）失效。

如需在未来回收该空间：
- 将 `PablNoAvbVbhParseBlock()` 的全零检查窗口收窄至 `sizeof(PABL_NO_AVB_VBH_STORE)`（或预留固定子窗口 `0x3000 .. 0x37FF` = `2,048 B` 供未来 `PVH3` 扩展）；
- 将 `pabld_write_misc_vbh_store_path()` 与 `pabld_clear_misc_vbh_slot_path()` 改为 4 KiB RMW，只改写 `PVH2` 子窗口；
- 完成后即可安全释放 `0x3800 .. 0x3FFF`（`2,048 B`）。

## 代码访问入口速查

| 组件 | 源文件 | 涉及偏移 | 访问方式 |
| --- | --- | --- | --- |
| UEFI 配置 / 菜单 / 启动提示 | `src_overlay/Platforms/QcomModulePkg/Library/BootLib/MenuKeysDetection.c` | `0x0000`、`0x1000`、`0x2000`、`0x2100`、`0x2200` | `0x1000` 读写 RMW；`0x2000`/`0x2100` 只读；`0x2200` 差异写 RMW；`0x0000` 仅日志读与 BCB 写 |
| UEFI 启动早期清理 | `src_overlay/Platforms/QcomModulePkg/Application/LinuxLoader/LinuxLoader.c` | `0x0000` | 清理小米 `--show_version_mismatch` BCB |
| UEFI NO_AVB VBH 读取 | `src_overlay/Platforms/QcomModulePkg/Library/avb/VerifiedBoot.c`、`NoAvbStockVbhRecord.c` | `0x3000` | 只读 4 KiB 块并解析 `PVH2` / `PVH1` |
| UEFI Fastboot 重载 | `src_overlay/Platforms/QcomModulePkg/Library/FastbootLib/FastbootCmds.c` | `0x0000`、`0x1000` | `flash misc` / `erase misc` 后刷新缓存与变量；`oem` 命令经 `MenuKeysDetection.c` 落盘 |
| Android 底层读写封装 | `android_ota/src/misc_hint.c`、`android_ota/src/common.h` | `0x1000`、`0x2000`、`0x2100`、`0x2200` | 全 4 KiB RMW + `fsync` + 回读校验 |
| Android 守护与 CLI 操作 | `android_ota/src/pabld_misc_ops.c`、`pabld_util.c`、`pabld_daemon.c` | `0x1000`、`0x2000`、`0x2100`、`0x2200`、`0x3000` | `0x1000`/`0x2000`/`0x2100` RMW；`0x2200` `pread` 只读；`0x3000` 整 4 KiB 读写 |
| UI 模拟器虚拟存储 | `tools/fastboot_ui_sim/shim/sim_core.c` | `0x0000 .. 0x3FFF` | `gMiscMem[16384]` 内存模拟 `0x1000`/`0x2000`/`0x2100` |
| 宿主机单测与镜像校验 | `android_ota/src/test_misc_hint.c`、`test_pabld_misc_cli.c`、`scripts/verify_rebuilt_images.py` | `0x0000 .. 0xFFFF` | 哨兵字节防串写回归测试与魔数存在性断言 |

## 新增功能空间分配策略与核查清单

为避免碎片化、降低 UFS 扇区擦写次数并保持全机型兼容性，新增持久化字段或结构体时请严格按以下优先级规划空间：

1. 第一优先级：复用现有结构体的内部保留字段与未用标志位（共 `106 B` 保留字节及大量未用 flag 位）
   - 若新增功能属于 PABL-FB 启动/菜单/安全模式开关（1 字节布尔、枚举或小整数），直接放入 `POST_ABL_MISC_CFG.Reserved[10]`（`0x1012 .. 0x101B`），无需额外扇区读写且保持旧版 CRC 校验框架不变。
   - 若新增功能依附于更新提示、RTC 校准、版本戳或双槽 VBH，优先占用对应结构体内的 `Reserved` 字节或保留位，并确保“全零代表默认/关闭”以维持前向兼容。
2. 第二优先级：紧凑分配至 LBA 2（`0x2000 .. 0x2FFF`）或 LBA 1（`0x1000 .. 0x1FFF`）空闲区（立即可用共 `7,904 B`）
   - 跨层通信记录（Android `pabld` 与 UEFI 交互）优先放 LBA 2，按 64 字节边界紧凑排布：优先使用 `0x2300 .. 0x2FFF`（`3,328 B` 连续空间），小型定长结构体（<= 128 B 或 <= 192 B）也可视扩容需求填入 `0x2080 .. 0x20FF` 或 `0x2140 .. 0x21FF` 间隙。
   - 仅由 UEFI Fastboot / 启动流程读写的本地扩展配置优先放 LBA 1 的 `0x1100 .. 0x1FFF`（`3,840 B` 连续空间），保留 `0x1020 .. 0x10FF` 作为 `POST_ABL_MISC_CFG` 缓冲带。
   - 写频隔离原则：高频变更与低频只读数据尽量与同频项聚合在同一 4 KiB LBA 内，避免单次更新跨多个扇区 RMW。
3. 第三优先级：改造 LBA 3（`0x3000 .. 0x3FFF`）释放 `0x3800 .. 0x3FFF`（`2,048 B`）
   - 当 LBA 1 与 LBA 2 空间趋紧时，先完成上文所述 `NoAvbStockVbhRecord.c` 局部判零与 `pabld_misc_ops.c` 4 KiB RMW 改造，预留 `0x3000 .. 0x37FF`（`2,048 B`）给 `PVH2`/`PVH3`，再将 `0x3800 .. 0x3FFF` 纳入通用池。
4. 第四优先级：启用 `0x10000` 及以上高地址扩展尾区（`64 KiB .. PartitionSize`，1 MiB 分区下为 `960 KiB`）
   - 仅适用于单条记录超过 4 KiB 或确需大容量的场景。
   - 启用前必须核查全部已适配机型的原厂 `misc.img` 与 GPT 分区大小，并在 UEFI（`BlkIo->Media->LastBlock`）与 `pabld`（`pabld_get_fd_byte_size()`）两端强制执行越界检查与优雅降级。

### 每次新增或修改 `misc` 布局时的必查清单

- 确认目标偏移不落入 `0x0000 .. 0x0FFF`（BCB / LBA 0）、`0x4000 .. 0x7FFF`（`WIPE_PACKAGE`）或 `0x8000 .. 0xFFFF`（`SYSTEM_SPACE`）。
- 结构体使用显式 `#pragma pack(1)` / `__attribute__((packed))`，带 4 字节 ASCII `Magic`、`StructVersion`、尾部 IEEE `Crc32` 以及 `STATIC_ASSERT` / `_Static_assert` 锁定总大小与 `Crc32` 偏移。
- 读写实现一律执行整 4 KiB LBA 的 Read-Modify-Write（RMW）+ `FlushBlocks` / `fsync` + 写后回读校验，严禁清零同一 LBA 内其他偏移字节。
- 若修改了 `POST_ABL_MISC_CFG`，同步对齐 `MenuKeysDetection.c`、`android_ota/src/common.h` 与 `tools/fastboot_ui_sim/shim/sim_core.c`。
- 补充 `android_ota/src/test_misc_hint.c`（或对应测试）的相邻偏移哨兵字节不串写用例，并在需要时更新 `scripts/verify_rebuilt_images.py` 的魔数校验。
- 同步更新本文档的映射表与空间利用率汇总。
