# `pabld` 命令手册

[返回 README](../../README.md) | [Android 层 OTA 兼容与自动迁移方案](android-ota-bridge.md) | [OTA Bridge 事件总线与插件架构规范](ota-plugin-architecture.md)

设备侧二进制路径：`/data/adb/modules/pabl_ota_bridge/bin/pabld`（运行期副本位于 `/dev/pabl_ota/pabld`）。本文档按功能分组列出全部 CLI 子命令与关键选项；机制原理与部署流程请先阅读 [Android 层 OTA 兼容与自动迁移方案](android-ota-bridge.md)。

## 守护进程与生命周期

| 命令 | 用途 |
| --- | --- |
| `pabld daemon [--force-reinject] [--ue-service <svc>]` | 启动守护进程；热安装时传入 `--force-reinject` 强制重新接管 `update_engine` 私有命名空间，并通过 `--ue-service` 指定探测到的服务名（`update_engine` / `update_engine_resident` / `update_engine_lazy`）。 |
| `pabld stop-daemon [--sock <path>] [--pid-file <path>] [--timeout-ms <ms>]` | 向运行中的 `pabld` 发送 `SHUTDOWN`（不置位 `misc+0x1000` 重启标志）并校验 PID 退出，供 `hotinstall.sh` 使用。 |
| `pabld wait-ready [--sock <path>] [--timeout-ms <ms>] [--require-hook]` | 轮询 `UE_STATUS` 直至影子设备（及可选的 `update_engine` 钩子）就绪。 |
| `pabld reload [--async]` | 向运行中的守护进程发送 `RELOAD`（或 `--async` 发送非阻塞防抖合并的 `RELOAD_ASYNC`），重载配置、刷新影子 loop 设备并重新接管私有命名空间。 |
| `pabld daemon-batch [--sock <path>] [-c <cmd>]...` | 通过单次 Unix 域套接字连接向守护进程发送 `BATCH`...`END` 批量命令（未指定 `-c` 时从 stdin 逐行读取，最多 64 条；自动合并同批内重复的 `RELOAD`/`RELOAD_ASYNC`）。 |
| `pabld ota-check [--sock <path>] [--ue-pid <pid>] [--proc-root <dir>] [--boot-id-file <path>] [--completed-boot-id-file <path>] [--no-daemon]` | 检测是否存在进行中或待重启的 OTA；空闲返回退出码 `0`（`OK idle`），忙碌返回 `2`（`BUSY <reason>`），供 `customize.sh` 安装门禁使用。 |
| `pabld cleanup-preinit-mounts` | 幂等清理二阶段 `mount_all` 后不再需要的预初始化回环绑定挂载并回收 `loop29`。 |

## 状态查询、配置与基线管理

