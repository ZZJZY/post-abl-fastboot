# Redmi Turbo 4 Pro（`sm8735/xiaomi-onyx`）适配说明

[返回 README](../../README.md) | [小米设备适配速查](xiaomi.md) | [新设备适配完整指南](new-device-guide.md) | [平台适配与底层补丁](../platform-adaptation.md)

本文档记录 Redmi Turbo 4 Pro（`onyx`）的 `sm8735/xiaomi-onyx` 设备档案、DXE 补丁、内存映射、固件基线与真机验证状态。

## 状态概览

> [!CAUTION]
> 本机型适配基于单一原厂固件基线与有限真机测试，刷机存在变砖、数据丢失、硬件损坏等风险，因使用本适配代码或镜像造成的一切直接或间接后果均由使用者自行承担。

- 设备档案基于 HyperOS 4 `OS4.0.4.0.XOLCNXM`（Android 17）单一固件基线构建，NO_AVB 所需的旧版 `abl` 取自 HyperOS 3 `OS3.0.11.0.WOLCNXM`（Android 16，bootloader `3.0.306.0`）；仅需刷入 `abl`，无需 `xbl`。
- 已完成验证：`extract_dxe.py` 提取与严格哈希校验通过（64 个原厂 DXE、8 个补丁驱动、73 个 RawFiles 与 Android DTB），`verify_rebuilt_images.py --device-spec sm8735/xiaomi-onyx` 输出 `ALL VERIFICATION CHECKS PASSED.`；真机完成 PABL-FB 菜单启动、尾随内核刷写与尾随引导进入内核、`OS4.0.4.0` 官方系统与基于其底层的 `OS4.0.100.2` 移植包启动、清除数据后默认 GREEN 模式首次进系统（`/data` 解密、KeyMint、多次重启）、`noavb-orange` 模式免清数据解密原 `/data` 完整开机、安装配套 `pabl_ota_bridge` 模块后的全量 OTA（A→B 与 B→A 反向）以及该模块（别名映射、`update_engine` hook、VBH 同步、`ksud_init_boot`、`Full OTA Ready`）。
- 已同步上游最新 `main`（`e3be42b`）并重新干净构建（`v3.1.0 #280` 之后的构建），静态校验通过（`ALL VERIFICATION CHECKS PASSED.`）；早前 `#263` 构建已在真机复测竖屏新版磁贴主菜单、设备信息页、系统「设备解锁状态」显示已锁定、Play Integrity `BASIC` / `DEVICE` / `STRONG` 三项通过。
- 待补测：增量 OTA。

## 硬件与固件基线

| 项目 | 参数 |
| --- | --- |
| 机型 / 代号 / 型号 | Redmi Turbo 4 Pro / `onyx` / `25053RT47C` |
| SoC / 设备配置 / 平台包 | SM8735 / `sm8735/xiaomi-onyx` / `PakalaPkg`（`silicon: Sm8750`） |
| 固件基线 | `OS4.0.4.0.XOLCNXM`（uefi.elf、vendor_boot、Tuna SoC DTB） |
| 显示 | `1280x2772`，控制台 `160x145`，`PcdPablTopSafeAreaPx = 120` 顶部安全区，SMBIOS `Xiaomi` / `Redmi Turbo 4 Pro` / `onyx` |
| 屏幕原始配置 | `Panel_O10U_42_02_0a_amoled_dsc_vid.xml`、`Panel_O10U_36_02_0b_amoled_dsc_vid.xml` |
| UEFI 加载窗口 | `0xFF300000`（`0x00400000`） |
| 输出镜像 | `uefi_onyx_nosb_v4.img`（BootImg v4，pagesize 4096，os_version 15.0.0，2026-10-01） |
| OEM 配置 | `OemPlatformLibXiaomi.inf`，`has_xiaomi_miproduct_noavb_patch: true`，`fastboot_hotkey: vol_up_down`（`SCAN_ESC`），`supports_no_avb: true` |
| 未加载的原厂驱动 | `GlinkDxe`（GUID `7942a7eb-b7d5-4e2e-b908-831e4de55b58` 从 DXE 清单省略），字体使用开源 `FontDxe` |

