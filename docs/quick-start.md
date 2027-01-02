# 快速开始指南

[返回 README](../README.md)

本指南面向首次安装 PABL-FB 的用户，完整覆盖从准备受支持固件、读出并修补 LUN4 分区表、备份关键数据、刷入 PABL-FB 与尾随内核、调整启动目标与 GREEN/ORANGE 启动模式，到从 PABL-FB 完整恢复原厂的全部流程。

> [!IMPORTANT]
> 不支持 OPPO/OnePlus/realme 设备，它们的 NO_AVB 路径依旧引用 VBData 结构体，造成空指针解引用，整机会直接崩溃，然后由看门狗重启。

> [!CAUTION]
> 本项目仍处于早期实验阶段（Alpha）。
>
> **电池安全警告：不充分的温控和充电设置可能导致意外伤害或设备硬件损坏，请勿在无人看管时长期令设备处于 PABL-FB 或在 PABL-FB 充电。**
>
> 在同系统版本与安全补丁级别下，从原厂 Android 刷入本固件以及后续恢复完整原厂引导与分区表均已实机验证支持双向保留用户数据，即使系统更新覆盖了 PABL-FB 也不会导致数据丢失；**但任何底层分区与分区表操作均存在意外变砖或数据损毁风险，操作前务必完整备份关键分区与个人数据。**

## 1. 找到受支持的固件

PABL-FB 需要设备当前的底层引导链支持 `NO_AVB` 路径：

- 固件版本建议：建议使用 2026 年 2 月之前发布的官方固件版本；对于在 2026 年 2 月之后才发布的受支持设备，优先选用接近出厂版本的官方固件。
- 需要提取的分区：大部分设备只需要替换 `abl`（在刷机包中常见为 `abl.img` 或 `abl.elf`），极小部分设备还需要配套的 `xbl`（常见为 `xbl.img` 或 `xbl_s.melf`）才能正常进入 NO_AVB。
- 按需提取工具：面对体积较大的 `.tgz` 线刷包或在线/本地 Android OTA 卡刷包，可使用仓库自带的 `scripts/firmware_archive.py` 或 `scripts/payload_extract.py` 仅提取轻量引导镜像，无需解压完整的 `super.img`（用法详见 [构建、校验、目录结构与刷入指南](build-and-flashing.md)）。

## 2. 读出并修补分区表（LUN4 GPT）

需要通过 Android 提权（Root + ADB）或者 EDL（高通 9008）读出 UFS LUN4 的主要分区表（`PrimaryGPT` / `gpt_main4`）和备份分区表（`BackupGPT` / `gpt_backup4`），然后使用仓库附带的 `scripts/gpt_tool.py` 进行 `noavb-rename` 零空洞更名修补（将 `vbmeta_a` 重命名为 `xbmeta_a` 并设回非活动 TypeGUID，如有 `pvmfw_a` / `pvmfw_b` 则分别重命名为 `qvmfw_a` / `qvmfw_b`，保持表项连续无空洞）。

仓库已提供两个配套脚本，可按当前环境选择：

### 方式 A：Android 提权读出分区表并一键修补（`scripts/dump_lun4_gpt.py`）

若设备已在 Android 下获取 Root 权限并连接 ADB，可使用 `scripts/dump_lun4_gpt.py` 自动探测 LUN4 整盘设备、只读导出并校验原厂主/备分区表（`gpt_main4.bin`、`gpt_backup4.bin` 与元数据 `gpt_meta.json`），并直接一键生成修补后的分区表：

```shell
# 仅只读导出并校验原厂 LUN4 主/备分区表
python scripts/dump_lun4_gpt.py -o gpt_backup

# 导出原厂备份，同时按当前活动槽位一键生成零空洞更名后的主/备分区表及 Fastboot 双端镜像
python scripts/dump_lun4_gpt.py -o gpt_work --patch noavb-rename --slot keep --fastboot-both

# 如需同时生成 Slot A 与 Slot B 两套镜像（生成 Fastboot_GPT_both4_A.bin / Fastboot_GPT_both4_B.bin）
python scripts/dump_lun4_gpt.py -o gpt_work --patch noavb-rename --slot both --fastboot-both
```

