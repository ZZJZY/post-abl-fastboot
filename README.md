<p align="center">
  <img src="docs/assets/pabl-fb-logo.svg" alt="PABL-FB Logo" width="160" height="160">
</p>

# Post-ABL Fastboot (PABL-FB) — Redmi Turbo 4 Pro (onyx) 适配分支

本仓库的 `onyx-support` 分支基于上游 [WASDDestroy/post-abl-fastboot](https://github.com/WASDDestroy/post-abl-fastboot) `main`（`e3be42b`，`v3.1.0` 之后，含零空洞更名分区 Fastboot 兼容、用户协议审阅与持久化颜色模式、全机型 120px 顶部安全区、misc I/O 加固、Super VAB/dm-snapshot COW 识别、Xiaomi 15 Ultra / Xiaomi 13 Pro / Redmi K70 / Xiaomi MIX Flip 2 / Redmi Turbo 4 Pro 等适配等更新），沿用其声明式设备档案体系，为 Redmi Turbo 4 Pro（`onyx`）提供 `sm8735/xiaomi-onyx` 设备档案与覆盖层，可直接构建并刷入 NO_AVB PABL-FB 镜像。上游通用功能（Breed 双色磁贴 Fastboot 菜单、扩展命令、尾随内核、OTA Bridge、重启矩阵等）与底层机制文档在本分支同样适用。

> [!CAUTION]
> 本分支为个人适配分支，尚未经过完整测试。刷机存在变砖、数据丢失、硬件损坏等风险，因使用本分支代码或镜像造成的一切直接或间接后果均由使用者自行承担，作者不承担任何责任，请仅在自行备份并确认可恢复的前提下用于个人设备。
>
> 本项目仍处于早期实验阶段（Alpha）。电池安全警告：不充分的温控和充电设置可能导致意外伤害或者设备掉电，请勿在无人看管时长期令设备处于 PABL-FB 或在 PABL-FB 充电。在未完成原厂关键分区备份、且未确认可恢复原厂引导前，切勿回锁 Bootloader 或执行 `fastboot oem lock`。

## 设备档案

| 项目 | 参数 |
| --- | --- |
| 机型 / 代号 / 型号 | Redmi Turbo 4 Pro / `onyx` / `25053RT47C` |
| SoC / 设备配置 | SM8735 / `sm8735/xiaomi-onyx`（`PakalaPkg`） |
| 上游基线版本 | PABL-FB `v3.1.0` 主线（`e3be42b`） |
| 原厂固件基线 | HyperOS 4 `OS4.0.4.0.XOLCNXM`（Android 17） |
| 显示 | 1280x2772，原厂面板配置 `Panel_O10U_42_02_0a` / `Panel_O10U_36_02_0b` |
| NO_AVB 旧版 abl | 取自 HyperOS 3 `OS3.0.11.0.WOLCNXM`（Android 16，bootloader `3.0.306.0`），仅需刷入 `abl` |
| 进入 PABL-FB 快捷键 | 同时按住音量加 + 音量减 |
| 构建产物 | `uefi_onyx_nosb_v4.img`（BootImg v4，pagesize 4096） |

本分支新增内容：

- `config/devices/sm8735/xiaomi-onyx.json`：声明式设备档案（固件提取基线、8 个原厂 DXE 驱动补丁与校验哈希、NO_AVB 静态 VBH 兜底、构建后校验断言与内存映射检查）。
- `src_overlay/Platforms/PakalaPkg/Device/xiaomi-onyx/`：设备覆盖层（DXE 清单、APRIORI、PCD、内存映射与配置映射库、ACPI/DTB 桩）。

技术细节（DXE 补丁偏移、内存映射、GPT 与固件哈希、验证记录）见 [onyx 适配说明](docs/adaptation/xiaomi-onyx.md)。

## 零空洞更名分区的 Fastboot 兼容

本分支的 NO_AVB 布局使用零空洞更名 GPT4（`xbmeta_a` / `qvmfw_a` / `qvmfw_b`）。基于上游 `e150255`，PABL-FB 标准 Fastboot 协议层会自动把更名分区映射回标准名称，兼容现有刷机脚本与主机端 `fastboot` 客户端：

- 标准分区变量（`getvar all`、`partition-size:*`、`partition-type:*`、`has-slot:vbmeta`、`has-slot:pvmfw`）统一以 `vbmeta_a`、`pvmfw_a`、`pvmfw_b` 对外发布，不再暴露 `xbmeta_a` / `qvmfw_a` / `qvmfw_b`。
- `fastboot flash`（含不带槽位、`*_a`、`*_b`、`*_ab`、sparse 与 meta 镜像）、`fastboot erase`、`fastboot fetch` 对 `vbmeta_a` / `pvmfw_a` / `pvmfw_b` 的请求自动重定向到物理分区 `xbmeta_a` / `qvmfw_a` / `qvmfw_b`；直接请求 `xbmeta_a` / `qvmfw_*` 会返回不存在。
- `pvmfw` / `qvmfw` 继续保持关键分区保护（需先执行 `fastboot flashing unlock_critical`）。
- PABL-FB 自有诊断命令（`oem-rot-source`、`oem-rot-vbh-source`、`oem verify-oem-rot`、`oem migrate-gpt`）仍显示真实内部分区名，便于排障核验。

基于上述映射，在 PABL-FB 的 Fastboot 下可直接执行官方线刷包 / 官改刷机包（如 `flash_all.bat`），无需修改包内脚本或把 `vbmeta_a` / `pvmfw_a` / `pvmfw_b` 改名为 `xbmeta_a` / `qvmfw_a` / `qvmfw_b`；`vbmeta` / `pvmfw` 等镜像的写入会自动落到对应的更名物理分区，`boot` 仍按 PABL-FB 规则写入尾随内核区（保留前段 PABL-FB）。

> [!WARNING]
> 如非卸载 / 还原原厂目的，刷官方线刷包或官改刷机包时仍建议过滤掉 `abl` 分区，不要刷入新版 `abl`，以免覆盖当前旧版 `abl` 后 PABL-FB 无法加载；若已出现无法加载的情况，请重启进入原厂 Fastboot 刷回旧版 `abl`（如 `OS3.0.11.0.WOLCNXM` 的 `abl.elf`）。

## 运行截图

Redmi Turbo 4 Pro（onyx）PABL-FB `v3.1.0`（`#263`）竖屏新 UI 与 `OS4.0.4.0` 官方系统验证：

<p>
  <img src="docs/assets/xiaomi-onyx-pabl-fb-portrait.jpg" alt="PABL-FB v3.1.0 竖屏主菜单" height="320">
  <img src="docs/assets/xiaomi-onyx-device-info.jpg" alt="PABL-FB v3.1.0 设备信息页" height="320">
</p>

<p>
  <img src="docs/assets/xiaomi-onyx-about-os4.jpg" alt="OS4.0.4.0 关于本机与 Play Integrity 弹窗" height="320">
  <img src="docs/assets/xiaomi-onyx-locked-status.jpg" alt="设备解锁状态：当前设备已锁定" height="320">
  <img src="docs/assets/xiaomi-onyx-play-integrity.jpg" alt="Play Integrity：BASIC / DEVICE / STRONG" height="320">
</p>

HyperOS 4.0.100.2 移植包（基于 `OS4.0.4.0.XOLCNXM`，槽位 A）运行、Key Attestation 与配套 `pabl_ota_bridge` 状态：

<p>
  <img src="docs/assets/xiaomi-onyx-about.jpg" alt="HyperOS 4.0.100.2 关于本机页面" height="320">
  <img src="docs/assets/xiaomi-onyx-key-attestation.jpg" alt="Key Attestation 检查与 Root 环境" height="320">
  <img src="docs/assets/xiaomi-onyx-ota-bridge-status.jpg" alt="pabl_ota_bridge 运行状态与诊断" height="320">
  <img src="docs/assets/xiaomi-onyx-ota-bridge-webui.jpg" alt="pabl_ota_bridge WebUI 设备与版本状态" height="320">
</p>

## 获取构建产物（GitHub Actions 下载 / 自行编译）

获取可刷入的 PABL-FB 镜像与配套 `pabl_ota_bridge` 模块有两种方式：

1. 从 GitHub Actions 下载：打开 [GitHub Actions](https://github.com/ZZJZY/post-abl-fastboot/actions)，选择 `Sync Upstream & Build Devices` 最近一次成功运行（也可以在页面右侧 `Run workflow` 手动触发，或等待每两小时自动同步上游并构建），在该次运行的 Artifacts 区域下载：
   - `pabl-fb-onyx-<commit>`：onyx 镜像包，解压后包含 `PABL-FB_ONYX_<日期>.img`（即 `uefi_onyx_nosb_v4.img`）、中间产物压缩包与 `SHA256SUMS.txt` 等；
   - `pabl-ota-bridge-<commit>`：配套 `pabl_ota_bridge.zip` 模块。
   自动工作流的构建产物默认保留 7 天，过期后重新触发工作流即可再次生成；上游通用工作流 `Build PABL-FB Firmware`（`build-firmware.yml`）与 `Build Android OTA Bridge Module`（`build-ota.yml`）也可手动运行，产物名称为 `pabl-fb-sm8735-xiaomi-onyx-<sha>` 与对应 OTA 模块 artifact（保留 30 天）。
2. 自行编译：按照下一节的步骤在本地 WSL2 环境提取、构建并校验。

## 构建与校验

构建环境与通用说明见 [构建、校验、目录结构与刷入指南](docs/build-and-flashing.md)。首次使用先初始化 WSL2 环境（`bash scripts/setup_wsl_env.sh`），然后：

```bash
python3 scripts/extract_dxe.py --device sm8735/xiaomi-onyx \
  --firmware <OS4.0.4.0.XOLCNXM 固件目录或刷机包> --skip-if-cached
bash scripts/build.sh --target sm8735/xiaomi-onyx --clean
python3 scripts/verify_rebuilt_images.py --device-spec sm8735/xiaomi-onyx
```

校验通过后输出 `ALL VERIFICATION CHECKS PASSED.`，镜像位于 `output/target/product/sm8735/xiaomi-onyx/nosb_debug/images/uefi_onyx_nosb_v4.img`。

## 安装步骤

1. 确认当前活动槽位为 A 槽：在原厂 Fastboot 下执行 `fastboot getvar current-slot`，结果应为 `a`。若为 `b`，不要在原厂 Fastboot 里用 `fastboot --set-active=a` 直接切槽（小米平台直接切槽容易黑砖），请通过系统 OTA 或完整线刷官方固件把设备刷成 A 槽（官方线刷脚本末尾自带 `set_active a`）后再继续。
2. 刷入旧版 `abl` 与修补后的分区表（无需刷 `xbl`）。先用 `scripts/gpt_tool.py` 将 `OS4.0.4.0.XOLCNXM` 原厂 `gpt_main4.bin` 修补为槽位 A 的零空洞更名布局（`vbmeta_a` 改名为 `xbmeta_a`，`pvmfw_a` / `pvmfw_b` 改名为 `qvmfw_a` / `qvmfw_b`，`vbmeta_b` 保持不变）：

```bash
python3 scripts/gpt_tool.py patch <固件目录>/images/gpt_main4.bin \
  --mode noavb-rename --slot a --fastboot-both --out-dir out/gpt_onyx
```

然后通过原厂 Fastboot（或 EDL）刷入 `OS3.0.11.0.WOLCNXM` 的 `abl.elf` 与生成的 `Fastboot_GPT_both4_A.bin`：

```powershell
fastboot flash abl <OS3.0.11.0.WOLCNXM 固件目录>/images/abl.elf
fastboot flash partition:4 out/gpt_onyx/Fastboot_GPT_both4_A.bin
```

3. 刷入 PABL-FB：将构建出的 `uefi_onyx_nosb_v4.img` 写入活动槽位 `boot`（即 `boot_a`）：

```powershell
fastboot flash boot <uefi_onyx_nosb_v4.img 或 Actions 下载解压后的 PABL-FB_ONYX_<日期>.img>
```

4. 刷入尾随内核：重启进入 PABL-FB 主菜单（首次启动会显示许可协议页，同意后进入菜单），在 PABL-FB 的 fastboot 下刷入对应系统版本的 `boot.img`：

```powershell
fastboot flash boot <固件目录>/images/boot.img
fastboot oem set-primary-boot android
fastboot oem boot-android
```

- 第 2、3 步也可通过 EDL 写入对应分区；第 4 步的 `fastboot flash boot` / `kernel_boot` 只写 `boot_a` 尾随区（保留前段 PABL-FB）；后续更新 PABL-FB 使用 `fastboot flash pabl_fb <uefi_onyx_nosb_v4.img>`。
- 默认 NO_AVB 模式会向 Android 与 TEE 呈现 GREEN / Locked 引导状态（硬件实际仍为解锁）。若原 `/data` 是在解锁态下加密的，默认模式会因加密上下文不匹配落入 recovery；此时可先执行 `fastboot oem noavb-orange 1`（需解锁且 DeviceInfo 有效，并在设备端确认）以 ORANGE 上下文引导，实测可免清数据直接进入系统；也可以 `fastboot -w` 清除一次数据后以默认模式启动。
- 重新进入 PABL-FB 菜单：开机时同时按住音量加 + 音量减；将默认启动目标切回 PABL-FB 使用 `fastboot oem set-primary-boot pabl` 或菜单 `PABL Settings` 中的 `Primary Boot OS`。
- 系统 OTA（全量 / 增量）需要安装配套 `pabl_ota_bridge` 模块后才能生效；未安装模块时，NO_AVB + 更名分区 + 尾随内核布局下系统更新无法正常工作（模块构建与安装见下文「配套 Magisk 模块」）。

## 卸载 / 还原原厂

1. 进入官方 Bootloader 的 Fastboot 模式，刷回原厂分区表（`gpt_both4.bin` 见 Release 附件，或取自官方固件包）：

```powershell
fastboot flash partition:4 gpt_both4.bin
```

2. 执行一次官方线刷包（如 `OS4.0.4.0.XOLCNXM`）中的 `flash_all.bat`，即可把所有改动过的分区（`abl`、`boot`、`vbmeta`、`pvmfw` 等）刷回原厂镜像，并恢复官方引导。

- 刷回原厂分区表后，分区名恢复为 `vbmeta_a` / `pvmfw_a` / `pvmfw_b`，原厂 ABL 与系统即可正常识别。
- `flash_all.bat` 会连同 `userdata.img` / `metadata.img` 一起刷写，设备数据将被清空，请先备份。

## 配套 Magisk 模块（自行构建）

出于上游合规要求，本分支不随仓库分发预编译模块 ZIP，请使用本分支源码自行构建。

在 WSL2 中（需准备 Android NDK r29，默认 `$HOME/ndk/android-ndk-r29`）执行：

```bash
bash android_ota/build_module.sh
```

产物为 `android_ota/output/pabl_ota_bridge.zip`（`id=pabl_ota_bridge`），同时同步至 `output/target/common/pabl_ota_bridge.zip`。构建完成后在 Magisk / KernelSU 管理器中直接刷入该 ZIP；首次开机会自动捕获现役 `abl`/`xbl` 到 `/data/adb/pabl_ota/pinned/`。

- 用途：在 NO_AVB + 尾随内核布局下保留全量 / 增量 OTA 能力（更名分区 `xbmeta_a` / `qvmfw_*` 透明映射、尾随内核与 `init_boot` 保护、`pinned_partitions` 钉住 `abl`/`xbl`、`adb reboot pabl` 直达 PABL-FB 菜单等）。
- 注意：系统 OTA（全量 / 增量）仅在安装本模块后生效，未安装时请勿依赖系统 OTA 更新。
- 用法、配置与限制见 [Android OTA Bridge](docs/android_ota/android-ota-bridge.md) 与 [pabld 命令手册](docs/android_ota/pabld-cli.md)。

## 验证状态

本分支已在真机完成主要流程验证，仍有部分项目待补测（见下方列表），使用风险自负。

- 静态校验：`extract_dxe.py` 提取与补丁哈希校验通过（64 个原厂 DXE、8 个补丁、73 个 RawFiles），`verify_rebuilt_images.py --device-spec sm8735/xiaomi-onyx` 输出 `ALL VERIFICATION CHECKS PASSED.`（含 v3.1 新 UI/i18n 断言）。
- 真机（PABL-FB 与 NO_AVB）：
  - PABL-FB 菜单启动、尾随内核刷入与尾随引导进入内核正常（`v3.0.0` 与 `v3.1.0` 构建均测过；同步主线后的 `v3.1.0 #263` 竖屏新 UI 主菜单与设备信息页已验证）。
  - 默认 GREEN 模式：清除 `metadata` / `userdata` 后首次开机成功，`/proc/bootconfig` 为 `verifiedbootstate = "green"`、`keymaster = "1"`（`xbmeta_a` 带 `VERIFICATION_DISABLED`，不输出 `vbmeta.*` / `veritymode` 行属正常），`/data` 正常解密挂载，KeyMint 与锁屏可用，多次重启正常。
  - `noavb-orange` 模式：无需清除数据即可解密原 `/data` 并完成开机（20s 左右 `boot_completed`）；默认 GREEN 模式启动原解锁态加密数据会落入 recovery，需清除数据或改用 orange 模式。
  - 系统兼容：`OS4.0.4.0` 官方系统与基于其底层的 `OS4.0.100.2` 移植包均可正常启动，日常使用（含 Google 服务与 Play Integrity 检查）正常；Play Integrity `BASIC` / `DEVICE` / `STRONG` 三项通过，NO_AVB 模式下系统「设备解锁状态」显示「当前设备已锁定」。
- 真机（`pabl_ota_bridge` 模块与 OTA）：更名分区别名（`xbmeta_a` / `qvmfw_a` / `qvmfw_b`）、`update_engine` hook、VBH 同步（`VALID`）、`ksud_init_boot` 插件与 `Full OTA Ready: READY` 已确认正常；在安装配套 `pabl_ota_bridge` 模块后，系统全量 OTA 实测通过（A→B 与 B→A 反向均已验证），重启后正常切换槽位并进入系统，数据与 Root 保留（系统 OTA 必须安装该模块后才生效）；`Incr OTA Ready` 需导入原厂 `abl` / `xbl` 基线后可用。
- 待补测 / 已知限制：增量 OTA 尚未实测；部分维护命令（`pabl_fb` 前段更新等）未逐项记录。

## 文档导航

- [onyx 适配说明](docs/adaptation/xiaomi-onyx.md)：设备档案、DXE 补丁、内存映射、固件哈希、验证记录与实机照片。
- [小米设备适配速查](docs/adaptation/xiaomi.md)：通用小米设备适配要点（厂商扩展、HyperOS 4 一阶段补丁、顶部安全区与 HWFence 隔离），各机型档案见 [小米设备适配情况](docs/adaptation/xiaomi/status.md)（含 onyx 的 `docs/adaptation/xiaomi/sm8735/onyx.md`）。
- [新设备适配完整指南](docs/adaptation/new-device-guide.md)：解包、内存映射、DXE 补丁逆向与声明式建档全流程。
- [启动流程、菜单与分区状态管理](docs/boot-and-partition-management.md)：BDS 启动链路、`misc` 持久化标志、VerifiedBoot 状态与 A/B 槽位保护。
- [重启方式矩阵](docs/reboot-matrix.md)：各启动目标下的模式切换与重启速查表。
- [NO_AVB 场景下的 Android 引导实现与限制](docs/android-no-avb-boot.md)：无 `vbmeta` 槽位下引导 Android 与密钥上下文对齐说明。
- [Fastboot 扩展命令与安全门控](docs/fastboot-commands.md)：尾随内核、`pabl_fb`、分区导出、RPMB 与 OEM 命令速查。
- [Android OTA Bridge](docs/android_ota/android-ota-bridge.md) 与 [pabld 命令手册](docs/android_ota/pabld-cli.md)：OTA 兼容与自动迁移方案。
- [日志持久化与排障](docs/logging-and-troubleshooting.md)：`logfs` 日志留存与导出。
- [构建、校验、目录结构与刷入指南](docs/build-and-flashing.md)：仓库结构、WSL2 编译校验流程与发布打包。

## 许可证与合规声明

本项目采用自定义非商业个人使用许可协议，完整条款请参阅 [LICENSE](LICENSE)；上游组件归属与声明见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。本仓库不跟踪任何原厂闭源 DXE 或固件提取物，所需组件由 `scripts/extract_dxe.py` 从用户本地持有的同版本原厂固件中提取并应用补丁。
