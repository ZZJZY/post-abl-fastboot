# Redmi K80（`sm8650/xiaomi-zorn`）适配说明

[返回 README](../../README.md) | [小米设备适配速查](xiaomi.md) | [新设备适配完整指南](new-device-guide.md) | [平台适配与底层补丁](../platform-adaptation.md)

本文档记录 Redmi K80（`zorn`）的 `sm8650/xiaomi-zorn` 设备档案、平台包、DXE 补丁、内存映射、固件基线与静态验证状态。

## 状态概览

> [!CAUTION]
> 本适配仅作为个人代码的云端备份，尚未经过任何实机测试，仅完成过 WSL2 干净构建与静态校验。刷机存在变砖、数据丢失、硬件损坏等风险，因使用本适配代码或镜像造成的一切直接或间接后果均由使用者自行承担，刷入自担风险。

- 基于单一原厂固件基线 `OS4.0.3.0.XOKCNXM`（Android 17）构建，新建 SM8650 平台包 `LanaiPkg`（`silicon: Sm8650`）。
- NO_AVB 所需的旧版零售 `abl` 取自 `OS3.0.9.0.WOKCNXM`（Android 16，中国大陆正式版卡刷包中最后一个含 `NoAVBLoadReqImage` 路径的版本；从 `OS3.0.302.0.WOKCNXM` 起该路径被移除）；仅需刷入 `abl`，无需 `xbl`。
- 已验证（仅静态）：`extract_dxe.py` 提取与严格哈希校验通过（62 个原厂 DXE、7 个补丁驱动、72 个 RawFiles 与 Android DTB）；同步上游 `main`（`58086af`）后干净构建成功（`v3.1.0 #282`）且 `verify_rebuilt_images.py --device-spec sm8650/xiaomi-zorn` 输出 `ALL VERIFICATION CHECKS PASSED.`。
- 完全未实机验证：菜单显示、USB Fastboot、尾随引导、NO_AVB VBH、`PmicDxe` 电压重定向、内存窗口、旧版 `abl` + 新 `xbl` 组合等。

## 硬件与固件基线

| 项目 | 参数 |
| --- | --- |
| 机型 / 代号 / 型号 | Redmi K80 / `zorn` / `24117RK2CC` |
| SoC / 设备配置 / 平台包 | SM8650 / `sm8650/xiaomi-zorn` / `LanaiPkg`（`silicon: Sm8650`，`QcomPkg` 种子取自 `Silicon/QC/Sm8850/QcomPkg` 并以 `Silicon/QC/Sm8650/QcomPkg/QcomPkg.dsc.inc` 覆盖） |
| 固件基线 | `OS4.0.3.0.XOKCNXM`（uefi.elf、vendor_boot、`Qualcomm Technologies, Inc. Pineapple v2 SoC` DTB） |
| 显示 | `1440x3200`，控制台 `180x168`，`PcdPablTopSafeAreaPx = 120` 顶部安全区，SMBIOS `Xiaomi` / `Redmi K80` / `zorn` |
| 屏幕原始配置 | `Panel_O11_42_02_0a_amoled_dsc_cmd.xml`、`Panel_O11_42_02_0b_amoled_dsc_cmd.xml` |
| UEFI 加载窗口 | `0xFF400000`（`0x00400000`） |
| 输出镜像 | `uefi_zorn_nosb_v4.img`（BootImg v4，pagesize 4096，os_version 14.0.0，2026-10-01） |
| OEM 配置 | `OemPlatformLibXiaomi.inf`，`has_xiaomi_miproduct_noavb_patch: true`，`fastboot_hotkey: vol_up_down`（`SCAN_ESC`），`supports_no_avb: true` |
| 未加载的原厂驱动 | `GlinkDxe`（GUID `7942a7eb-b7d5-4e2e-b908-831e4de55b58` 从 DXE 清单省略），字体使用开源 `FontDxe`；本基线不含 `QupDxe` 与 `EXFG` |