| 命令 | 用途 |
| --- | --- |
| `pabld status` | 查看基线纯净状态、当前活动槽 `boot` 容器、`misc+0x3000` 与运行态 VBH 校验结果及全量/增量 OTA 就绪度。 |
| `pabld update-prop` | 立即重新计算并原子更新 `module.prop` 的动态 `description=` 行。 |
| `pabld clear-error` | 清除持久化错误摘要 `/data/adb/pabl_ota/last_error.txt` 并刷新状态描述。 |
| `pabld config-get [--json] [--config-file <path>]` | 读取当前策略配置、`pinned/` 与 `stock/` 状态、设备可用预设分区及 `init_boot` 只读影子状态。 |
| `pabld config-set [--pinned-partitions <csv\|none>] [--ksud-restore-init-boot <0\|1>] [--ksud-patch-ota <0\|1>] [--ksud-kmi <auto\|kmi>] [--manifest-url <url>] [--locale <auto\|bcp47>] [--no-reload] [--sync-reload] [--skip-part-check]` | 校验并原子写入 `config.conf`；默认自动抓取新增固定分区并通知守护进程异步合并热重载（`--sync-reload` 改为同步等待）。 |
| `pabld config-set-url <url>` | 校验并原子更新 `config.conf` 中的 `update_manifest_url`。 |
| `pabld locale [--config-file <path>]` | 按 `config.conf` 显式配置 > Android 系统语言属性 > 默认 `en-US` 优先级输出当前生效的规范化 BCP-47 语言标签（如 `en-US`、`zh-CN`、`ja-JP`），供模块脚本与外部工具读取。 |
| `pabld capture-pinned [--force] [--reload\|--async-reload]` | 从当前活动槽抓取可工作的固定启动链分区镜像存入 `/data/adb/pabl_ota/pinned/`（不触碰 `stock/`）；可选同步或异步通知守护进程热重载。 |
| `pabld init-baseline [--slot a\|b] [--stock-abl <p>] [--stock-xbl <p>] [--stock-boot <p>] [--stock-init-boot <p>] [--stock-recovery <p>] [--pinned-recovery <p>] [--stock-part <name> <p>] [--pinned-part <name> <p>] [--stock-is-native-noavb] [--no-capture] [--no-reload]` | 导入纯净原厂基线或第三方 `recovery` 等镜像（按分区尺寸补零对齐、执行脏基线拦截并默认热重载影子）。 |
| `pabld restore-init-boot [--force] [--no-reload]` | 将活动槽物理 `init_boot` 拷贝至临时文件并调用 `ksud boot-restore` 无损导出原厂镜像至 `stock/slot_<active>/init_boot.img`。 |
| `pabld verify-boot <path>` | 校验指定 `boot` 分区或镜像文件的 `TrailingBoot` 容器与哈希完整性。 |
| `pabld scan-arb <img_path> [--json\|--kv]` / `pabld scan-arb --scan-slot <active\|a\|b> [--scope core\|all] [--part-dir <dir>] [--stock-dir <dir>] [--json\|--kv]` / `pabld scan-arb --compare-slots [--active a\|b] [--target a\|b] [--scope core\|all] [--part-dir <dir>] [--stock-dir <dir>] [--json\|--kv]` | 纯 C 高通 MBN v7/v8 防回滚（ARB）扫描器（兼容 ELF32/ELF64 及多 ELF `xbl` 容器，优先按 `MI_PBT_HASH_SEGMENT` 精准定位并附带紧约束启发式兜底，同时解析 QTI/OEM `anti_rollback_version`）。双槽比对模式在未抬升时返回 `0`，检测到 ARB 抬升返回 `10`，存在无法解析的 ELF 时返回 `11`。 |
| `pabld check-pabl [--slot active\|a\|b\|any] [--boot-a <path>] [--boot-b <path>]` | 检测活动槽或指定槽位是否已安装 PABL-FB；已安装返回 `0`，仅非活动槽位检测到返回 `2`，双槽位均未安装返回 `3`。 |

## 分区迁移与 VBH 计算

| 命令 | 用途 |
| --- | --- |
| `pabld migrate-gpt [--dry-run\|--apply] [--disk <path>] [--backup-dir <dir>] [--no-backup] [--json]` | 检测 LUN4 GPT 布局并将 `legacy-hole` 原地迁移为零空洞更名布局（`xbmeta_a` 及可选 `qvmfw_a`/`qvmfw_b`）。默认 `--dry-run` 不写盘；`--apply` 先备份主/备 GPT 再两阶段写盘与回读校验，并清理旧版 `gpt_holes=`。原厂 GPT 返回退出码 `3`，已是更名布局或迁移成功返回 `0`。 |
| `pabld compute-vbh [--slot active\|a\|b\|ab] [--json] [--config-file <path>] [--part-dir <dir>] [--stock-dir <dir>] [--lun4-dev <path>]` | 按 AOSP `libavb` 规范只读计算整条 VBMeta 链摘要、切片明细与 `stock/` 回退标记，不写入 `misc`。 |
| `pabld sync-vbh [--slot active\|a\|b\|ab] [--config-file <path>] [--misc-file <path>] [--part-dir <dir>] [--stock-dir <dir>] [--lun4-dev <path>]` | 计算双槽或指定槽位整链 VBH 并原子更新 `misc+0x3000`（`"PVH2"`）及 `/data/adb/pabl_ota/work/noavb_vbh.bin`。 |
| `pabld capture-vbh [--slot active\|a\|b] --vbmeta <path> --boot <path> [--recovery <path>] [--vbmeta-system <path>] [--part <name>=<path>] [--misc-file <path>] [--config-file <path>]` | 使用显式给定的未修改原厂镜像文件（其余链式分区自动回退目标槽或 `stock/`）计算并更新指定槽位的 `"PVH2"` 记录。 |
| `pabld rebuild-vbh [--dry-run\|--apply\|--restore] [--force] [--slot active\|a\|b] [--json] [--part-dir <dir>] [--stock-dir <dir>] [--misc-file <path>] [--backup-dir <dir>]` | 针对使用 `flags=3` 空壳 `vbmeta` 的移植或自改 ROM，在校验 `NO_AVB` 布局、保持本机原厂 OEM RoT 公钥与补丁级别不变的前提下，备份原分区并合成写入 `flags=0` 的合法 `AVB0` 链及 `"PVH2"` 记录（默认 `--dry-run` 只读预检，`--restore` 一键回滚原备份）。 |

