<p align="center">
  <img src="docs/assets/pabl-fb-logo.svg" alt="PABL-FB Logo" width="160" height="160">
</p>

# Post-ABL Fastboot (PABL-FB) — Redmi K80 (zorn) 适配分支

本仓库的 `zorn-support` 分支基于上游 [WASDDestroy/post-abl-fastboot](https://github.com/WASDDestroy/post-abl-fastboot) `main`（`58086af`，`v3.1.0` 之后，含零空洞更名分区 Fastboot 兼容、用户协议审阅与持久化颜色模式、全机型 120px 顶部安全区、Xiaomi 15 Ultra 与 Xiaomi Pad 8 Pro 适配等更新），沿用其声明式设备档案体系，为 Redmi K80（`zorn`）提供 `sm8650/xiaomi-zorn` 设备档案、`LanaiPkg` 平台包与覆盖层。上游通用功能（Breed 双色磁贴 Fastboot 菜单、扩展命令、尾随内核、OTA Bridge、重启矩阵等）与底层机制文档在本分支同样适用。

> [!CAUTION]
> 本分支仅作为个人适配代码的云端备份，尚未经过任何实机测试，仅完成过 WSL2 干净构建与静态校验，请勿直接用于日常使用。刷入未经实机验证的 PABL-FB 镜像可能导致无法开机、变砖、数据丢失、硬件损坏等风险，因使用本分支代码或镜像造成的一切直接或间接后果均由使用者自行承担，作者不承担任何责任，刷入自担风险。
>
> 本项目仍处于早期实验阶段（Alpha）。电池安全警告：不充分的温控和充电设置可能导致意外伤害或者设备掉电，请勿在无人看管时长期令设备处于 PABL-FB 或在 PABL-FB 充电。在未完成原厂关键分区备份、且未确认可恢复原厂引导前，切勿回锁 Bootloader 或执行 `fastboot oem lock`。

## 设备档案

| 项目 | 参数 |
| --- | --- |
| 机型 / 代号 / 型号 | Redmi K80 / `zorn` / `24117RK2CC` |
| SoC / 设备配置 | SM8650 / `sm8650/xiaomi-zorn`（`LanaiPkg`，`silicon: Sm8650`） |
| 上游基线版本 | PABL-FB `v3.1.0` 主线（`58086af`） |
| 原厂固件基线 | HyperOS `OS4.0.3.0.XOKCNXM`（Android 17） |
| 显示 | 1440x3200，原厂面板配置 `Panel_O11_42_02_0a_amoled_dsc_cmd.xml` / `Panel_O11_42_02_0b_amoled_dsc_cmd.xml`，`PcdPablTopSafeAreaPx = 120` |
| NO_AVB 旧版 abl | 取自 HyperOS 3 `OS3.0.9.0.WOKCNXM`（Android 16，中国大陆正式版中最后一个带 NO_AVB 路径的零售 `abl`），仅需刷入 `abl` |
| 进入 PABL-FB 快捷键 | 同时按住音量加 + 音量减 |
| 构建产物 | `uefi_zorn_nosb_v4.img`（BootImg v4，pagesize 4096） |

本分支新增内容：

- `config/devices/sm8650/xiaomi-zorn.json`：声明式设备档案（固件提取基线、7 个原厂 DXE 驱动补丁与校验哈希、NO_AVB 静态 VBH 兜底、构建后校验断言与内存映射检查）。
- `src_overlay/Platforms/LanaiPkg/`：新建 SM8650 平台包（`LanaiNoSb.dsc`、`Lanai.fdf`、`LanaiPkg.dec`、`PlatformBuild*.py`、`SecProtocolFinderLib` 等）。
- `src_overlay/Platforms/LanaiPkg/Device/xiaomi-zorn/`：设备覆盖层（DXE 清单、APRIORI、PCD、内存映射与配置映射库、ACPI/DTB 桩）。
- `src_overlay/Silicon/QC/Sm8650/QcomPkg/QcomPkg.dsc.inc`：SM8650 平台参数覆盖（GIC `0x17100000` / GICR `0x17180000` / ITS `0x17140000`、SM8650、8 Gen 3 等）。
- `src_overlay/build_cfg/sm8650.json`：PostBuild boot 打包配置（`Sm8650` / `LanaiPkg`）。
- `config/devices/qcom_dxe_guids.json`：新增 `by_package.LanaiPkg`。

技术细节（DXE 补丁偏移、内存映射、GPT 与固件哈希、静态验证记录）见 [zorn 适配说明](docs/adaptation/xiaomi-zorn.md)。

## 零空洞更名分区的 Fastboot 兼容

本分支的 NO_AVB 布局使用零空洞更名 GPT4。Zorn 原厂 GPT 不存在 `pvmfw` 分区，因此槽位 A 的 GPT 仅将 `vbmeta_a` 更名为 `xbmeta_a`。基于上游 `e150255`，PABL-FB 标准 Fastboot 协议层会自动把更名分区映射回标准名称，兼容现有刷机脚本与主机端 `fastboot` 客户端：

- 标准分区变量（`getvar all`、`partition-size:*`、`partition-type:*`、`has-slot:vbmeta` 等）统一以 `vbmeta_a` 对外发布，不再暴露 `xbmeta_a`。
- `fastboot flash`（含不带槽位、`*_a`、`*_b`、`*_ab`、sparse 与 meta 镜像）、`fastboot erase`、`fastboot fetch` 对 `vbmeta_a` 的请求自动重定向到物理分区 `xbmeta_a`；直接请求 `xbmeta_a` 会返回不存在。
- PABL-FB 自有诊断命令（`oem-rot-source`、`oem-rot-vbh-source`、`oem verify-oem-rot`、`oem migrate-gpt`）仍显示真实内部分区名，便于排障核验。

基于上述映射，在 PABL-FB 的 Fastboot 下可直接执行官方线刷包 / 官改刷机包（如 `flash_all.bat`），无需修改包内脚本或把 `vbmeta_a` 改名为 `xbmeta_a`；`vbmeta` 镜像的写入会自动落到对应的更名物理分区，`boot` 仍按 PABL-FB 规则写入尾随内核区（保留前段 PABL-FB）。

> [!WARNING]
> 如非卸载 / 还原原厂目的，刷官方线刷包或官改刷机包时仍建议过滤掉 `abl` 分区，不要刷入新版 `abl`，以免覆盖当前旧版 `abl` 后 PABL-FB 无法加载；若已出现无法加载的情况，请重启进入原厂 Fastboot 刷回旧版 `abl`（如 `OS3.0.9.0.WOKCNXM` 的 `abl.elf`）。

## 构建与校验

构建环境与通用说明见 [构建、校验、目录结构与刷入指南](docs/build-and-flashing.md)。首次使用先初始化 WSL2 环境（`bash scripts/setup_wsl_env.sh`），然后：

```bash
python3 scripts/extract_dxe.py --device sm8650/xiaomi-zorn \
  --firmware <OS4.0.3.0.XOKCNXM 固件目录或刷机包> --skip-if-cached
bash scripts/build.sh --target sm8650/xiaomi-zorn --clean
python3 scripts/verify_rebuilt_images.py --device-spec sm8650/xiaomi-zorn
```

校验通过后输出 `ALL VERIFICATION CHECKS PASSED.`，镜像位于 `output/target/product/sm8650/xiaomi-zorn/nosb_debug/images/uefi_zorn_nosb_v4.img`。

## 安装步骤（参考，未经实机验证）

> [!CAUTION]
> 以下步骤改编自 onyx 适配文档与上游通用说明，未在 Redmi K80（zorn）真机上执行过，仅作为本分支云端备份的配套记录，不代表已验证可用。刷机有变砖、数据丢失与硬件损坏风险，请仅在完成关键分区完整备份并确认可恢复原厂引导后自行决定是否尝试，刷入自担风险。

1. 确认当前活动槽位为 A 槽：在原厂 Fastboot 下执行 `fastboot getvar current-slot`，结果应为 `a`。若为 `b`，不要在原厂 Fastboot 里用 `fastboot --set-active=a` 直接切槽（小米平台直接切槽容易黑砖），请通过系统 OTA 或完整线刷官方固件把设备刷成 A 槽（官方线刷脚本末尾自带 `set_active a`）后再继续。
2. 刷入旧版 `abl` 与修补后的分区表（无需刷 `xbl`）。先用 `scripts/gpt_tool.py` 将 `OS4.0.3.0.XOKCNXM` 原厂 `gpt_main4.bin` 修补为槽位 A 的零空洞更名布局（仅 `vbmeta_a` 改名为 `xbmeta_a`，`vbmeta_b` 保持不变）：

```bash
python3 scripts/gpt_tool.py patch <固件目录>/images/gpt_main4.bin \
  --mode noavb-rename --slot a --fastboot-both --out-dir out/gpt_zorn
```

然后通过原厂 Fastboot（或 EDL）刷入 `OS3.0.9.0.WOKCNXM` 的 `abl.elf` 与生成的 `Fastboot_GPT_both4_A.bin`：

```powershell
fastboot flash abl <OS3.0.9.0.WOKCNXM 提取的 abl.elf>
fastboot flash partition:4 out/gpt_zorn/Fastboot_GPT_both4_A.bin
```

- `OS3.0.9.0.WOKCNXM` 是 zorn 中国大陆正式版卡刷包中最后一个含 NO_AVB 路径（`NoAVBLoadReqImage`）的零售 `abl`；从 `OS3.0.302.0.WOKCNXM` 起该路径被移除。旧版 `abl` 仅需单独刷入，无需刷 `xbl`。
- 不要混用第三方一键解锁工具附带的分区表（其将 `vbmeta` 更名为 `sbxiaomi`）或工程版 `abl`，与 PABL-FB 的 `noavb-rename` 方案不兼容。
3. 刷入 PABL-FB：将构建出的 `uefi_zorn_nosb_v4.img` 写入活动槽位 `boot`（即 `boot_a`）：

```powershell
fastboot flash boot output/target/product/sm8650/xiaomi-zorn/nosb_debug/images/uefi_zorn_nosb_v4.img
```

4. 刷入尾随内核：重启进入 PABL-FB 主菜单（首次启动会显示许可协议页，同意后进入菜单），在 PABL-FB 的 fastboot 下刷入对应系统版本的 `boot.img`：

```powershell
fastboot flash boot <固件目录>/images/boot.img
fastboot oem set-primary-boot android
fastboot oem boot-android
```

- 第 2、3 步也可通过 EDL 写入对应分区；第 4 步的 `fastboot flash boot` / `kernel_boot` 只写 `boot_a` 尾随区（保留前段 PABL-FB）；后续更新 PABL-FB 使用 `fastboot flash pabl_fb <uefi_zorn_nosb_v4.img>`。
- 默认 NO_AVB 模式会向 Android 与 TEE 呈现 GREEN / Locked 引导状态（硬件实际仍为解锁）。若原 `/data` 是在解锁态下加密的，默认模式可能因加密上下文不匹配落入 recovery；此时可尝试 `fastboot oem noavb-orange 1`（需解锁且 DeviceInfo 有效，并在设备端确认）以 ORANGE 上下文引导，或 `fastboot -w` 清除一次数据后以默认模式启动（该行为沿用 onyx / 上游通用逻辑，zorn 未实测）。
- 重新进入 PABL-FB 菜单：开机时同时按住音量加 + 音量减；将默认启动目标切回 PABL-FB 使用 `fastboot oem set-primary-boot pabl` 或菜单 `PABL Settings` 中的 `Primary Boot OS`。
- 系统 OTA（全量 / 增量）需要安装配套 `pabl_ota_bridge` 模块后才能生效；未安装模块时，NO_AVB + 更名分区 + 尾随内核布局下系统更新无法正常工作（模块构建与安装见下文）。

## 卸载 / 还原原厂

1. 进入官方 Bootloader 的 Fastboot 模式，刷回原厂分区表（`gpt_both4.bin` 见 Release 附件，或取自官方固件包）：

```powershell
fastboot flash partition:4 gpt_both4.bin
```

2. 执行一次官方线刷包（如 `OS4.0.3.0.XOKCNXM`）中的 `flash_all.bat`，即可把所有改动过的分区（`abl`、`boot`、`vbmeta` 等）刷回原厂镜像，并恢复官方引导。

- 刷回原厂分区表后，分区名恢复为 `vbmeta_a` / `vbmeta_b`，原厂 ABL 与系统即可正常识别。
- `flash_all.bat` 会连同 `userdata.img` / `metadata.img` 一起刷写，设备数据将被清空，请先备份。

## 配套 Magisk 模块（自行构建）

出于上游合规要求，本分支不随仓库分发预编译模块 ZIP，请使用本分支源码自行构建。

在 WSL2 中（需准备 Android NDK r29，默认 `$HOME/ndk/android-ndk-r29`）执行：

```bash
bash android_ota/build_module.sh
```

产物为 `android_ota/output/pabl_ota_bridge.zip`（`id=pabl_ota_bridge`），同时同步至 `output/target/common/pabl_ota_bridge.zip`。构建完成后在 Magisk / KernelSU 管理器中直接刷入该 ZIP；首次开机会自动捕获现役 `abl`/`xbl` 到 `/data/adb/pabl_ota/pinned/`。

- 用途：在 NO_AVB + 尾随内核布局下保留全量 / 增量 OTA 能力（更名分区 `xbmeta_a` 透明映射、尾随内核与 `init_boot` 保护、`pinned_partitions` 钉住 `abl`/`xbl`、`adb reboot pabl` 直达 PABL-FB 菜单等）。
- 注意：系统 OTA（全量 / 增量）仅在安装本模块后生效，未安装时请勿依赖系统 OTA 更新。
- 用法、配置与限制见 [Android OTA Bridge](docs/android_ota/android-ota-bridge.md) 与 [pabld 命令手册](docs/android_ota/pabld-cli.md)。

## 验证状态

本分支仅作为个人代码的云端备份，尚未进行过任何实机测试，以下仅记录静态验证结果：

- 提取：`Extracted 62 stock DXEs (7 patched strictly by config) + 72 RawFiles + verified DTB for sm8650/xiaomi-zorn (OS4.0.3.0.XOKCNXM)`。
- 构建与静态校验：同步上游 `main`（`58086af`）后 WSL2 干净构建成功（`v3.1.0 #282`，`uefi_zorn_nosb_v4.img` 2,674,688 字节，sha256 `3c170b3e688eaa2f64703febb8a8971fc329b8ad79f052cede38f090a71a1b73`）；`verify_rebuilt_images.py --device-spec sm8650/xiaomi-zorn` 输出 `ALL VERIFICATION CHECKS PASSED.`（含 7 个补丁后哈希、72 个 RawFiles、FontDxe / PmicDxe / QcomChargerDxeLA 必需项、APRIORI 顺序、9 个内存映射区域、SMBIOS / 1440x3200 / 120px 顶部安全区断言、DTB SHA 与 NO_AVB VBH 摘要 / 链大小 / 版本门控嵌入校验）。
- 完全未实机验证的项目：菜单显示与面板初始化、触摸与按键热键、USB Fastboot、尾随内核刷写与 Android 启动、NO_AVB 静态 VBH 首次引导、`PmicDxe` QBG `pon_ocv` 只读电压重定向、`Kernel Log 0xFEF00000` 与 `UEFI FD 0xFF400000` 内存窗口、旧版 `abl`（`OS3.0.9.0.WOKCNXM`）配 `OS4.0.3.0.XOKCNXM` `xbl` 的组合、`HWFence Shmem` 区域映射以及 `pabl_ota_bridge` / OTA 流程。
- `QcomChargerDxeLA` 的 `BATT_THERM` 温度采样已按通用方案固定返回 25 °C，Post-ABL 阶段无法感知真实电池温度，请勿在高温、低温、散热不良或无人值守状态下长时间停留在 PABL-FB 或为其充电。

## 文档导航

- [zorn 适配说明](docs/adaptation/xiaomi-zorn.md)：设备档案、DXE 补丁、内存映射、固件哈希与静态验证记录。
- [小米设备适配速查](docs/adaptation/xiaomi.md)：通用小米设备适配要点（haotian / dada / warsaw / annibale / onyx / mayfly 等）。
- [新设备适配完整指南](docs/adaptation/new-device-guide.md)：解包、内存映射、DXE 补丁逆向与声明式建档全流程。
- [启动流程、菜单与分区状态管理](docs/boot-and-partition-management.md)：BDS 启动链路、`misc` 持久化标志、VerifiedBoot 状态与 A/B 槽位保护。
- [重启方式矩阵](docs/reboot-matrix.md)：各启动目标下的模式切换与重启速查表。
- [NO_AVB 场景下的 Android 引导实现与限制](docs/android-no-avb-boot.md)：无 `vbmeta` 槽位下引导 Android 与密钥上下文对齐说明。
- [Fastboot 扩展命令与安全门控](docs/fastboot-commands.md)：尾随内核、`pabl_fb`、分区导出、RPMB 与 OEM 命令速查。
- [Android OTA Bridge](docs/android_ota/android-ota-bridge.md) 与 [pabld 命令手册](docs/android_ota/pabld-cli.md)：OTA 兼容与自动迁移方案。
- [日志持久化与排障](docs/logging-and-troubleshooting.md)：`logfs` 日志留存与导出。
- [构建、校验、目录结构与刷入指南](docs/build-and-flashing.md)：仓库结构、WSL2 编译校验流程与发布打包。
