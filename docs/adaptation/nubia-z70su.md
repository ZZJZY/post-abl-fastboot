# 努比亚 Z70S Ultra 摄影师版（`sm8750/nubia-z70su`）适配说明

[返回 README](../../README.md) | [新设备适配完整指南](new-device-guide.md) | [平台适配与底层补丁](../platform-adaptation.md)

本文档记录努比亚 Z70S Ultra 摄影师版（`NX737J` / `PQ84A02`）的 `sm8750/nubia-z70su` 设备档案、DXE 补丁、内存映射、固件基线与静态验证状态。

## 状态概览

> [!CAUTION]
> 本适配仅作为个人代码的云端备份，尚未经过任何实机测试，仅完成过 WSL2 干净构建与静态校验。刷机存在变砖、数据丢失、硬件损坏等风险，因使用本适配代码或镜像造成的一切直接或间接后果均由使用者自行承担，刷入自担风险。

- 基于单一原厂固件基线 `2.0.8.MR2_2026.7.31-1`（努比亚 9008 线刷救砖包，Android 15）构建，沿用上游 `PakalaPkg`（`silicon: Sm8750`）。
- 原厂 `abl.img` 经 `scripts/check_abl_noavb.py` 初筛满足 NO_AVB 必要条件（`LinuxLoader.efi` 含 UTF-16LE `L"vbmeta_a"` / `L"vbmeta"`，且含 `NoAVBLoadReqImage` 字符串）；必要条件不等于充分条件，未确认是否受 `VBData` 空指针问题影响。
- 已验证（仅静态）：`extract_dxe.py` 提取与严格哈希校验通过（65 个原厂 DXE、7 个补丁驱动、75 个 RawFiles 与 Android DTB）；WSL2 干净构建成功（`v3.1.0 #343`）且 `verify_rebuilt_images.py --device-spec sm8750/nubia-z70su` 输出 `ALL VERIFICATION CHECKS PASSED.`。
- 完全未实机验证：菜单显示、USB Fastboot、尾随引导、NO_AVB VBH、`PmicDxe` 电压重定向、内存窗口、旧版 `abl` + 新 `xbl` 组合等。

## 硬件与固件基线

| 项目 | 参数 |
| --- | --- |
| 机型 / 型号 | 努比亚 Z70S Ultra 摄影师版 / `NX737J` |
| 产品代号 | `PQ84A02`（`ro.product.bootimage.device=PQ84A02`，指纹 `nubia/CN_PQ84A02/PQ84A02:15/AQ3A.240812.002/20260613.142856:user/release-keys`） |
| SoC / 设备配置 / 平台包 | SM8750（`Chip Name : SM8750`，`Chip Ver : 2.0`）/ `sm8750/nubia-z70su` / `PakalaPkg`（`silicon: Sm8750`） |
| 固件基线 | `2.0.8.MR2_2026.7.31-1`（`uefi.img`、`vendor_boot.img`、`Qualcomm Technologies, Inc. Kera SoC` DTB） |
| 显示 | `1216x2688`，控制台 `152x141`，`PcdPablTopSafeAreaPx = 120` 顶部安全区，SMBIOS `Nubia` / `Nubia Z70S Ultra` / `PQ84A02` |
| 屏幕原始配置 | `Panel_zte_bf237_rm692h5_6p8_dev0_dsc_cmd.xml`、`Panel_zte_bf237_rm692h5_6p8_dev1_dsc_cmd.xml`（`logfs` 日志 `bPanelInitialized TRUE pPlatformPanel_szName=bf237_rm692h5_6p8_dev0_dsc_cmd`） |
| UEFI 加载窗口 | `0xFF300000`（`0x00400000`） |
| 输出镜像 | `uefi_z70su_nosb_v4.img`（BootImg v4，pagesize 4096，os_version 15.0.0，2026-05-01） |
| OEM 配置 | `OemPlatformLibNull.inf`（`library: null`），`fastboot_hotkey: vol_down`，`supports_no_avb: true`，`boot_hw_wdog_guard: true` |
| 未加载的原厂驱动 | `GlinkDxe`（GUID `7942a7eb-b7d5-4e2e-b908-831e4de55b58`）与 `QRKSDxe`（GUID `3cf7f36e-5a97-496a-bb4b-d4f9937fa311`）从 DXE 清单省略；字体使用开源 `FontDxe`；本基线不含 `EXFG` |