## 刷入、下载与 WebUI 支撑

| 命令 | 用途 |
| --- | --- |
| `pabld webui-init [--json] [--include-status] [--no-vbh] [--config-file <path>] [--misc-file <path>]` | 单次合并输出 WebUI 启动与刷新所需的 `capabilities`、`state`、`config`、`vbh`（及可选 `status_text`）JSON 对象。 |
| `pabld list-dir [--json] [--all] [path]` | 单层高速列目录（在 `/data/media/0` 存在时绕过 Android FUSE 并映射回 `/storage/emulated/0/...`），默认仅返回非隐藏目录与 `.img` 文件。 |
| `pabld fetch-url <url> <--out <path>\|--stdout> [--sha256 <64hex>] [--min-size <bytes>] [--max-size <bytes>] [--timeout <sec>] [--ca-file <path>] [--ca-dir <dir>] [--no-curl] [--json]` | 通过系统 `curl`（优先）或内置 HTTP/1.1 + `dlopen` TLS 引擎无 CORS 下载，支持重定向、代理、大小上限、SHA-256 校验与原子落盘。 |
| `pabld stage-b64 [--target pabl\|import\|plugin\|ak3] <--begin b64\|--append b64\|--begin-stdin\|--append-stdin\|--commit\|--abort>` | 将 WebUI 上传的 PABL-FB 镜像（`pabl`，上限 `0x7FF000`）、通用导入镜像（`import`，上限 128 MiB）、插件包（`plugin`，上限 32 MiB）或 AK3 内核包（`ak3`，提交为 `work/ak3_stage.zip`，上限 128 MiB）分片暂存至 `/data/adb/pabl_ota/work/`（stdin 通道单次上限 4 MiB）。 |
| `pabld flash-pabl <img_path> [--sha256 <64hex>] [--slot auto\|a\|b\|ab]` | 校验 BootImg v3/v4 头 `pabl_fb.device=` / `pabl_fb.aliases=` 与当前机型及目标槽位已装固件标识一致（不可跳过），并就地更新包含 PABL-FB 的槽位前段（刷前备份、写后全量回读 SHA-256 与 `PABT` 校验，异常自动回滚），完成后更新 `pinned/pabl_fb.img` 并清理过期 `src_boot.meta`。 |
| `pabld ak3-probe (--block <dev>\|--slot active\|a\|b)` | 静默探测目标 boot 槽：前端为有效 PABL-FB 且 `0x7FF000` PABT 元数据与尾随内核存在时返回 0，否则非 0。 |
| `pabld ak3-dump-boot (--block <dev>\|--slot active\|a\|b) --out <file>` | 校验 PABT 并按尾随容器无损还原标准 boot.img（`[0..orig_image_size)` + vbmeta + 恢复原字段的 `AVBf` footer，补齐到原分区尺寸），输出 magiskboot 可直接解包的镜像；纯负载容器（无 AVB）直接输出负载并按分区尺寸补零。 |
| `pabld ak3-flash-boot (--block <dev>\|--slot active\|a\|b) <boot.img> [--no-backup] [--backup-dir <dir>] [--dry-run]` | 按固件 `ValidateAndPlanTrailingBootImage` 规则规划镜像（裸镜像 / 零填充 / 紧凑 AVB `flags=0x0E`），确认前端为 PABL-FB 后只写 `0x800000` 起尾随负载与 `0x7FF000` PABT（清零负载后一扇区与分区尾扇区、最后提交元数据），写前备份旧尾随内核到 `backups/ak3/boot_<slot>.{meta,img}`，写后全量回读 CRC32/SHA-256；前端 `0..0x7FF000` 全程不写；新镜像无原厂 AVB0 时告警后放行。`--dry-run` 只输出规划结果不写盘。 |
| `pabld flash-ak3 <ak3_kernel.zip> [--slot active\|a\|b] [--keep-work] [--no-vbh-sync]` | 系统内 AK3 兼容刷写入口（WebUI「刷入 AK3 内核」卡片同源）。ota-check 空闲门禁后，校验目标槽为 PABL-FB 尾随布局；解包 zip 到 `work/ak3/` 并执行包内自带的 `update-binary` / `anykernel.sh`（含其捆绑的模块安装逻辑，如 LunarKernel 的 `lunarkernelmodule`）；私有挂载命名空间内将 `boot_<slot>` 绑定为承载还原版 boot.img 的 loop 设备，AK3 原样 dump/repack/写回；完成后对比镜像是否变化，再经 `pabl_ak3_flash_boot_fd` 压缩封装写回真实尾随区并可选执行 `sync-vbh`。支持注入 `ksud mkbootfs` 包装（与 SukiSU-Nova 一致）与跨槽 `resetprop ro.boot.slot_suffix`。root 管理器（KernelSU / Magisk / SukiSU-Nova 等）自带的 AK3 刷写入口不支持 PABL-FB，会覆盖前端。 |