常用参数说明：

- `-o / --out-dir`：输出目录，始终完整保留原始只读导出的 `gpt_main4.bin` 与 `gpt_backup4.bin`。
- `--patch <none|noavb-rename|restore>`：可选生成修补后或还原回原厂命名的分区表（默认 `none` 仅导出）。
- `--slot <keep|a|b|both>`：指定目标活动槽位（默认 `keep` 保持当前活动槽位不变）。
- `--fastboot-both`：额外生成 45,056 字节紧凑双端镜像，可直接配合小米/高通风格 `fastboot flash partition:4` 刷入。
- `-s / --serial` 与 `--disk`：多台 ADB 设备连接时指定序列号，或手动指定整盘节点（默认通过 `/dev/block/by-name/*` 自动发现）。

### 方式 B：离线修补 EDL 或其他工具读出的分区表（`scripts/gpt_tool.py`）

若通过 EDL（9008）或其他工具读出了原厂 `gpt_main4.bin` 与 `gpt_backup4.bin`，可使用 `scripts/gpt_tool.py` 进行离线校验与修补：

```shell
# 检查与校验读出的原厂分区表
python scripts/gpt_tool.py inspect gpt_main4.bin
python scripts/gpt_tool.py verify gpt_main4.bin

# 生成可供 Fastboot 刷入的 45,056 字节双端零空洞更名分区表（同时输出 A/B 两个槽位版本）
python scripts/gpt_tool.py patch gpt_main4.bin --mode noavb-rename --both --fastboot-both --out-dir patched_gpt

# 若通过 EDL 刷入已展开的真机分区表，生成成对的主/备分区表（保持当前槽位或使用 --both）
python scripts/gpt_tool.py patch gpt_main4.bin --mode noavb-rename --with-backup --out-dir patched_gpt
```

> [!TIP]
> 若你的设备此前使用旧版“删除 `vbmeta_a` 打洞”分区表布局，升级新版 PABL-FB 或 OTA Bridge 模块时可通过 `customize.sh` 自动备份并迁移，或手动运行 `pabld migrate-gpt --apply` / `fastboot oem migrate-gpt` 完成无损升级。

## 3. 备份必要数据到电脑

在执行任何写入操作前，务必将以下文件与数据完整备份到电脑并确认可正常读取：

- 原厂 `abl` 分区镜像（当前系统版本）
- 原厂 `boot` 分区镜像（当前系统版本，稍后将作为尾随内核刷入，也是恢复原厂的必备文件）
- 原厂 LUN4 主分区表（`gpt_main4`）和备份分区表（`gpt_backup4`）
- 原厂 `xbl` 分区镜像（如果设备需要使用受支持固件中的配套 `xbl`）
- **用户数据，尤其是工作资料、支付信息、密码管理器、身份认证器、加密数据等可能无法上云的数据**

建议尽可能完成关键分区全量备份；如果当前机型拥有自由可用的 EDL（9008）通道，刷机前请先确认 EDL 环境工作正常。

## 4. 使用原厂 Bootloader 刷入

> [!NOTE]
> 较新的联想设备可能极致裁剪了 Fastboot 命令处理器，因此不支持本方法。一些设备可能不支持使用 Fastboot 更新 GPT，对于这些设备必须使用 EDL 或 Android 提权刷入。必须解锁 Bootloader 才能在**原厂** Fastboot 使用刷入命令。

### 通过原厂 Fastboot 刷入（小米风格）

将设备重启至原厂 Fastboot 模式并连接电脑，确认准备好的 `<generated_gpt_4_both.bin>`（由 `dump_lun4_gpt.py` 或 `gpt_tool.py --fastboot-both` 生成，并与当前活动槽位匹配）、`<abl.img>`、`<pabl_fw.img>`（对应机型的 PABL-FB 镜像）及可选的 `<xbl.img>` 均已核对无误后，按顺序执行：