原厂固件基线哈希：

| 文件 | SHA-256 |
| --- | --- |
| `uefi.img`（裁剪尾部零填充后 `uefi.elf`） | `f50941dd2a58e4ac905f616d53202f0393ea3121ddf22a4f47dddc8b26d1367f` |
| `vendor_boot.img` | `a3a621685cad59fd0909a34c1061205dd06f591924927f7558bb62cb60420f00` |
| Android DTB（`Qualcomm Technologies, Inc. Kera SoC`） | `5d6284491b93f408d6ccc4580e5f9cf69820f11d79792da2fa7c4f3b0572d814` |
| `abl.img` | `1b29447716c4cc0d518c4acdc8ea2f9ae0a7010a56e225cdd44d84cc5b4f4428` |
| `xbl.img` | `ee9de6dddac035d36624f0c24de82ee860b5c2e9c315109782220f4f3f07c082` |
| `xbl_config.img` | `208c48c635868176eabff73ca526b745eb7979611058e6e621157b9639dcd5a4` |
| `boot.img` | `17f69d81f0e20fb25f840f615d90f1a781257d823a71b1a615ba16e20f1a275a` |
| `init_boot.img` | `bf1aa697f30ef5e5cea6b0b55f22dc1ce9d9767277eeb4b8684bd349b4a12104` |
| `vbmeta.img` | `7c5ec25648ff58bf2feba90cac6916e833f1b2a1f5be1c70a6514edf31018863` |
| `vbmeta_system.img` | `23b8c3ba6bec49f48c2344f0289255a64f974e03f7fab58235ad466d5993fa46` |
| `gpt_main4.bin` | `93ec88f575cd0a51cef6b6015a85f9387994276cb3588a55331fcb6a5a96745d` |

## 新增文件

- `config/devices/sm8750/nubia-z70su.json`：设备声明档案。
- `src_overlay/Platforms/PakalaPkg/Device/nubia-z70su/`：
  - `DXE.dsc.inc`（65 个组件：64 个原厂 DXE + 开源 `FontDxe`）、`DXE.inc`（66 条 INF：65 个驱动 + `RamPartitionDxe`，以及 74 个 RawFiles，连同 `uefiplat.cfg` 共 75 项）、`APRIORI.inc`（86 条 INF，按原厂 APRIORI 顺序筛选）
  - `Defines.dsc.inc`（`OEM_PLATFORM_LIB_INF = QcomModulePkg/Library/OemPlatformLib/OemPlatformLibNull.inf`）
  - `PcdsFixedAtBuild.dsc.inc`（`1216x2688`、`PcdPablTopSafeAreaPx = 120`、`PcdABLProduct = z70su`、`PcdBootHwWdogGuard = TRUE`、`PcdPablNoAvbSupported = TRUE` 等）
  - `Library/PlatformMemoryMapLib/`、`Library/PlatformConfigurationMapLib/`
  - `ACPI/DSDT.aml`（36 字节开源桩）、`DeviceTreeBlob/Linux/linux-z70su.dtb`（72 字节桩）
- `.gitignore`：忽略 `src_overlay/Platforms/PakalaPkg/Device/nubia-z70su/Binaries/` 与 `DeviceTreeBlob/Android/android-z70su.dtb`。

## Post-ABL DXE 补丁（7 个驱动）

补丁偏移、字节与打补丁后 SHA-256 均锁定在 `config/devices/sm8750/nubia-z70su.json` 的 `verify.dxe_binary_patches` 与 `firmware_extract.patched_dxe_sha256` 中，提取阶段由 `scripts/extract_dxe.py` 严格校验（含 `.reloc` 重定位碰撞检查，全部无碰撞）：