原厂固件基线哈希：

| 文件 | SHA-256 |
| --- | --- |
| `uefi.elf` | `32d132d28c9885df5a5793d4200f282c153dfebd841c4e5ee33ee621a157ef10` |
| `vendor_boot.img` | `88a64734feb09f1c1fe99447a32942b2860a398b769e23eec58efea1264d1fce` |
| Android DTB（`Qualcomm Technologies, Inc. Pineapple v2 SoC`） | `451d15ec5932f66ff21728fb128e741fefb59c795730bdb31e2ceceb9e40b231` |

## 新增文件

- `config/devices/sm8650/xiaomi-zorn.json`：设备声明档案。
- `src_overlay/Platforms/LanaiPkg/`：SM8650 平台包
  - `LanaiNoSb.dsc`、`Lanai.dsc`、`Lanai.fdf`（`[FD.SM8650_EFI]`，基址 `0xFF400000`，`0x00400000`）、`LanaiPkg.dec`、`PlatformBuild*.py`（`SiliconName = Sm8650`、`PlatformName = Lanai`）
  - `Library/SecProtocolFinderLib/`（日志前缀 `LanaiSecFinder`）
  - `Include/ACPI.inc`、`Include/FDT.inc`、`Include/ACPI/*.aml`、`Include/Resources/RegulatoryLogos.png`
- `src_overlay/Platforms/LanaiPkg/Device/xiaomi-zorn/`：
  - `DXE.dsc.inc`（63 个组件：62 个原厂 DXE + 开源 `FontDxe`）、`DXE.inc`（63 条 INF + 71 个去重 RawFiles，连同 `uefiplat.cfg` 共 72 项）、`APRIORI.inc`（84 条 INF）
  - `Defines.dsc.inc`（`OEM_PLATFORM_LIB_INF = QcomModulePkg/Library/OemPlatformLib/OemPlatformLibXiaomi.inf`）
  - `PcdsFixedAtBuild.dsc.inc`（`1440x3200`、`PcdPablTopSafeAreaPx = 120`、`PcdABLProduct = zorn`、`PcdBootHwWdogGuard = TRUE`、`PcdPablNoAvbSupported = TRUE` 等）
  - `Library/PlatformMemoryMapLib/`、`Library/PlatformConfigurationMapLib/`
  - `ACPI/DSDT.aml`（36 字节开源桩）、`DeviceTreeBlob/Linux/linux-zorn.dtb`（72 字节桩）
- `src_overlay/Silicon/QC/Sm8650/QcomPkg/QcomPkg.dsc.inc`：GIC `0x17100000` / GICR `0x17180000` / ITS `0x17140000`、`PcdSystemMemoryBase = 0x80000000`、`PcdCpuVectorBaseAddress = 0xA7600000`、PrePi 栈 `0xA760D000` / `0x00040000`、UART `0x00A9C000`、`Snapdragon (TM) 8 Gen 3` / `SM8650`、8 核 2 簇。
- `src_overlay/build_cfg/sm8650.json`：PostBuild boot 打包配置。
- `config/devices/qcom_dxe_guids.json`：新增 `by_package.LanaiPkg`（`FvUtilsDxe` / `ShmBridgeDxeLA` / `VerifiedBootDxe`，与 `PakalaPkg` 一致）。

## Post-ABL DXE 补丁（7 个驱动）

补丁偏移、字节与打补丁后 SHA-256 均锁定在 `config/devices/sm8650/xiaomi-zorn.json` 的 `verify.dxe_binary_patches` 与 `firmware_extract.patched_dxe_sha256` 中，提取阶段由 `scripts/extract_dxe.py` 严格校验（含 `.reloc` 重定位碰撞检查，全部无碰撞）：