```shell
fastboot flash abl <abl.img>
fastboot flash boot <pabl_fw.img>
fastboot flash partition:4 <generated_gpt_4_both.bin>
# （可选）仅在当前设备必须使用配套 XBL 时执行
fastboot flash xbl <xbl.img>
```

### 不支持原厂 Fastboot 时的替代方式

- EDL（9008）刷入：通过高通 9008 工具将 `<abl.img>`、`<pabl_fw.img>`（写入当前活动槽位的 `boot_a` 或 `boot_b`）、修补后的 LUN4 主/备分区表（及可选的 `<xbl.img>`）写入对应分区，详见 [构建、校验、目录结构与刷入指南](build-and-flashing.md)。
- Android 提权直刷：已获取 Root 的设备可参考 `scripts/flash_pabl_android.py`（默认只读 dry-run 演练，写盘前自动备份目标分区与原厂 GPT 并逐项回读校验 SHA-256，实际写入需同时传入 `--apply --confirm-serial <SERIAL>`）。

> [!CAUTION]
> **切勿向错误的机型刷入其他设备的 PABL-FB 镜像，也严禁在 EDL 模式下刷入未校验或与当前 UFS Boot LUN 槽位不匹配的分区表，否则可能导致无法启动或设备永久变砖。**

## 5. 启动到 PABL-FB

刷入完成后执行重启命令（使用 EDL 刷入的则通过 EDL 工具重启）：

```shell
fastboot reboot
```

开箱默认配置为直接启动进入 PABL-FB，以便验证刷入与 NO_AVB 环境是否正常。如果一切正常，设备会依次出现以下画面：

1. 开机 Logo 画面下方短暂闪过 PABL-FB 加载提示语：

   ![加载提示语](assets/pabl_execution_indicator.png)

2. 随后进入首次启动的 PABL-FB 用户许可协议界面：

   ![PABL-FB 首次启动用户许可协议界面](assets/pabl_license_terms.png)

如果屏幕出现黄色报错信息与寄存器转储：

1. 可能是遇到了偶发竞态条件，可长按电源键 + 音量减强制复位重试一次（小米设备在遇到异常时通常会自动重置）。
2. 如果问题持续复现，说明当前固件组合（`abl` / `xbl`）不支持 NO_AVB 启动状态，或 LUN4 分区表未被正确修补，请通过 EDL 核查或恢复备份。

## 6. 阅读用户协议与语言切换

首次进入 PABL-FB 时会展示非商业个人使用许可协议，请**仔细阅读**全部条款与风险提示：

- 按键控制：使用音量键（音量加/减）移动焦点选择，按电源键确认。
- 语言切换：首次启动的协议界面默认以简体中文显示，右上角设有语言切换按钮（`Lang: EN` / `语言: 中文`）。建议先用音量键选中该按钮并按电源键切换到你的目标语言，再逐条阅读协议全文。
- 确认条款：同意条款按钮需等待 10 秒倒计时结束后才可激活；倒计时结束后选中「同意条款并继续」并按电源键，即可进入 PABL-FB 主菜单（后续可随时在 `PABL 设置 > 用户协议` 重新查阅）：

  ![首次启动 PABL-FB 主菜单](assets/pabl_first_boot.png)

- 如不同意条款：可直接选中「不同意条款，进入恢复原厂模式」并按电源键，进入仅限恢复原厂的受限环境（自动免除 `partition:4`、`raw_abl`、`xbl` 与 `raw_boot` 的关键分区门控，方便立刻刷回原厂，也可随时选择重读条款或关机）。

## 7. 刷入尾随内核

为了启动进入 Android，必须向 PABL-FB 的尾随内核区刷入一个可用的 Android Boot Image，建议直接使用第 3 步备份的原厂 `boot.img`。

> [!TIP]
> 尾随内核（Trailing Kernel）
>
> PABL-FB 存放在 `boot` 分区前段，以 96 MiB 大小的 `boot` 分区为例，刷入 PABL-FB 后的内部布局如下：
>
> ![刷入 PABL-FB 后的 boot 分区结构示意图](assets/boot_partition_layout_zh_cn.png)
>
> 在 PABL-FB 环境下，`fastboot flash boot` 会自动保护前段 PABL-FB 并重定向写入尾随内核区，开机时再由 PABL-FB 跳转加载该偏移内核。