原厂固件基线哈希：

| 文件 | SHA-256 |
| --- | --- |
| `uefi.elf` | `9421d88d633a50353e88537cc4f5404d5b96b01ba1867b90a8c5e44f4bb07498` |
| `vendor_boot.img` | `f95107c4b01912bd3921ec4224ee4fca90c7fd3d042bc7b31e046917557d154a` |
| Android DTB（`Qualcomm Technologies, Inc. Tuna SoC`） | `1fa1615fe6cfa40c99473cad9ff562a5a6eea7b30836e48a4cb75a1494e0bd35` |

## 新增文件

- `config/devices/sm8735/xiaomi-onyx.json`：设备声明档案。
- `src_overlay/Platforms/PakalaPkg/Device/xiaomi-onyx/`：
  - `DXE.dsc.inc`（65 个组件）、`DXE.inc`（65 条 INF + 72 个去重 RawFiles，连同 `uefiplat.cfg` 共 73 项）、`APRIORI.inc`（89 行）
  - `Defines.dsc.inc`（`OEM_PLATFORM_LIB_INF = QcomModulePkg/Library/OemPlatformLib/OemPlatformLibXiaomi.inf`）
  - `PcdsFixedAtBuild.dsc.inc`（GIC `0x17100000` / `0x17180000`、ITS `0x17140000`、SM8735、`1280x2772`、`PcdABLProduct = onyx`、`PcdBootHwWdogGuard = TRUE`、`PcdPablNoAvbSupported = TRUE` 等）
  - `Library/PlatformMemoryMapLib/`、`Library/PlatformConfigurationMapLib/`
  - `ACPI/DSDT.aml`（36 字节开源桩）、`DeviceTreeBlob/Linux/linux-onyx.dtb`（72 字节桩）

## Post-ABL DXE 补丁（8 个驱动）

补丁偏移、字节与打补丁后 SHA-256 均锁定在 `config/devices/sm8735/xiaomi-onyx.json` 的 `verify.dxe_binary_patches` 与 `firmware_extract.patched_dxe_sha256` 中，提取阶段由 `scripts/extract_dxe.py` 严格校验（含 `.reloc` 重定位碰撞检查）：

- `ClockDxe.efi`（`@0x04200 -> 13000014`）：跳过 `Clock_DriverInit` 末尾的二次时钟重初始化循环，作用于 `OS4.0.4.0.XOLCNXM` 上的对应函数（与 `dada` 的 `@0x040E4` 为同一处逻辑）。
- `SPMIDxe.efi`（`@0x0157C -> 00008052c0035fd6`、`@0x02DC0 -> 00008052c0035fd6`）：拦截 SPMI 写路径并跳过 Post-ABL 二次初始化。
- `QcomWDogDxe.efi`（`@0x02450 -> 00008052c0035fd6`）：跳过二次看门狗初始化。
- `UFSDxe.efi`（`@0x0AFA8 -> 210080d2fe050094`、`@0x12050 -> e00313aa0100805254fcff9703000014`、`@0x1BCCC -> 00008052c0035fd6`）：保留原厂 ABL 初始化好的 UFS 控制器状态并跳过二次 IOMMU / UFS 初始化。
- `UsbConfigDxe.efi`（`@0x03FE4 -> 6e000014`、`@0x04BF8 -> 09000014`）：跳过二次 USB IOMMU 绑定并在 `ExitBootServices` 时保留 USB0 控制器状态。
- `EXFG.efi`（`@0x01828 -> 0b000014`）：在 `ExFg_Init` 中跳过电荷泵 I2C 写初始化序列，只保留只读 I2C 遥测查询。
- `PmicDxe.efi`（`@0x16B34 -> 00008052c0035fd6`、`@0x207DC -> 00008052c0035fd6`、`@0x18110` 176 字节 AArch64 跳板）：跳过二次 PMIC 初始化并对 SPMI 长写包装函数实施写保护；跳板将 `pm_chg_get_vbatt` 重定向到只读 `EXFG` 协议的 `EFI_GetOneVbat`，绑定 `gBS` 槽位 `0x3C740`、`gEfiExFgProtocolGuid` `0x36268` 与 `.data` 缓存槽位 `0x40FF8`。
- `QcomChargerDxeLA.efi`（`@0x0DD00 -> e0031faa`、`@0x0DD08 -> 22038052`）：跳过 `BATT_THERM` ADC 查询并固定返回 25 °C。