- `ClockDxe.efi`（`@0x040C4 -> 13000014`）：跳过 `Clock_DriverInit` 中第二段重初始化循环（对应同平台机型 `@0x040E4` 的 CESTA 循环），保留原厂 ABL 建立的显示时钟与 DSI Auto-Refresh 状态。
- `SPMIDxe.efi`（`@0x0157C -> 00008052c0035fd6`、`@0x02DA8 -> 00008052c0035fd6`）：拦截 SPMI 写路径并跳过 Post-ABL 二次初始化。
- `QcomWDogDxe.efi`（`@0x022EC -> 00008052c0035fd6`）：跳过二次看门狗初始化。
- `UFSDxe.efi`（`@0x0A998 -> 210080d2cd050094`、`@0x114C4 -> e00313aa0100805281fcff9303000014`、`@0x1AC38 -> 00008052c0035fd6`）：保留原厂 ABL 初始化好的 UFS 控制器状态并跳过二次 IOMMU / UFS 初始化。
- `UsbConfigDxe.efi`（`@0x03F9C -> 6e000014`、`@0x04BB0 -> 09000014`）：跳过二次 USB IOMMU 绑定并在 `ExitBootServices` 时保留 USB0 控制器状态。
- `PmicDxe.efi`（`@0x13294 -> 00008052c0035fd6`、`@0x1C774 -> 00008052c0035fd6`、`@0x14744 -> e00301aa94feff17`）：跳过 Post-ABL 二次 PMIC 初始化（`@0x13294`，入口调用链含 `0x871` 写入）并对 SPMI 长写包装函数（`@0x1C774`，`ldr x7,[x8,#16]` / `br x7`）实施写保护；`pm_chg_get_vbatt` 入口（`@0x14744`，原 VADC 采样路径）改为 `mov x0, x1; b 0x14198` 重定向到同驱动内的只读 QBG `pon_ocv` 电压估算函数（`0x14198`，仅使用只读 SPMI 读与 PMIC 电池信息协议，输出 mV）。本基线无 `EXFG` 驱动，因此未采用小米机型的 176 字节跳板。
- `QcomChargerDxeLA.efi`（`@0x0A8C0 -> e0031faa`、`@0x0A8C8 -> 22038052`）：经 `BATT_THERM` 字符串唯一引用定位，跳过 `BATT_THERM` ADC 查询并固定返回 `25` °C。

> [!CAUTION]
> 未经对本基线原厂 `uefi.img` 重新逆向验证前，严禁跨版本套用上述 `SPMIDxe`、`PmicDxe` 或 `QcomChargerDxeLA` 补丁偏移，错误的 PMIC / SPMI 寄存器写操作可能导致供电异常或永久损坏硬件。`QcomChargerDxeLA` 补丁使 UEFI 阶段无法感知真实电池温度，请勿在高温、低温、散热不良或无人值守状态下长时间停留在 PABL-FB 界面连接电源充电。

## 内存映射校验（`PlatformMemoryMapLib`）

内存映射取自本基线 `xbl_config.img` 的 `/soc/memorymap`、`/soc/registermap` 与 `vendor_boot.img` 的 Kera DTB `/reserved-memory`（`NOMAP`、`RSRV0`、`XBL DT`、`AOP`、`UEFI Log`、`SMEM`、`PDP NS`、`PvmFw`、`Global SYNC`、`PIL Reserved`、`Display Demura`、`FD Reserved I/II`、`CPU Vectors`、`Info Blk`、`MMU PageTables`、`Log Buffer`、`UEFI Stack`、`SEC Heap`、`Sched Heap`、`FV Region`、`UEFI RESV`、`Kernel`、`XBL Ramdump`、`DBI Dump`、`DXE Heap`、`HWFence Shmem`、`DXE Heap High`、`Qcom Ramoops`、`Kernel Log`、`Display Reserved`、`UEFI FD` 以及 IMEM / 外设寄存器区）。其中 `DXE Heap` 在 `HWFence Shmem`（`0xD4E23000..0xD5100000`）处截断，其后剩余堆区作为 `DXE Heap High` 保留。`verify_rebuilt_images.py` 按 `verify.memory_map_checks` 校验以下 10 个区域：

