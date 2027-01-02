# PABL-FB GUI 与 Fastboot CLI 功能差异清单（TODO）

本文档对比 `oem help`（真值来源：`src_overlay/Platforms/QcomModulePkg/Resources/fastboot_help.json`，构建期由 `scripts/gen_fastboot_oem_help.py` 与 `FastbootCmds.c`、`OemPlatformLib*.c` 做 1:1 校验）和当前 PABL-FB GUI（`PablUiModel.c`、`PablUiConsole.c`、`PablUiMinimal.c`、`MenuKeysDetection.c`）的可操作/可读取功能差异，作为后续补齐工作的追踪清单。

> [!NOTE]
> `oem toggle-log-display [0|1]` 的等效 GUI 开关正在由其他工作流并行实现中（当前工作区已出现 `TOGGLE_SCREEN_LOG` 与设置页相关改动），本文档将其标记为进行中，本次扫描未修改任何代码文件或触发构建。

## 1. CLI 独有功能（`oem help` 存在，GUI 暂无入口）

### 1.1 建议优先补齐到 GUI 的配置与控制项

| 状态 | Fastboot CLI 命令 | 说明 | 建议 GUI 位置 |
| --- | --- | --- | --- |
| [ ] | `oem record-early-klog [0|1]` | 查询/持久开关 t=0 ramoops 早期内核日志 | 设置页 |
| [ ] | `oem boot-wdog [0|1|default]` | 查询/持久开关启动阶段硬件看门狗保护 | 设置页 |
| [ ] | `set_active <a|b>` | 切换活动 A/B 启动槽位（`MenuKeysDetection.c` 已有 `ALTERNATESLOT` / `ALTERNATE_SLOT` 处理逻辑，但菜单未注册磁贴） | 重启页或设置页 |
| [ ] | `oem boot-recovery` | 直接使用尾随内核引导进入 Recovery（GUI 目前仅有 `reboot-recovery`） | 重启页 |

### 1.2 建议补齐为只读详情页或受控诊断项

| 状态 | Fastboot CLI 命令 | 说明 | 建议 GUI 位置 |
| --- | --- | --- | --- |
| [ ] | `oem rpmb-info [all]` | 查看 RPMB 来源、密钥、FRS 与回滚索引详情（RPMB 子页目前只有写操作） | RPMB 子页（详情弹窗或独立视图） |
| [ ] | `oem verify-oem-rot` | 查看 VB 模式、OEM RoT、VBH 链与尾随内核公钥匹配详情（GUI DevInfo 仅显示一行摘要） | 设备信息页扩展或诊断页 |
| [ ] | `oem super-partition-state [all]` | 查看 `super` liblp 元数据、extents 与健康详情（GUI DevInfo 仅显示一行摘要） | 设备信息页扩展或诊断页 |
| [ ] | `flashing get_unlock_ability` | 显式查询 FRP/解锁能力状态 | RPMB 子页或设备信息页 |
| [ ] | `snapshot-update cancel|merge` | 查询或取消/合并 Virtual A/B 快照更新状态（GUI DevInfo 仅提示未合并状态） | 诊断页或确认菜单 |
| [ ] | `oem migrate-gpt [dry-run|apply]` | 检查（`dry-run`）或迁移旧版孔洞 LUN4 GPT（`apply` 需二次确认） | 诊断页（高风险操作需确认） |
| [ ] | `oem wdog-test [status|probe|bite [ms]]` | 查询/探测 Gunyah 硬件看门狗 SMC 状态（`bite` 为主动咬合测试，需谨慎） | 诊断页（优先开放 `status`/`probe`） |
| [ ] | `oem oemowninfo-get <field>` | 联想设备专属：按字段读取 `oemowninfo`（GUI 仅展示部分摘要行） | 联想设备信息扩展视图 |

### 1.3 强依赖主机传输或默认隐藏（通常无需做成 GUI）