> [!CAUTION]
> 未经对 `OS4.0.4.0.XOLCNXM` 原厂 `uefi.elf` 重新逆向验证前，严禁跨版本套用上述 `SPMIDxe`、`PmicDxe`、`EXFG` 或 `QcomChargerDxeLA` 补丁偏移，错误的 PMIC / SPMI 寄存器或 I2C 电荷泵写操作可能导致供电异常或永久损坏硬件。`QcomChargerDxeLA` 补丁使 UEFI 阶段无法感知真实电池温度，请勿在高温、低温、散热不良或无人值守状态下长时间停留在 PABL-FB 界面连接电源充电。

## 内存映射校验（`PlatformMemoryMapLib`）

`verify_rebuilt_images.py` 按 `verify.memory_map_checks` 校验以下 9 个区域：

| 区域 | 起始地址 / 大小 |
| --- | --- |
| Global SYNC | `0x82600000` / `0x00100000` |
| Qcom Ramoops | `0xA3500000` / `0x00400000` |
| FD Reserved I | `0xA7000000` / `0x00400000` |
| UEFI Stack | `0xA760D000` / `0x00040000` |
| Display Demura | `0xB81C0000` / `0x02C80000` |
| DXE Heap | `0xBAE40000` / `0x1D1C0000` |
| Kernel Log | `0xF3000000` / `0x00200000` |
| Display Reserved | `0xFC800000` / `0x02B00000` |
| UEFI FD | `0xFF300000` / `0x00400000` |

`PlatformConfigurationMapLib` 配置 `DloadCookieAddr = 0x01FD9000`。

## NO_AVB 静态 VBH 兜底（`no_avb_vbh`）

首次安装且 `misc + 0x3000` 尚无 `PVH2` 记录时，使用由 `OS4.0.4.0.XOLCNXM` 原厂链计算的静态基线：

- `vbmeta_chain_size`: `18432`（`vbmeta` 10176 + `boot` 2368 + `recovery` 2240 + `vbmeta_system` 3648）
- `os_version`: `245760`（15.0.0），`security_patch`: `2474`（2026-10）
- `digest_sha256`: `c20cd664c5ac8c7724b476ffe692c5afc8393fc15cfc77f85c4ebc630bc420db`

手动更换固件版本后需通过 `pabld capture-vbh` 将新原厂链写入 `PVH2` 记录，或重新生成该静态兜底。

## GPT 与旧版引导组件

旧版 `abl`（取自 `OS3.0.11.0.WOLCNXM`，用于让原厂 ABL 进入 NO_AVB 分支；仅需刷入 `abl`，无需刷 `xbl`）：

| 文件 | SHA-256 |
| --- | --- |
| `abl.elf` | `f73791ec0d8c1c1207e7cb4284ed3f8cb20744b4f95d066efd6c72b4d652a18d` |

槽位 `a` 的零空洞更名 GPT（由 `OS4.0.4.0.XOLCNXM` 的 `gpt_main4.bin` 生成）：

```bash
python3 scripts/gpt_tool.py patch <OS4.0.4.0.XOLCNXM>/images/gpt_main4.bin \
  --mode noavb-rename --slot a --fastboot-both --out-dir out/gpt_onyx
```

