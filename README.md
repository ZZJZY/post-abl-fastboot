<p align="center">
  <img src="docs/assets/pabl-fb-logo.svg" alt="PABL-FB Logo" width="160" height="160">
</p>

# Post-ABL Fastboot (PABL-FB) — Redmi Turbo 4 Pro (onyx) 适配分支

本仓库的 `onyx-support` 分支基于上游 [WASDDestroy/post-abl-fastboot](https://github.com/WASDDestroy/post-abl-fastboot) v3.0.0，沿用其 v3 声明式设备档案体系，为 Redmi Turbo 4 Pro（`onyx`）新增 `sm8735/xiaomi-onyx` 设备档案与覆盖层，可直接构建并刷入 NO_AVB PABL-FB 镜像。上游通用功能（Fastboot 扩展命令、尾随内核、OTA Bridge、重启矩阵等）与底层机制文档在本分支同样适用。

> [!CAUTION]
> 本分支为个人适配分支，尚未经过完整测试。刷机存在变砖、数据丢失、硬件损坏等风险，因使用本分支代码或镜像造成的一切直接或间接后果均由使用者自行承担，作者不承担任何责任，请仅在自行备份并确认可恢复的前提下用于个人设备。
>
> 本项目仍处于早期实验阶段（Alpha）。电池安全警告：不充分的温控和充电设置可能导致意外伤害或者设备掉电，请勿在无人看管时长期令设备处于 PABL-FB 或在 PABL-FB 充电。在未完成原厂关键分区备份、且未确认可恢复原厂引导前，切勿回锁 Bootloader 或执行 `fastboot oem lock`。

## 设备档案

| 项目 | 参数 |
| --- | --- |
| 机型 / 代号 / 型号 | Redmi Turbo 4 Pro / `onyx` / `25053RT47C` |
| SoC / 设备配置 | SM8735 / `sm8735/xiaomi-onyx`（`PakalaPkg`） |
| 原厂固件基线 | HyperOS 4 `OS4.0.4.0.XOLCNXM`（Android 17） |
| 显示 | 1280x2772，原厂面板配置 `Panel_O10U_42_02_0a` / `Panel_O10U_36_02_0b` |
| NO_AVB 旧版 abl | 取自 HyperOS 3 `OS3.0.11.0.WOLCNXM`（Android 16），仅需刷入 `abl` |
| 进入 PABL-FB 快捷键 | 同时按住音量加 + 音量减 |
| 构建产物 | `uefi_onyx_nosb_v4.img`（BootImg v4，pagesize 4096） |

本分支新增内容：

- `config/devices/sm8735/xiaomi-onyx.json`：声明式设备档案（固件提取基线、8 个原厂 DXE 驱动补丁与校验哈希、NO_AVB 静态 VBH 兜底、构建后校验断言与内存映射检查）。
- `src_overlay/Platforms/PakalaPkg/Device/xiaomi-onyx/`：设备覆盖层（DXE 清单、APRIORI、PCD、内存映射与配置映射库、ACPI/DTB 桩）。

技术细节（DXE 补丁偏移、内存映射、GPT 与固件哈希、验证记录）见 [onyx 适配说明](docs/adaptation/xiaomi-onyx.md)。

## 运行截图

![onyx 运行 HyperOS 4.0.100.2 关于本机页面](docs/assets/xiaomi-onyx-about.jpg)

Redmi Turbo 4 Pro（onyx）在默认 NO_AVB GREEN 模式下运行 HyperOS 4.0.100.2（移植包），PABL-FB v3.0.0 与配套 `pabl_ota_bridge` 模块正常工作。

## 构建与校验

构建环境与通用说明见 [构建、校验、目录结构与刷入指南](docs/build-and-flashing.md)。首次使用先初始化 WSL2 环境（`bash scripts/setup_wsl_env.sh`），然后：

```bash
python3 scripts/extract_dxe.py --device sm8735/xiaomi-onyx \
  --firmware <OS4.0.4.0.XOLCNXM 固件目录或刷机包> --skip-if-cached
bash scripts/build.sh --device sm8735/xiaomi-onyx --clean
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
fastboot flash boot output/target/product/sm8735/xiaomi-onyx/nosb_debug/images/uefi_onyx_nosb_v4.img
```

4. 刷入尾随内核：重启进入 PABL-FB 主菜单（首次启动会显示许可协议页，同意后进入菜单），在 PABL-FB 的 fastboot 下刷入对应系统版本的 `boot.img`：

```powershell
fastboot flash boot <固件目录>/images/boot.img
fastboot oem set-primary-boot android
fastboot oem boot-android
```

- 第 2、3 步也可通过 EDL 写入对应分区；第 4 步的 `fastboot flash boot` / `kernel_boot` 只写 `boot_a` 尾随区（保留前段 PABL-FB）；后续更新 PABL-FB 使用 `fastboot flash pabl_fb <uefi_onyx_nosb_v4.img>`。
- 默认 NO_AVB 模式会向 Android 与 TEE 呈现 GREEN / Locked 引导状态（硬件实际仍为解锁）。若原 `/data` 是在解锁态下加密的，默认模式会因加密上下文不匹配落入 recovery；此时可先执行 `fastboot oem noavb-orange 1`（需解锁且 DeviceInfo 有效，并在设备端确认）以 ORANGE 上下文引导，实测可免清数据直接进入系统；也可以 `fastboot -w` 清除一次数据后以默认模式启动。
- 重新进入 PABL-FB 菜单：开机时同时按住音量加 + 音量减；将默认启动目标切回 PABL-FB 使用 `fastboot oem set-primary-boot pabl` 或菜单 `Toggle Primary Boot OS`。

## 配套 Magisk 模块

PABL-FB 的配套 OTA Bridge 模块已预构建并随本分支提供：[modules/pabl_ota_bridge_onyx.zip](modules/pabl_ota_bridge_onyx.zip)（`id=pabl_ota_bridge`，`version=v3.0.0`，`versionCode=239`，282,802 字节，sha256 `7cef54fd4aaf8a592fd73cbf13ece45ee5b4bd57e5afee70bf36c67152b7caae`）。

- 用途：在 NO_AVB + 尾随内核布局下保留全量 / 增量 OTA 能力（更名分区 `xbmeta_a` / `qvmfw_*` 透明映射、尾随内核与 `init_boot` 保护、`pinned_partitions` 钉住 `abl`/`xbl`、`adb reboot pabl` 直达 PABL-FB 菜单等）。
- 安装：在 Magisk / KernelSU 管理器中直接刷入该 ZIP；首次开机会自动捕获现役 `abl`/`xbl` 到 `/data/adb/pabl_ota/pinned/`。
- 用法、配置与限制见 [Android OTA Bridge](docs/android_ota/android-ota-bridge.md) 与 [pabld 命令手册](docs/android_ota/pabld-cli.md)；构建方式为 `bash android_ota/build_module.sh`（需 Android NDK r29），产物与源码重建结果一致。

## 验证状态

本分支尚未经过完整测试，以下为当前已有的验证记录；完整 OTA 流程等项目仍待补测，使用风险自负。

- 静态校验：`extract_dxe.py` 提取与补丁哈希校验通过（64 个原厂 DXE、8 个补丁、73 个 RawFiles），`verify_rebuilt_images.py --device-spec sm8735/xiaomi-onyx` 输出 `ALL VERIFICATION CHECKS PASSED.`。
- 真机（PABL-FB 与 NO_AVB）：
  - PABL-FB 菜单启动、尾随内核刷入与尾随引导进入内核正常。
  - 默认 GREEN 模式：清除 `metadata` / `userdata` 后首次开机成功，`/proc/bootconfig` 为 `verifiedbootstate = "green"`、`keymaster = "1"`（`xbmeta_a` 带 `VERIFICATION_DISABLED`，不输出 `vbmeta.*` / `veritymode` 行属正常），`/data` 正常解密挂载，KeyMint 与锁屏可用，多次重启正常。
  - `noavb-orange` 模式：无需清除数据即可解密原 `/data` 并完成开机（20s 左右 `boot_completed`）；默认 GREEN 模式启动原解锁态加密数据会落入 recovery，需清除数据或改用 orange 模式。
- 真机（`pabl_ota_bridge` 模块）：更名分区别名（`xbmeta_a` / `qvmfw_a` / `qvmfw_b`）、`update_engine` hook、VBH 同步（`VALID`）、`ksud_init_boot` 插件与 `Full OTA Ready: READY` 已确认正常；`Incr OTA Ready` 需导入原厂 `abl` / `xbl` 基线后可用。
- 待补测：完整 OTA 流程（全量 A→B / B→A 迁移与切槽、增量 OTA）及部分维护命令（`pabl_fb` 前段更新等）。

## 文档导航

- [onyx 适配说明](docs/adaptation/xiaomi-onyx.md)：本分支新增设备档案、DXE 补丁、内存映射与固件哈希。
- [小米设备适配速查](docs/adaptation/xiaomi.md)：通用小米设备适配要点（haotian / dada / warsaw / mayfly）。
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