| 区域 | 起始地址 / 大小 |
| --- | --- |
| Global SYNC | `0x82600000` / `0x00100000` |
| FD Reserved I | `0xA7000000` / `0x00400000` |
| DBI Dump | `0xB81C0000` / `0x00F00000` |
| DXE Heap | `0xB90C0000` / `0x1BD40000` |
| HWFence Shmem | `0xD4E00000` / `0x00300000` |
| DXE Heap High | `0xD5100000` / `0x014C0000` |
| Qcom Ramoops | `0xE4A00000` / `0x00200000` |
| Kernel Log | `0xF3000000` / `0x00200000` |
| Display Reserved | `0xFC800000` / `0x02B00000` |
| UEFI FD | `0xFF300000` / `0x00400000` |

`PlatformConfigurationMapLib` 配置 `DloadCookieAddr = 0x01FD9000`（与 `xbl_config` `/sw/uefi/int_param` 一致）。其中 `Kernel Log`（`0xF3000000..0xF3200000`，位于 `trust_ui_vm_region` `0xF3800000` 之前的空隙）与 `UEFI FD` 窗口（`Display Reserved` 末尾 `0xFF300000` 之后、`llcc_lpi_region` `0xFF800000` 之前）为按新固件内存分布规划的空闲区间，尚未实机验证。

## NO_AVB 静态 VBH 兜底（`no_avb_vbh`）

首次安装且 `misc + 0x3000` 尚无 `PVH2` 记录时，使用由 `2.0.8.MR2_2026.7.31-1` 原厂链计算的静态基线：

- `vbmeta_chain_size`: `16000`（`vbmeta` 8064 + `boot` 2432 + `recovery` 2240 + `vbmeta_system` 3264）
- `os_version`: `245760`（15.0.0），`security_patch`: `2469`（2026-05）
- `digest_sha256`: `e87738251aca64158d8558bac0e83f7b5c79226a28699cc80ea9e08bb2aca111`

手动更换固件版本后需通过 `pabld capture-vbh` 将新原厂链写入 `PVH2` 记录，或重新生成该静态兜底。

## GPT 与引导组件

原厂 GPT4（`gpt_main4.bin`）为产线模板（`last_usable_lba = 0`，`backup_lba = 0`，需由 `patch4.xml` 的 `NUM_DISK_SECTORS` 在刷写时展开）。按 `for_ROM_maker/orig/partition.xml` 中 LUN4 最后一个分区 `last_parti`（`size_in_kb = 583068`，起始 LBA `902804`）反推 LUN4 容量为 `1048576` 扇区（4 GiB），据此生成槽位 A / B 的零空洞更名 GPT：

```bash
python3 scripts/gpt_tool.py patch <2.0.8.MR2_2026.7.31-1>/images/gpt_main4.bin \
  --mode noavb-rename --both --fastboot-both --with-backup --disk-sectors 1048576 \
  --out-dir out/gpt_z70su
```

- `Fastboot_GPT_both4_A.bin`：45056 字节，`sha256 = 899bf82c2623aeb2863a56bbc75af5dcb753bf06b1ad6fe9cfa36087bcfd2abe`，用于原厂 Fastboot `fastboot flash partition:4` 或 EDL 写入 LUN4 PrimaryGPT；`gpt_tool.py verify` 通过。
- `Fastboot_GPT_both4_B.bin`：45056 字节，`sha256 = 2c46a4191bf4cde18ddd82eb167d58896eed40799155850e0636c4f071683a32`。
- 更名内容：`vbmeta_a -> xbmeta_a`、`pvmfw_a -> qvmfw_a`、`pvmfw_b -> qvmfw_b`（均设回非活动 TypeGUID）；`vbmeta_b` 保持原名与分区表项不变。
- `NoAvb_GPT_main4_A/B.bin` 与 `NoAvb_GPT_backup4_A/B.bin` 为中间产物，不能脱离配套文件直接单独刷入。