- `out/gpt_onyx/Fastboot_GPT_both4_A.bin`：45056 字节，`sha256 = 5cfcf5842d300d6efdb2010da22c3da59aab1f641d600d6de0f598329796ecc0`，用于原厂 Fastboot `fastboot flash partition:4` 或 EDL 写入 LUN4 PrimaryGPT；`gpt_tool.py verify` 校验通过。
- 更名内容：`vbmeta_a -> xbmeta_a`（设回非活动 TypeGUID）、`pvmfw_a -> qvmfw_a`、`pvmfw_b -> qvmfw_b`；`vbmeta_b` 保持原名与分区表项不变（跨槽 NO_AVB 时 `ShouldStripFirstStageAvb()` 已覆盖仅 `vbmeta_a` 缺失的情形）。
- `out/gpt_onyx/NoAvb_GPT_main4_A.bin` 为中间产物，不能脱离配套 `gpt_backup4` 与 `patch4_disk.xml` 直接单独刷入。

尾随内核校验（以 `OS4.0.4.0.XOLCNXM` 的 `boot.img` 为例）：BootImg v4，kernel 36,801,024 字节，无 ramdisk，尾部紧凑 AVB0 VBMeta（2368 字节）与 `AVBf` footer；`ValidateAndPlanTrailingBootImage()` 判定为可无损紧凑存储（`orig 0x231e000 + vbmeta 0x940 + footer 64 = 36,825,472` 字节），写入尾随区起始 `0x800000`，并保留紧凑 AVB 元数据供 NO_AVB KeyMint 读取公钥与 VBH。

## 刷入与启动流程要点

1. 确认当前活动槽位为槽位 A：原厂 Fastboot 下 `fastboot getvar current-slot` 应为 `a`；若为 `b`，不要在原厂 Fastboot 下直接 `fastboot --set-active=a` 切槽（小米平台直接切槽容易黑砖），请通过系统 OTA 或完整线刷官方固件把设备刷成 A 槽（官方线刷脚本末尾自带 `set_active a`）。本机型的 GPT 更名与旧版 `abl` 流程均按槽位 `a` 适配（如使用槽位 `b` 需以 `--slot b` 重新生成 GPT 并相应刷入）。
2. 刷入旧版 `abl`（`OS3.0.11.0.WOLCNXM` 的 `abl.elf`）与修补后的分区表 `Fastboot_GPT_both4_A.bin`（原厂 Fastboot 的 `fastboot flash abl` / `fastboot flash partition:4`，或 EDL 写入对应分区），无需刷 `xbl`。
3. 刷入 PABL-FB：将 `uefi_onyx_nosb_v4.img` 写入 `boot_a`（`fastboot flash boot <uefi_onyx_nosb_v4.img>` 或 EDL）。
4. 刷入尾随内核：重启进入 PABL-FB 菜单并接受首次许可协议，在 PABL-FB 的 fastboot 下执行 `fastboot flash boot <boot.img>`（等价 `kernel_boot`，自动解析活动槽位）。更新 PABL-FB 前段使用 `fastboot flash pabl_fb <uefi_onyx_nosb_v4.img>`，不会触碰尾随内核。
5. 切换默认启动目标：`fastboot oem set-primary-boot <android|esp|pabl>`，或菜单 `Toggle Primary Boot OS`（循环顺序 `Post-ABL Fastboot -> UEFI ESP -> Android (Trailing Boot)`）。立即引导 Android 使用 `fastboot oem boot-android`。
6. 默认 NO_AVB 模式下，PABL-FB 向 KeyMint 传入 `GREEN / Locked` 与原厂 VBH 链上下文，并向 bootconfig 写入 `verifiedbootstate=green`、`vbmeta.device_state=locked` 等属性；硬件实际解锁状态不变。若原 `/data` 是在解锁态（ORANGE）下初始化的，默认模式会在解密阶段失败并重启进入 recovery；此时可开启 `fastboot oem noavb-orange 1`（需解锁且 DeviceInfo 有效，并在设备端确认）以 ORANGE 上下文引导，实测可免清数据直接进系统；也可以 `fastboot -w` 清除 `metadata` / `userdata` 后重新 `fastboot oem boot-android`。当活动槽顶层 vbmeta（`xbmeta_a`）带 `VERIFICATION_DISABLED` 标志时，bootconfig 按 AOSP libavb 规范仅写入 `verifiedbootstate` 与 `keymaster`，不写入 `vbmeta.*` / `veritymode*`。
7. 默认目标为 Android 时重新进入 PABL-FB：开机过程中同时按住音量加 + 音量减。已安装 `pabl_ota_bridge` 时也可在 Android 内执行 `adb reboot pabl`。
8. 系统 OTA（全量 / 增量）需要安装配套 `pabl_ota_bridge` 模块后才能生效（模块构建与安装见 [README](../../README.md)）。