| 类别 | Fastboot CLI 命令 | 原因 |
| --- | --- | --- |
| 主机传输 | `boot <img.bin>` | 需要主机通过 USB 下发内存启动镜像 |
| 刷写/擦除 | `flash:` / `erase:`（含 `pabl_fb`、`kernel_boot`、`raw_boot`、`raw_abl`、`<part>_ab`、`partition:<LUN>`、`partition-erase:<LUN>`） | 需要主机上传镜像或分区表 |
| 分区导出 | `fetch <part>[:off[:sz]] <out.img>` | 需要主机接收导出的分区数据 |
| 协议/帮助 | `getvar <var|all>`、`oem help [topic|keyword]` | 面向 Fastboot 主机与脚本交互 |
| CLI 门控 | `oem allow-rpmb-operations [0|1]` | 仅用于保护 CLI RPMB 写命令；GUI 已使用独立确认菜单门控 |
| 原厂隐藏项（`stock`） | `oem enable-charger-screen`、`oem disable-charger-screen`、`oem off-mode-charge`、`oem select-display-panel`、`oem set-hw-fence-value`、`oem set-gpu-preemption`、`oem audio-framework` | `oem help` 默认隐藏的高通原厂 `DeviceInfo` 调试项 |

## 2. GUI 独有功能（GUI 存在，`oem help` 无对应命令）

| 状态 | GUI 功能 | 涉及位置 | CLI 侧现状与建议 |
| --- | --- | --- | --- |
| [ ] | 实时/上一轮环形日志查看器（`MU_RING_LOG` Live / Prev） | Console 日志页、Minimal UI、`PablLogReader.c` | CLI 无读取内存 `MU_RING_LOG` 的 `oem` 命令；可评估新增只读导出或打印摘要命令 |
| [ ] | 用户许可协议查看、同意、拒绝与重读 | `VIEW_LICENSE_TERMS`、`LICENSE_TERMS_ACCEPT` / `DECLINE`、`REREAD_LICENSE_TERMS` | CLI 无查询或操作协议状态的 `oem` 命令 |
| [ ] | 易失语言切换（不写入 `misc`） | 拒绝协议页 `TOGGLE_UI_LANGUAGE_VOLATILE` | `oem set-ui-lang` 仅支持持久化写入 |
| [ ] | 固件更新可用提示详情（版本名与版本号） | Console 主页告警横幅、设备信息页（`IsPostAblUpdateAvailable()`） | `oem help` 无对应一键查询命令 |
| [ ] | 设备信息看板综合展示（电池实时电压/低电告警、深夜 RTC 提示、厂商扩展行） | `PablUiCollectDeviceInfoRows()` | 部分字段散落在 `oem device-info` 与 `getvar`，缺乏等价的一体化输出 |
| [ ] | 极简界面（Minimal UI）单屏状态 + 实时跟踪日志 | `PablUiMinimal.c` | CLI 仅能通过 `oem set-ui-mode` 切换偏好，无法直接触发或查看界面内容 |

> [!TIP]
> 扫描中顺带发现：`FastbootMenu.c` 已提供 `ToggleFastbootLogSource()` 用于在 Live 与 Prev 环形日志之间切换，但 `PablUiInitLogsPage()` 目前仅注册了返回主菜单磁贴。后续完善日志页时可确认是否需要将日志源切换暴露为显式菜单项。

## 3. 已对齐功能速查（供核对）

| 领域 | CLI 命令 | GUI 对应入口 | 状态 |
| --- | --- | --- | --- |
| 启动/电源 | `continue`、`oem reboot-post-abl`、`reboot-bootloader`、`reboot-recovery`、`reboot-fastboot`、`oem boot-android`、ESP 启动、`oem reboot-edl`、`oem poweroff` | 主页“启动”磁贴、重启子页 | 已对齐 |
| 默认启动目标 | `oem set-primary-boot [android|esp|pabl]` | 设置页“默认启动系统” | 已对齐 |
| 解锁与 RPMB 写操作 | `flashing unlock|lock|unlock_critical|lock_critical`、`oem toggle-oem-unlock`、`oem clearindex`、`oem toggle-region`（联想） | RPMB 子页（写操作含屏幕确认） | 已对齐 |
| VB 模式开关 | `oem avb2-passthrough [0|1]`、`oem noavb-orange [0|1]` | 设置页条件项（含屏幕确认） | 已对齐 |
| 界面与启动提示 | `oem set-ui-lang`、`oem set-ui-mode`、`oem set-color-mode`、`oem set-boot-splash` | 设置页 | 已对齐 |
| 早期屏幕日志开关 | `oem toggle-log-display [0|1]` | 设置页（`TOGGLE_SCREEN_LOG`） | 进行中（并行实现中） |