旧版 NO_AVB `abl`：本线刷包自带的 `abl.img` 经 `scripts/check_abl_noavb.py` 判定保留 `NoAVBLoadReqImage` 与 `L"vbmeta_a"`，可直接配合零空洞更名 GPT4 使用；若后续官方固件移除 NO_AVB 路径，需换用保留该路径的旧版官方签名 `abl`（仅刷 `abl`，无需 `xbl`）。

## 刷入与启动流程要点

> [!CAUTION]
> 以下流程按上游通用说明整理，未在 Z70S Ultra 真机上验证过，刷入自担风险。

1. 确认当前活动槽位为槽位 A（`fastboot getvar current-slot` 应为 `a`）；若为 `b`，请先通过官方完整线刷恢复 A 槽，不要在原厂 Fastboot 直接切槽。
2. 刷入修补后的分区表 `Fastboot_GPT_both4_A.bin`（原厂 Fastboot 的 `fastboot flash partition:4`，或 EDL 写入对应分区）。
3. 刷入 PABL-FB：将 `uefi_z70su_nosb_v4.img` 写入 `boot_a`（更新 PABL-FB 前段使用 `fastboot flash pabl_fb <img>`，不会触碰尾随内核）。
4. 刷入尾随内核：进入 PABL-FB 后在其 fastboot 下执行 `fastboot flash boot <boot.img>`（等价 `kernel_boot`）。
5. 默认 NO_AVB 模式的 GREEN / `noavb-orange` 行为、`fastboot oem set-primary-boot` 与 `fastboot oem set-primary-boot <android|esp|pabl>` 菜单切换与上游其他 NO_AVB 机型一致，详见 [快速开始指南](../quick-start.md)。

## 验证记录

- 提取：`Extracted 65 stock DXEs (7 patched strictly by config) + 75 RawFiles + verified DTB for sm8750/nubia-z70su (2.0.8.MR2_2026.7.31-1)`。
- 构建与静态校验：WSL2 干净构建成功（`bash scripts/build.sh --target sm8750/nubia-z70su --clean`，BootImg v4，`uefi_z70su_nosb_v4.img` 2,699,264 字节，`sha256 = 28a777f1c82faf1c47c39113d156a12e44a4a65cee71d7657cd74c4d7329ef35`，`v3.1.0 #343`）；`python3 scripts/verify_rebuilt_images.py --device-spec sm8750/nubia-z70su` 输出 `ALL VERIFICATION CHECKS PASSED.`（含 7 个补丁后哈希、75 个 RawFiles、FontDxe / PmicDxe / QcomChargerDxeLA 必需项、APRIORI 顺序、10 个内存映射区域、SMBIOS / 1216x2688 / 120px 顶部安全区断言、DTB SHA 与 NO_AVB VBH 摘要 / 链大小 / 版本门控嵌入校验）。
- 尚未实机验证（全部）：菜单显示与面板初始化、触摸与按键热键、USB Fastboot、尾随内核刷写与 Android 启动、NO_AVB VBH 链、`PmicDxe` QBG `pon_ocv` 只读电压重定向（依赖 QBG 数据就绪与只读 SPMI 读可用）、`Kernel Log` 与 `UEFI FD` 空闲窗口、`HWFence Shmem` / `DXE Heap High` 区域映射以及 `pabl_ota_bridge` / OTA 流程。首次试机前请先完成关键分区完整备份并优先使用内存引导验证。

### 构建与校验

```powershell
python scripts\extract_dxe.py --device sm8750/nubia-z70su --firmware <path_to_2.0.8.MR2_2026.7.31-1_images> --skip-if-cached
```

```bash
bash scripts/build.sh --target sm8750/nubia-z70su
```

```powershell
python scripts\verify_rebuilt_images.py --device-spec sm8750/nubia-z70su
```