## 已知日志说明

在 `logfs` 中可见以下重复日志，均属无害的上游基线行为，不影响启动与刷机，无需处理：

- `Failed to get boot device type, Not Found`：上游 `QcomModulePkg/Application/LinuxLoader/LinuxLoader.c` 的 `GetBootDeviceType()` 通过 `gRT->GetVariable(L"SharedImemBootCfgVal", &gQcomTokenSpaceGuid, ...)` 读取高通 UEFI 变量失败（`EFI_NOT_FOUND`）。该值仅用于判断是否网络启动（`EFI_EMMC_NETWORK_FLASH_TYPE = 14`）；失败时 `BootDeviceType` 保持 `EFI_MAX_FLASH_TYPE`，随后 `CheckRootDeviceType()` 回退到 `gEfiMemCardInfoProtocolGuid` 读取到 `UFS`，功能正常。由于失败结果未缓存，每次 `CheckRootDeviceType()` 调用都会重试并打印一次，Fastboot 命令与菜单操作时因此重复出现。
- `Failed to get Shared IMEM base, Not Found`：上游 `BootStats.c` 的启动耗时统计尝试读取 `Shared_IMEM_Base` 变量失败后直接返回，仅影响时间统计，不影响引导。

两条日志均来自上游 `QcomModulePkg` 基线（上游提交 `974838f` 升级到 CLO `KERNEL.PLATFORM.4.0.r1-15000-kernel.0` 时带入），onyx 适配未修改相关代码；如后续上游缓存失败查询或降低日志级别，同步主线后会自动消失。

## 验证记录