在 PABL-FB 界面保持连接电脑，执行以下命令刷入尾随内核：

```shell
fastboot flash boot <boot.img>
```

也可以使用等价的显式目标名（两者均自动检测当前活动槽位，也可附加 `_a` 或 `_b` 后缀）：

```shell
fastboot flash kernel_boot <boot.img>
```

> [!NOTE]
> 如果手动指定刷入槽位（如 `boot_a` 或 `kernel_boot_b`），目标槽位必须已经安装 PABL-FB，否则刷入操作会被拒绝。

## 8. 在 PABL-FB 浏览选项

在 PABL-FB 图形化菜单中统一使用物理按键导航：

- 音量加 / 音量减键：向前或向后切换选中磁贴或选项（磁贴超过一屏时自动翻页滚动）。
- 电源键：确认进入当前子菜单、执行动作或切换设置项（部分敏感操作会弹出二次确认页）。

全部菜单层级与功能导航如下：

```mermaid
flowchart LR
    MAIN["主菜单 (Main Menu)"] --> START["01 启动系统 (START)<br/>按当前默认启动目标引导"]
    MAIN --> REB["02 重启选项 (Reboot Options)"]
    MAIN --> RPMB["03 RPMB 选项 (RPMB Options)<br/>仅 NO_AVB 机型可见"]
    MAIN --> INFO["04 设备信息 (Device Info)<br/>硬件/槽位/尾随启动/Super/电压"]
    MAIN --> LOGS["05 系统日志 (System Logs)<br/>实时/上次环形日志，音量键翻页"]
    MAIN --> SET["06 PABL 设置 (PABL Settings)"]

    REB --> REB_LIST["PABL-FB / Bootloader / 恢复模式 /<br/>FastbootD / Android / UEFI ESP /<br/>9008 (EDL) / 关机 / 返回上级"]
    RPMB --> RPMB_LIST["清除防回滚 / 切换区域锁(部分机型) /<br/>OEM 解锁开关 / 解锁或回锁 BL /<br/>解锁或回锁关键分区 / 返回上级"]
    SET --> SET_LIST["默认启动系统 / 界面语言 / 界面模式 /<br/>NO_AVB ORANGE(或 AVB2 透传) /<br/>用户协议 / 开机提示 / 色彩模式 / 返回上级"]
```

## 9. 切换启动目标

此时默认启动系统仍是开箱调试用的 `Post-ABL Fastboot`，如果不修改，每次开机都会停留在 PABL-FB 菜单。请按以下任一方式将默认启动系统切换为 Android（如需引导 UEFI ESP 也可按需切换）：

- 在设备端操作：通过音量键选中主菜单中的 `PABL 设置`（`PABL Settings`）并按电源键进入，在首项 `默认启动系统`（`Primary Boot OS`）上按电源键循环切换，直到状态显示为 `Android (尾随启动)`（`Android (Trailing Boot)`）；如需顺手切换界面语言，也可以选中第二项 `界面语言` 按电源键在简体中文与 English 之间切换：

  ![在 PABL 设置中将默认启动系统切换为 Android](assets/primary_boot_os_android.png)

- 在电脑端操作：

  ```shell
  fastboot oem set-primary-boot android
  ```

切换为 Android 后，后续如需再次进入 PABL-FB，可在开机时按住快捷键（默认音量减，小米机型为同时按住音量加和音量减），或参阅 [重启方式矩阵](reboot-matrix.md)。

## 10. 调整合适的启动模式（GREEN / ORANGE）

在 `PABL 设置`（`PABL Settings`）中存在 `NO_AVB ORANGE` 开关（默认关闭，即默认以 `GREEN` 模式引导）：

- 对于希望保留现有用户数据测试固件的**解锁**用户：请在 `PABL 设置` 中选中 `NO_AVB ORANGE` 并按电源键确认开启（或执行 `fastboot oem noavb-orange 1` 并在设备端按键确认），切换到 ORANGE 模式试启动。
- 对于希望 Spoof GREEN（在解锁设备上模拟 GREEN/Locked 环境）或者回锁使用的用户：保持默认关闭状态（GREEN 模式）即可。