- `ClockDxe.efi`（`@0x07D3C -> 00008052`）：将 `Clock_InitCESTA` 调用替换为 `mov w0, #0`，跳过二次时钟重初始化失败分支。
- `SPMIDxe.efi`（`@0x0154C -> 00008052c0035fd6`、`@0x02E58 -> 00008052c0035fd6`）：拦截 SPMI 写路径并跳过 Post-ABL 二次初始化。
- `QcomWDogDxe.efi`（`@0x022A4 -> 00008052c0035fd6`）：跳过二次看门狗初始化。
- `UFSDxe.efi`（`@0x0B008 -> 210080d2db060094`、`@0x12164 -> 06000014`、`@0x1A4B0 -> 00008052c0035fd6`）：保留原厂 ABL 初始化好的 UFS 控制器状态并跳过二次 IOMMU / UFS 初始化。
- `UsbConfigDxe.efi`（`@0x041E8 -> 96000014`、`@0x0561C -> 0d000014`）：跳过二次 USB IOMMU 绑定并在 `ExitBootServices` 时保留 USB0 控制器状态。
- `PmicDxe.efi`（`@0x143EC -> 00008052c0035fd6`、`@0x1DAB4 -> 00008052c0035fd6`、`@0x191D4 -> a8000014`）：跳过二次 PMIC 初始化并对 SPMI 长写包装函数实施写保护；`pm_chg_get_vbatt`（原 VADC 采样路径）经 4 字节分支重定向至同驱动内的只读 QBG `ACC0` / `ACC1` `pon_ocv` 电压估算函数（`0x19474`，仅使用只读 SPMI 读与 PMIC 电池信息协议，输出 mV）。本基线无 `EXFG` 驱动，因此未采用 `warsaw` / `onyx` 的 176 字节跳板。
- `QcomChargerDxeLA.efi`（`@0x0F00C -> e0031faa`、`@0x0F014 -> 22038052`）：跳过 `BATT_THERM` ADC 查询并固定返回 `25` °C。

> [!CAUTION]
> 未经对 `OS4.0.3.0.XOKCNXM` 原厂 `uefi.elf` 重新逆向验证前，严禁跨版本套用上述 `SPMIDxe`、`PmicDxe` 或 `QcomChargerDxeLA` 补丁偏移，错误的 PMIC / SPMI 寄存器写操作可能导致供电异常或永久损坏硬件。`QcomChargerDxeLA` 补丁使 UEFI 阶段无法感知真实电池温度，请勿在高温、低温、散热不良或无人值守状态下长时间停留在 PABL-FB 界面连接电源充电。

## 内存映射校验（`PlatformMemoryMapLib`）

内存映射取自 `OS4.0.3.0.XOKCNXM` 的 `xbl_config` memorymap 与 vendor_boot DTB 保留区（`NOMAP`、`RSRV0`、`XBL DT`、`Minidump`、`AOP`、`UEFI Log`、`SMEM`、`PvmFw`、`Global SYNC`、`XBL Ramdump`、`PIL Reserved`、`Display Demura`、`DBI Dump`、`FD Reserved I/II`、`CPU Vectors`、`Info Blk`、`MMU PageTables`、`Log Buffer`、`UEFI Stack`、`SEC Heap`、`Sched Heap`、`FV Region`、`UEFI RESV`、`Kernel`、`DXE Heap`、`Display Reserved`、`Kernel Log`、`HWFence Shmem`、`UEFI FD` 以及 IMEM / 外设寄存器区）。`verify_rebuilt_images.py` 按 `verify.memory_map_checks` 校验以下 9 个区域：

| 区域 | 起始地址 / 大小 |
| --- | --- |
| Global SYNC | `0x82600000` / `0x00100000` |
| FD Reserved I | `0xA7000000` / `0x00400000` |
| UEFI Stack | `0xA760D000` / `0x00040000` |
| Display Demura | `0xA3600000` / `0x02B00000` |
| DXE Heap | `0xB8000000` / `0x1BA00000` |
| Display Reserved | `0xFC400000` / `0x02B00000` |
| Kernel Log | `0xFEF00000` / `0x00200000` |
| HWFence Shmem | `0xFF100000` / `0x002DD000` |
| UEFI FD | `0xFF400000` / `0x00400000` |