- 提取：`Extracted 64 stock DXEs (8 patched strictly by config) + 73 RawFiles + verified DTB`。
- 构建：WSL2（Ubuntu 26.04，LLVM 14.0.6，Python 3.11.18，`build.sh --target sm8735/xiaomi-onyx`）干净构建成功。`v3.1.0` 主干重新构建产物为 `v3.1.0 #244`（`uefi_onyx_nosb_v4.img`，2,686,976 字节，sha256 `e3b9959f54b6d053ba5bf71562dced4b6233446f22fe6e8bd772a01880db2c76`）；同步上游 `main`（`4651457`）后重新构建产物为 `v3.1.0 #263`（2,695,168 字节，sha256 `f2df004dae484efbc21320f161278b718a0ff4a8c8f78e4e10f5cf46d8479ae9`），均已真机复测通过；其余实机记录基于此前的 `v3.0.0 #236` 构建。构建输出的镜像 BootImg v4 头 cmdline 含 `pabl_fb.device=sm8735/xiaomi-onyx` 与别名列表。
- 静态校验：`verify_rebuilt_images.py --device-spec sm8735/xiaomi-onyx` 输出 `ALL VERIFICATION CHECKS PASSED.`（含 EXFG / FontDxe / PmicDxe / QcomChargerDxeLA 必需项、Panel RawFiles、8 个补丁后哈希、9 个内存映射区域与 SMBIOS 断言）；`init_boot` 的 `/init` 中已核对存在 `InjectMiProductMountEntries` 与 `0x0004D401` 指令对。
- 真机：按安装步骤先切到槽位 A，刷入修补后的分区表与旧版 `abl`，再刷入 PABL-FB 后成功启动菜单；尾随内核刷入成功并引导进入内核；默认 GREEN 模式下解锁态加密的 `/data` 解密失败落回 recovery；改用 `noavb-orange` 后无需清除数据，`vold` 正常解密并挂载 `/data`、`boot_completed` 约 20s 完成。`pabl_ota_bridge` 模块在真机运行正常：更名分区别名（`xbmeta_a` / `qvmfw_a` / `qvmfw_b`）建立、`update_engine` 瞬态 hook 成功、VBH 记录 `live_match=YES`、`boot_a` / `init_boot_a` RO shadow 就绪；`stock/slot_a/abl` 与 `xbl` 基线缺失，增量 OTA 待补基线。
- 真机（默认 GREEN 清数据首次启动）：清除 `metadata` / `userdata` 后默认模式首次开机成功，`/proc/bootconfig` 为 `verifiedbootstate=green`、`keymaster=1`（无 `vbmeta.*` / `veritymode` 行），`/data` 正常解密挂载，KeyMint / 锁屏正常，多次重启稳定；重刷后的新系统中 `pabl_ota_bridge` 模块运行正常（`alias-map(3)`、`UpdateEngine Hook ACTIVE`、`Full OTA Ready: READY`），`Incr OTA Ready` 待导入原厂 `abl` / `xbl` 基线。
- 真机（系统兼容与全量 OTA）：`OS4.0.4.0` 官方系统与基于其底层的 `OS4.0.100.2` 移植包均可正常启动，日常使用（含 Google 服务与 Play Integrity 检查）正常；Play Integrity `BASIC` / `DEVICE` / `STRONG` 三项通过；在安装配套 `pabl_ota_bridge` 模块后，经系统更新执行全量 OTA（A→B 与 B→A 反向），`pabl_ota_bridge` 接管 `update_engine` 并完成迁移，重启后活动槽正确切换到目标槽位且正常进入系统，用户数据与 Root 保留。

## 实机照片

PABL-FB `v3.1.0`（`#263`，`4651457`）竖屏新 UI 与 `OS4.0.4.0` 官方系统验证：

<p>
  <img src="../assets/xiaomi-onyx-pabl-fb-portrait.jpg" alt="PABL-FB v3.1.0 竖屏主菜单" height="320">
  <img src="../assets/xiaomi-onyx-device-info.jpg" alt="PABL-FB v3.1.0 设备信息页" height="320">
</p>

<p>
  <img src="../assets/xiaomi-onyx-about-os4.jpg" alt="OS4.0.4.0 关于本机与 Play Integrity 弹窗" height="320">
  <img src="../assets/xiaomi-onyx-locked-status.jpg" alt="设备解锁状态：当前设备已锁定" height="320">
  <img src="../assets/xiaomi-onyx-play-integrity.jpg" alt="Play Integrity：BASIC / DEVICE / STRONG" height="320">
</p>

HyperOS 4.0.100.2 移植包（基于 `OS4.0.4.0.XOLCNXM`，槽位 A）、Key Attestation 与配套 `pabl_ota_bridge` 状态：

<p>
  <img src="../assets/xiaomi-onyx-about.jpg" alt="HyperOS 4.0.100.2 关于本机页面" height="320">
  <img src="../assets/xiaomi-onyx-key-attestation.jpg" alt="Key Attestation 检查与 Root 环境" height="320">
  <img src="../assets/xiaomi-onyx-ota-bridge-status.jpg" alt="pabl_ota_bridge 运行状态与诊断" height="320">
  <img src="../assets/xiaomi-onyx-ota-bridge-webui.jpg" alt="pabl_ota_bridge WebUI 设备与版本状态" height="320">
</p>