### KeyMint 密钥派生公式与状态对照矩阵

Android FBE 用户数据加密密钥由硬件 KeyMint 结合启动阶段传入的 Root of Trust 摘要（`RotDigest`）、32 字节 Factory Reset Secret（`FRS`）与硬件根密钥派生出 Key Wrapping Key（KWK）。`GREEN` 与 `ORANGE` 两种模式向 KeyMint 传入的摘要定义如下：

- GREEN 模式（`IsUnlocked = 0x00`，已上锁或 Spoof GREEN）：
  `RotDigest = SHA256(OEM_PublicKey || 0x00)`，`BootStateDigest = SHA256(OEM_PublicKey)`，`VerifiedBootState = GREEN`，`DeviceLocked = TRUE`
- ORANGE 模式（`IsUnlocked = 0x01`，已解锁真实 ORANGE）：
  `RotDigest = SHA256(0x01)`，`BootStateDigest = 0x00...00`（32 字节全零），`VerifiedBootState = ORANGE`，`DeviceLocked = FALSE`

当 PABL-FB 的启动模式与实机 Bootloader 状态（以及现有 `/data` 初始化时的状态）组合时，呈现如下 2×2 对照关系：

| PABL-FB 启动模式 \ 实机状态 | 实机 Bootloader 已上锁（原厂 GREEN 加密 `/data`） | 实机 Bootloader 已解锁（原厂 ORANGE 加密 `/data`） |
| --- | --- | --- |
| GREEN 模式（默认，`NO_AVB ORANGE` 关闭） | 匹配：KeyMint KWK 与原厂完全一致，可直接无损解密并保留原有 `/data`，且支持回退原厂无损保数据。 | 错配（Spoof GREEN 场景）：原 `/data` 按 `SHA256(0x01)` 加密，而当前以 `SHA256(OEM_PublicKey \|\| 0x00)` 引导，KWK 不一致导致 `vold` 解密失败并重启进 Recovery。若打算长期使用 Spoof GREEN 或后续回锁，须先 `fastboot -w` 清数据重建 `/data`；若想保留原数据，切回开启 `NO_AVB ORANGE` 即可。 |
| ORANGE 模式（`NO_AVB ORANGE` 开启） | 禁止且错配：固件在菜单、Fastboot 命令与启动注入点实施多重硬门控，实机已上锁时隐藏并拒绝开启 ORANGE 模式（强制走 GREEN 路径）；即使在解锁态以 ORANGE 建立 `/data` 后再回锁，强制切回 GREEN 也会因 RoT 不一致无法解密旧数据。 | 匹配：KeyMint KWK 与原厂解锁态一致，可在不清空用户数据的前提下直接启动 Android 测试固件。 |

关于 ORANGE 模式局限性与错配恢复的补充说明：

- ORANGE 模式的局限性：开启 `NO_AVB ORANGE` 后，系统会真实上报 `verifiedbootstate=orange` 与 `vbmeta.device_state=unlocked`，无法伪装为锁定态，也不适用于依赖 GREEN/Locked 状态的完整性校验（例如 Play Integrity Strong Integrity 等）；若日后决定转为 Spoof GREEN 或回锁使用，需要关闭 `NO_AVB ORANGE` 并清空重建 `/data`。
- 模式错配完全可恢复：只要没有执行 `fastboot -w` 或在 Recovery 中点击清除数据，因 GREEN / ORANGE 模式选错造成的开机无法解密重启进入 Recovery 并不会破坏磁盘上的原始加密数据。只需重新进入 PABL-FB，在 `PABL 设置` 中将 `NO_AVB ORANGE` 切换回与原 `/data` 一致的模式（或执行 `fastboot oem noavb-orange 0` / `1` 并确认），即可恢复正常解密开机。

更深入的 KeyMint / SPU / VerifiedBootHash 原理见 [NO_AVB 场景下的 Android 引导实现与限制](android-no-avb-boot.md)。