## `misc` 联动与重启控制

| 命令 | 用途 |
| --- | --- |
| `pabld reboot-pabl [--no-reboot] [--force] [--misc-file <path>]` | 校验活动槽含有效 PABL-FB（`--force` 跳过）后向 `misc+0x1000` 写入一次性停留标志并重启；`--no-reboot` 仅写标志。 |
| `pabld reboot-system [--no-reboot]` | 不置位 `misc+0x1000` 停留标志，异步触发常规 Android 系统重启（供 WebUI 重建 VBHash 后一键重启生效使用）。 |
| `pabld update-hint-get [--json] [--misc-file <path>]` | 读取运行版本、模块版本、双槽 PABL-FB 状态、`pinned/pabl_fb.img` 哈希、`misc+0x1000` 启动标志及 `misc+0x2000` 提示状态。 |
| `pabld update-hint-set --pabl-code <u32> --pabl-name <str> [--mod-code <u32>] [--mod-name <str>] [--module-upd <0\|1>] [--enabled <0\|1>] [--reset-dismiss] [--misc-file <path>]` | 在 `misc+0x2000` 写入带 IEEE CRC32 校验的更新提示并回读验证（不触碰 BCB、`+0x1000` 与 Virtual A/B 区域）。 |
| `pabld update-hint-dismiss [--pabl-code <u32>] [--misc-file <path>]` | 记录已忽略版本号，抑制 PABL-FB 重复提示直到出现更高版本。 |
| `pabld update-hint-clear [--misc-file <path>]` | 清零 `misc+0x2000` 更新提示结构体并回读验证。 |
| `pabld sync-rtc-anchor [--force] [--misc-file <path>]` | 将硬件 RTC 原始计数、系统 UTC 与本地时区偏移写入 `misc+0x2100`（`PABL_RTC_ANCHOR`）；开机完成与关机退出前自动执行，偏差 <= 60 秒且时区未变时默认跳过以减少擦写。 |
| `pabld boot-splash-set <executing\|state-warn\|none\|0\|1\|2> [--force] [--misc-file <path>]` | 以 4 KiB RMW 与 CRC32 回读校验更新 `misc+0x1000` 中的开机提示枚举（`0`/`executing` 为运行横幅，`1`/`state-warn` 为 5 秒阻塞 `GREEN STATE` / `ORANGE STATE` 提示，`2`/`none`/`off` 为不显示；检测到 AVB2 Passthrough 时仅拒绝设为 `1`，仍支持在 `0` 与 `2` 之间切换）。 |
| `pabld screen-log-set <0\|1\|off\|on> [--misc-file <path>]` | 以 4 KiB RMW 与 CRC32 回读校验更新 `misc+0x1000` 中的早期日志屏显开关（`1`/`on` 写入 `disable_screen_log=0`，`0`/`off` 写入 `disable_screen_log=1`），作用等效于 `fastboot oem toggle-log-display <0\|1>`，用于控制 UEFI 启动早期及退出 PABL-FB 界面后、进入 Linux 内核交接前的裸 `FbCon` 日志是否上屏。 |

## 插件与块设备原语

插件管理与短生命周期插件调用的辅助原语完整规范见 [OTA Bridge 事件总线与插件架构规范](ota-plugin-architecture.md)，主要包括：

- `pabld plugins <list [--json]|install <zip_path>|remove <id>|enable <id>|disable <id>|batch [--enable <id>]... [--disable <id>]... [--no-reload] [--sync-reload] [--json]|config-get <id> [--json]|config-set <id> ...|web-read <id>|trigger <event>>`
- `pabld notify [--title <title>] [--tag <tag>] [--priority <default|high|urgent>] [--urgent] [--uid <2000>] [--force] [--sync] [--cmd <path>] <message...>`（默认 `default` 保持 `MessagingStyle`；`high`/`urgent` 或 `--urgent` 使用 AOSP 兼容的 `BigTextStyle` 并在参数被拒时自动回退至 `-S bigtext` / 无样式 `post`）、`pabld notify-boot-completed`、`pabld report`、`pabld heartbeat`
- `pabld shadow-add`、`pabld plugin-meta`
- `pabld block-backup`、`pabld block-write`、`pabld block-exec-rw`