`PlatformConfigurationMapLib` 配置 `DloadCookieAddr = 0x01FD9000`。其中 `Kernel Log`（位于 `Display Reserved` 末尾 `0xFEF00000` 与 `HWFence Shmem` 起始 `0xFF100000` 之间的 2 MiB 空隙）与 `UEFI FD` 窗口（`HWFence Shmem` 末尾 `0xFF3DD000` 与 `llcc_lpi_region` 起始 `0xFF800000` 之间的 4 MiB 空隙）为按新固件内存分布规划的空闲区间，尚未实机验证。

## NO_AVB 静态 VBH 兜底（`no_avb_vbh`）

首次安装且 `misc + 0x3000` 尚无 `PVH2` 记录时，使用由 `OS4.0.3.0.XOKCNXM` 原厂链计算的静态基线：

- `vbmeta_chain_size`: `13504`（`vbmeta` 7424 + `boot` 1728 + `recovery` 1472 + `vbmeta_system` 2880）
- `os_version`: `229376`（14.0.0），`security_patch`: `2474`（2026-10）
- `digest_sha256`: `9965cef18587994fc38bd8c8a467f0770b3dc82f483a1918ec90a2333ef01404`

手动更换固件版本后需通过 `pabld capture-vbh` 将新原厂链写入 `PVH2` 记录，或重新生成该静态兜底。

## GPT 与旧版引导组件

旧版零售 `abl`（取自 `OS3.0.9.0.WOKCNXM`，中国大陆正式版 39 个卡刷包中最后一个含 NO_AVB 路径 `NoAVBLoadReqImage` 的版本；`OS3.0.302.0.WOKCNXM` 起移除）：

| 文件 | SHA-256 |
| --- | --- |
| `OS3.0.9.0.WOKCNXM` `abl.elf`（307000 字节，去除 OTA `abl.img` 尾部 0 填充后） | `c0631b34f26cc1c825eaf2be9664d3a14b06ccb727ba94807250d4641af7fc65` |
| `OS3.0.9.0.WOKCNXM` OTA `abl.img`（307200 字节，sha256） | `2ba0da266d99685b01e5e1c499b66e68448969fa846bff4257e28a06b70a1c23` |
| `OS3.0.302.0.WOKCNXM` `abl.elf`（第一个移除 NO_AVB 的版本） | `8eab9372744eb48e16fdbbbe29a7adca63bdce0924427030718ac32175b86ed3` |
| `OS4.0.3.0.XOKCNXM` `abl.elf`（当前基线，无 NO_AVB） | `177f22c446cd8af9d8df13f21f5759d132a195c227c492e974b77a9178df7306` |

槽位 `a` 的零空洞更名 GPT（由 `OS4.0.3.0.XOKCNXM` 的 `gpt_main4.bin` 生成）：

```bash
python3 scripts/gpt_tool.py patch <OS4.0.3.0.XOKCNXM>/images/gpt_main4.bin \
  --mode noavb-rename --slot a --fastboot-both --out-dir out/gpt_zorn
```

- `out/gpt_zorn/Fastboot_GPT_both4_A.bin`：45056 字节，`sha256 = 75cd206569d6c7531af11a5ab9c5044a2e8df9bccc4ca6a9b8c99c6c7e659fcc`，用于原厂 Fastboot `fastboot flash partition:4` 或 EDL 写入 LUN4 PrimaryGPT；`gpt_tool.py verify` 校验通过。
- 更名内容：仅 `vbmeta_a -> xbmeta_a`（设回非活动 TypeGUID）；Zorn 原厂 GPT 不存在 `pvmfw` 分区，`vbmeta_b` 保持原名与分区表项不变。
- `out/gpt_zorn/NoAvb_GPT_main4_A.bin` 为中间产物，不能脱离配套 `gpt_backup4` 与 `patch4_disk.xml` 直接单独刷入。
- 不要混用第三方一键解锁工具附带的分区表（其将 `vbmeta` 更名为 `sbxiaomi`）或工程版 `abl`。