## 11. 启动到 Android

完成上述配置后，在 `PABL 设置` 中选中 `返回上级` 回到主菜单，选中首项 `启动系统`（`START`）并按电源键即可启动进入 Android。

## 12. Root 并安装辅助模块以恢复全量和增量更新

为了确保后续全量与增量 OTA 均能正常执行并自动维护尾随内核与基线，请自行刷入 KernelSU 或同系列 Root 方案并在管理器中安装仓库 Release 随附的 `pabl_ota_bridge.zip` 辅助模块（默认使用本项目的用户已具备自行获取 Root 与安装模块的能力，模块细节与 WebUI 用法请参阅 [Android OTA Bridge 文档](android_ota/android-ota-bridge.md)）。

## 13. 从 PABL-FB 恢复原厂

如需卸载 PABL-FB 并完整还原至原厂引导链，请重启进入 PABL-FB（或首次未同意条款时的「仅限恢复原厂模式」），利用第 3 步备份的原厂镜像重新执行刷入流程。

> [!CAUTION]
> **恢复顺序至关重要（尤其是已锁定设备）：必须先刷回原厂 `partition:4`（恢复 `vbmeta_a`）以及曾替换过的原厂 `raw_abl` / `xbl`（请勿刷入会被保护跳过的 `abl`），最后再刷入原厂 `raw_boot` 并重启。切勿先刷入 `raw_boot` 并重启，否则设备会在 `vbmeta_a` 尚未恢复的情况下失去 PABL-FB，导致无法启动。**

如果此前通过 `dump_lun4_gpt.py` 或 EDL 备份的是原厂单端 `gpt_main4.bin`，或手头只有线刷包内的原始双端 `gpt_both4.bin`，请先用 `gpt_tool.py` 生成带合法 A/B 属性位的标准双端恢复镜像（PABL-FB 也支持在解锁 `unlock_critical` 后直接刷入单端 `gpt_main4.bin`）：

```shell
# 将原厂 gpt_main4.bin 或 gpt_both4.bin 转换为带合法 A/B 属性位的恢复镜像（输出 Stock_Fastboot_GPT_both4_A.bin / B.bin）
python scripts/gpt_tool.py patch <backup_gpt_main4_or_both4.bin> --mode restore --both --fastboot-both --out-dir restore_gpt
```

> [!CAUTION]
> **严禁直接刷入线刷包内 `boot_a`/`boot_b` 属性位全零的原始 `gpt_both4.bin` 后直接重启，否则 XBL/ABL 会判定无任何可启动槽位并黑屏。PABL-FB 现已在 `flash partition:<LUN>` 写入前自动拦截零属性或无有效可启动槽位的 GPT，并在写入成功后按新 GPT 的活动槽位自动同步 UFS Boot LUN。**

连接电脑并确认目标槽位无误后，在 PABL-FB 中按顺序刷回原厂分区（注意恢复物理 `abl` 与完整物理 `boot` 分区时必须分别使用 `raw_abl` 与 `raw_boot`，不要使用默认保护跳过的 `abl` 或重定向至尾随区的 `boot`）：

```shell
# 若在正常 PABL-FB 菜单下刷写 partition:4 / raw_abl / xbl，须先确保已解锁关键分区（unlock_critical）；
# 若处于“仅限恢复原厂模式”，上述四个恢复目标已自动豁免关键分区门控
fastboot flash partition:4 <backup_gpt_4_both.bin>
# 必须使用 raw_abl 绕过 ABL 保护（直接刷 abl 会被跳过并返回 OKAY）
fastboot flash raw_abl <backup_abl.img>
# （可选）仅在此前替换过 XBL 时执行
fastboot flash xbl <backup_xbl.img>
# 最后刷回原厂完整 boot.img（务必使用 raw_boot 覆盖整个物理 boot 分区）
fastboot flash raw_boot <backup_boot.img>
fastboot reboot
```

在同系统版本与安全补丁级别且未切换至旧补丁槽位的前提下，恢复完整原厂引导与分区表后重启即可无缝回到原厂 Android 并保留现有用户数据。