## 刷入与启动流程要点

> [!CAUTION]
> 以下流程改编自 onyx 适配文档与上游通用说明，未在 zorn 真机上验证过，刷入自担风险。

1. 确认当前活动槽位为槽位 A（`fastboot getvar current-slot` 应为 `a`）；若为 `b`，请先通过官方完整线刷恢复 A 槽，不要在原厂 Fastboot 直接切槽。
2. 刷入旧版 `abl`（`OS3.0.9.0.WOKCNXM` 的 `abl.elf`）与修补后的分区表 `Fastboot_GPT_both4_A.bin`（原厂 Fastboot 的 `fastboot flash abl` / `fastboot flash partition:4`，或 EDL 写入对应分区），无需刷 `xbl`。
3. 刷入 PABL-FB：将 `uefi_zorn_nosb_v4.img` 写入 `boot_a`。更新 PABL-FB 前段使用 `fastboot flash pabl_fb <uefi_zorn_nosb_v4.img>`，不会触碰尾随内核。
4. 刷入尾随内核：进入 PABL-FB 后在其 fastboot 下执行 `fastboot flash boot <boot.img>`（等价 `kernel_boot`）。
5. 默认 NO_AVB 模式的 GREEN / `noavb-orange` 行为、`fastboot oem set-primary-boot` 与音量加 + 音量减热键与其他小米 NO_AVB 机型一致，详见 [小米设备适配速查](xiaomi.md)。

## 验证记录

- 提取：`Extracted 62 stock DXEs (7 patched strictly by config) + 72 RawFiles + verified DTB for sm8650/xiaomi-zorn (OS4.0.3.0.XOKCNXM)`。
- 构建与静态校验：同步上游 `main`（`58086af`）后 WSL2 干净构建成功（`bash scripts/build.sh --target sm8650/xiaomi-zorn --clean`，BootImg v4，`uefi_zorn_nosb_v4.img` 2,674,688 字节，`sha256 = 3c170b3e688eaa2f64703febb8a8971fc329b8ad79f052cede38f090a71a1b73`，`v3.1.0 #282`）；`python3 scripts/verify_rebuilt_images.py --device-spec sm8650/xiaomi-zorn` 输出 `ALL VERIFICATION CHECKS PASSED.`（含 7 个补丁后哈希、72 个 RawFiles、FontDxe / PmicDxe / QcomChargerDxeLA 必需项、APRIORI 顺序、9 个内存映射区域、SMBIOS / 1440x3200 / 120px 顶部安全区断言、DTB SHA 与 NO_AVB VBH 摘要 / 链大小 / 版本门控嵌入校验）。
- 尚未实机验证（全部）：菜单显示与面板初始化、触摸与按键热键、USB Fastboot、尾随内核刷写与 Android 启动、NO_AVB VBH 链、`PmicDxe` QBG `pon_ocv` 只读电压重定向（依赖 QBG 数据就绪与只读 SPMI 读可用）、`Kernel Log` 与 `UEFI FD` 空闲窗口、旧版 `abl`（`OS3.0.9.0.WOKCNXM`）配 `OS4.0.3.0.XOKCNXM` `xbl` / `xbl_config` 的组合、`HWFence Shmem` 区域映射以及 `pabl_ota_bridge` / OTA 流程。首次试机前请先完成关键分区完整备份并优先使用内存引导验证。

### 构建与校验

```powershell
python scripts\extract_dxe.py --device sm8650/xiaomi-zorn --firmware <path_to_zorn_images_OS4.0.3.0.XOKCNXM> --skip-if-cached
```

```bash
bash scripts/build.sh --target sm8650/xiaomi-zorn
```

```powershell
python scripts\verify_rebuilt_images.py --device-spec sm8650/xiaomi-zorn
```
