# Android 层 OTA 兼容与自动迁移方案（KernelSU 免 MetaMount 桥接）

[返回 README](../../README.md) | [pabld 命令手册](pabld-cli.md) | [OTA Bridge 事件总线与插件架构规范](ota-plugin-architecture.md)

本文档概述如何在保留 NO_AVB 分区布局、PABL-FB 引导程序及可用 `abl` / `xbl` 启动链部件的前提下，使官方增量与全量 A/B OTA 在 Android 15/17（ZUXOS）上正常完成块级 diff 与写入，并在切槽生效前自动完成 PABL-FB 无损迁移与启动链回填。由于 PABL-FB 已将 KeyMint OEM RoT 与 FRS 上下文与原厂 `AVB2` 完全对齐，即便某次 OTA 意外覆盖 PABL-FB，在同版本目标槽位还原原厂引导镜像与 GPT4 后仍可正常解密 `/data`；本模块承担 OTA 流程留存与免手动回刷职责。

## 零空洞更名 LUN4 分区布局

当前架构采用零空洞更名布局，避免高通原厂 ABL 在中段全零空洞下出现截断或槽位属性索引漂移，也无需按机型硬编码 LBA 表：

- 将 `vbmeta_a` 更名为 `xbmeta_a`（`TypeGUID` 设为 `INACTIVE_TYPE_GUID`，保留 `UniquePartitionGUID` 与 LBA）；存在 `pvmfw` 的设备同步将 `pvmfw_a`、`pvmfw_b` 更名为 `qvmfw_a`、`qvmfw_b`，保持 `vbmeta_b` 与其余表项连续无空洞。
- 原厂 ABL 因找不到 `vbmeta_a` / `pvmfw_<active>` 进入 `NO_AVB`，同时连续表项使原厂 Fastboot 与原生 A/B 切槽安全工作。
- `pabld` 启动时自动探测 `/dev/block/by-name`（及 `bootdevice/by-name`、`platform/soc/*.ufshc/by-name`）中的 `xbmeta_a`、`qvmfw_a`、`qvmfw_b`，继承原厂 `vbmeta_b` 的 SELinux 上下文（回退 `u:object_r:vendor_ab_block_device:s0`），并在 `update_engine` 私有 `by-name` `tmpfs` 中符号链接为 `vbmeta_a`、`pvmfw_a`、`pvmfw_b`，实现零拷贝直写。
- 旧版打洞布局（`legacy-hole`）在模块升级（`archVer=3`）时由 `customize.sh` 自动备份原主/备 GPT 至 `/data/adb/pabl_ota/backups/` 并执行 `pabld migrate-gpt --apply` 原地迁移，重启生效；若设备仍停留在 `legacy-hole`，守护进程在 `BOOT_COMPLETED` 发送通知并在切槽路径保持 fail-closed 拦截。

## 系统侧架构与瞬态注入

模块以独立 KernelSU 模块运行（零 `system/` 目录，无需 `hybrid_mount` 等元模块），核心组件位于 `android_ota/`：

- `pabld`：根权限守护进程、事件总线与 CLI（监听 `/dev/pabl_ota/pabld.sock`；源码位于 `android_ota/src/`，按 `pabld.c` 与 `pabld_{util,config,baseline,misc_ops,ota,daemon,status_cli,plugin_cli}.c` 拆分编译，配套 `test_pabld_*.c` 宿主机单测）。
- `pabl_ue_shim`：暂存于 `/dev/pabl_ota/pabl_ue_shim` 的轻量入口包装器。
- `libpabl_ue_hook.so`：暂存于 `/dev/pabl_ota/lib64_layer/`、仅在 `update_engine` 私有命名空间内经只读 OverlayFS 与 `LD_PRELOAD` 注入的 `IBootControl::{setSlotAsUnbootable,setActiveBootSlot}` 拦截钩子。
- 内置及用户事件插件：`$MODDIR/plugins/` 与 `/data/adb/pabl_ota/plugins/`，详见 [OTA Bridge 事件总线与插件架构规范](ota-plugin-architecture.md)。

### 1. 免元模块瞬态注入与影子块设备

1. `post-fs-data.sh` 首先调用 `pabld cleanup-preinit-mounts` 清理二阶段 `mount_all` 后的预初始化回环绑定挂载并回收 `loop29`，随后创建 `0700` 纯内存目录 `/dev/pabl_ota`，将三大二进制复制至 `tmpfs` 并启动守护进程（不执行全局挂载，不保留常驻 `/data` fd）。影子后备文件绑定前标记为 `u:object_r:media_rw_data_file:s0`，`sepolicy.rule` 仅保留最小必要规则。
2. `pabld` 准备私有命名空间别名映射与只读影子设备（4096 字节块大小、对齐原厂 SELinux 上下文）：
   - `xbmeta_a`、`qvmfw_a`、`qvmfw_b` 按上述规则直接符号链接映射。
   - `boot_<active>` 首次启动由无损 `TrailingBoot` 重建至 `/data/adb/pabl_ota/work/src_boot.img` 并缓存紧凑指纹 `src_boot.meta`，未变化时直接复用避免重复读写。
   - `pinned_partitions`（默认 `abl`）逐分区校验基线并挂出只读影子；存在 `stock/slot_<active>/init_boot.img`（或按配置自动导出）时同步挂出 `init_boot_<active>` 只读影子。
   - 过渡期未固定原厂影子（Drain-Only Shadow）：对于用户已从 `pinned_partitions` 中取消勾选（如旧版迁移后取消勾选的 `xbl`，或打算退场的第三方 `recovery` / `vendor_boot` / `dtbo`）、但当前活动槽仍存在合法 `CLEAN` 原厂备份 `stock/slot_<active>/<part>.img` 且其内容与当前物理活动槽分区不同的分区，`pabld` 在未与插件冲突且 `baseline.meta` 系统构建指纹一致的前提下，自动为该分区挂出只读影子以护航下一次增量 OTA；切槽迁移时不回填该分区并自动清理目标槽过期残留，使新槽在重启后无损回归原厂并自动退场。
3. 关机卸载与 `pabl` 重启拦截：`pabld` 并行监听 `/dev/kmsg`（解析 `sys.powerctl`）与属性变化（`sys.shutdown.requested`、`init.svc.vold`）。检测到 `adb reboot pabl` / `svc power reboot pabl` 且活动槽含有效 PABL-FB 时，不触碰 `/data` 立即写入 `misc+0x1000` 一次性停留标志（`OneShotAction = 1`）；关机或重启初期先于 `init` 卸载 `/data` 同步清理挂载并卸载全部影子 loop 设备后退出。
4. 瞬态热切接管：按 `update_engine` -> `update_engine_resident` -> `update_engine_lazy` 顺序探测服务。确认 `zygote` 完成命名空间隔离后执行 `ctl.stop <svc>` -> 临时 bind-mount `pabl_ue_shim` 至 `/system/bin/update_engine` -> `ctl.start <svc>`。`pabl_ue_shim` 调用 `unshare(CLONE_NEWNS)` 并发起 `PREPARE_NS <pid>`；`pabld` 进入其私有命名空间卸载顶层 shim、以只读 OverlayFS 暴露 `libpabl_ue_hook.so` 并用 `tmpfs` 接管 `by-name` 目录（对 `update_engine_lazy` 自动调用 `LazyServiceRegistrar::forcePersist(true)`）。完成后立即在全局命名空间卸载临时挂载，实现全局 `/proc/self/mountinfo` 零残留，并通过 `pidfd_open` 监控存活以支持意外退出自动重注。

OTA 下载、校验与写入期间，当前活动槽的 `boot`、`abl`、`xbl` 与 LUN4 GPT 保持一字节未动；中途断电或取消均可无损回到当前系统。

### 2. Fail-Closed 切槽拦截与自动迁移流水线

OTA 开始前，`libpabl_ue_hook.so` 拦截 `setSlotAsUnbootable(target_slot)` 并发起 `PRE_OTA`，触发 `ota_pre_start` 同步门禁插件。全部写入与校验完成后，拦截 `setActiveBootSlot(target_slot)` 并发起 `MIGRATE`：

1. 预检 `pinned/` 下全部固定镜像完整性、`.sha256` 与分区尺寸，并调度 `ota_pre_migrate` 门禁插件（含默认启用的实验性内置 `arb_guard` 插件——扫描目标槽高通 MBN 固件并在检测到 ARB 抬升时立即阻断切槽并发送高可见度告警通知，以及 `ksud_init_boot` 的 `ksud`/KMI 预检）。
2. 核验运行时 GPT 非 `legacy-hole` 状态。
3. 将新槽纯净原厂固定分区（默认 `abl_<target>`）原子备份至 `/data/adb/pabl_ota/stock/slot_<target>/` 供下次增量 OTA 使用，同时清理目标槽目录中不再属于 `pinned_partitions`（且非 `boot`/`init_boot`）的旧版过期原厂镜像，避免切槽重启后误用更早版本的旧备份遮罩新槽；目标槽 `baseline.meta` 暂标 `fingerprint=ota_pending`，待重启进入新槽后由 `pabld` 自动封存为当前 `ro.build.fingerprint`。
4. 暂存原厂 `boot_<target>` 并校验其 1032 字节 OEM AVB 公钥与当前活动槽一致，随后封装当前活动槽（或 `pinned/pabl_fb.img`）的 PABL-FB 前端为无损 `TrailingBoot` 写回 `boot_<target>`，并完成 CRC32 与 SHA-256 双重回读验证。
   - 在覆写 `boot_<target>` 前，`pabld` 按 AOSP `libavb` 规范计算双槽整链 VBH（`"PVH2"`）更新至 `misc+0x3000` 并镜像至 `/data/adb/pabl_ota/work/noavb_vbh.bin`（开机与 `init-baseline` 亦自动执行 `sync-vbh`）。算法细节与回退规则见 [NO_AVB 场景下的 Android 引导实现与限制](../android-no-avb-boot.md#标准-aosp-libavb-整链-verifiedboothash-计算与双槽-misc0x3000-协调)。
5. 动态解析并临时解除目标分区 `force_ro` / `BLKROSET`，回填 `pinned/` 镜像并全盘回读校验 SHA-256。
6. 调度 `ota_post_migrate` 门禁插件（内置 `ksud_init_boot` 插件先备份目标槽原厂 `init_boot` 再调用 `ksud boot-patch --ota`；其余插件按优先级执行）。任一 `fail_closed` 插件报错即中止切槽并触发 `ota_migrate_failed`。
7. 以上全部成功后才放行真正的 `setActiveBootSlot(target_slot)`，并异步触发 `ota_slot_switched`。

> [!CAUTION]
> **切勿在未准备完整原厂基线与可用 NO_AVB `abl`/`xbl` 镜像的情况下强制修改槽位或跳过迁移校验；在未还原全套原厂签名镜像与原厂 GPT 前也严禁回锁 Bootloader，否则新旧槽均可能失去 NO_AVB 引导能力并触发无法启动。**

## `init_boot` 与 KernelSU 自动修补

由于 PABL-FB 占据 `boot` 前端，KernelSU App 无法自动识别 KMI，模块默认启用 `ksud_patch_ota=1` 与 `ksud_restore_init_boot=1`：

- 切槽前修补（`ksud_patch_ota=1`）：`ksud_kmi=auto` 时优先取 `ksud boot-info current-kmi`，回退解析 `uname -r`。迁移末尾先归档原厂 `init_boot_<target>`，再经 `pabld block-exec-rw` 执行 `ksud boot-patch --ota --kmi <kmi> --flash`（日志见 `logs/ksud_patch.log`）。任一环节失败即 fail-closed 拦截切槽。
- 活动槽基线导出（`ksud_restore_init_boot=1`）：若安装前已修补当前槽且缺少原厂 `init_boot` 备份，启动或执行 `pabld restore-init-boot` 时会拷贝物理 `init_boot_<active>` 至临时文件并调用 `ksud boot-restore` 无损还原至 `stock/slot_<active>/init_boot.img`，不触碰物理分区、不丢失 Root。

关闭自动修补：`pabld config-set --ksud-patch-ota 0`（或通过 WebUI / `config.conf` 修改）。

## 可选分区固定（如第三方 Recovery）

默认 `pinned_partitions=abl`（如机型确需固定 `xbl`，可在配置或 WebUI 中手动勾选加入）；设为 `pinned_partitions=none` 可跳过所有启动链基线检查与写回。具备独立 `recovery_a`/`recovery_b` 的设备可按如下方式保留 TWRP / OrangeFox：

```sh
/data/adb/modules/pabl_ota_bridge/bin/pabld config-set --pinned-partitions abl,recovery
```

- 启用前需先刷入第三方 Recovery，`pinned/recovery.img` 与双槽 `stock/` 合计约占用 200~300 MiB `/data` 空间。
- 若需立即支持增量 OTA，使用 `pabld init-baseline --stock-recovery <path>`（或通用参数 `--stock-part` / `--pinned-part`）导入对应版本的原厂镜像。
- 日后如不再需要保留某个已固定分区（例如停用第三方 Recovery 或从旧版默认配置中取消固定 `xbl`），直接在 WebUI 或经 `pabld config-set` 取消勾选即可：只要当前活动槽仍留有对应版本的纯净 `stock/slot_<active>/<part>.img`，`pabld` 会自动保持只读过渡影子直到下一次增量 OTA 完成切槽，新槽自动回归原厂且不会再回填修改版（状态可在 WebUI 分区表、`pabld status` 与 `config-get --json` 的 `drain_shadows` 字段查看）。

## 构建、安装与 Day-0 部署

### 1. 编译打包与安装判定

在 WSL2 中（需准备 Android NDK r29，默认 `$HOME/ndk/android-ndk-r29`）先检查构建锁状态，再通过唯一构建入口执行：

```bash
bash scripts/build.sh --lock-status
bash scripts/build.sh --target ota_module
```

产物输出至 `android_ota/output/pabl_ota_bridge.zip`（同步至 `output/target/common/pabl_ota_bridge.zip`）。安装流程含两层判定：

- OTA 忙碌门禁与 GPT 迁移：`customize.sh` 首先调用 `pabld ota-check`，若 OTA 正在迁移、已完成待重启或 `update_engine` 正占用块设备则直接 `abort`；随后运行 `pabld migrate-gpt --apply`，检测到 `legacy-hole` 时先备份并原地迁移，强制冷安装重启生效。
- 条件热安装（免重启）：未触发 GPT 迁移、管理器支持热安装、运行态/已安装版/新包 `archVer` 一致（当前 `archVer=3`）且 `sepolicy.rule` 字节一致时，由 `hotinstall.sh` 停止旧服务、原子替换 `/dev/pabl_ota/`、以 `--force-reinject` 拉起新守护进程并等待 `wait-ready --require-hook`；其余情况自动回退为冷安装重启。

### 2. Day-0 基线导入

刷入 PABL-FB 与可用 NO_AVB `abl`（如机型需要也含 `xbl`）并开机后安装模块，`customize.sh` 会先通过 `pabld check-pabl` 校验当前活动槽位是否已安装 PABL-FB；确认已安装后自动执行 `pabld capture-pinned` 将已配置的现役固定分区（默认 `abl`）存入 `/data/adb/pabl_ota/pinned/`（不触碰 `stock/`）。若当前活动槽位未安装 PABL-FB，安装脚本与开机 `BOOT_COMPLETED` 通知均会发出告警，并跳过自动抓取固定分区以避免误存原厂启动链镜像。全量 OTA 随即就绪；增量 OTA 按手头备份二选一：

- 路径 A（保留纯净原厂镜像，立即可用增量 OTA）：

  ```sh
  /data/adb/modules/pabl_ota_bridge/bin/pabld init-baseline \
    --stock-abl /data/local/tmp/stock_abl_b.img \
    --stock-boot /data/local/tmp/stock_boot_b.img
  ```

  如已手动将 `xbl` 加入 `pinned_partitions`，同步追加 `--stock-xbl /data/local/tmp/stock_xbl_b.img`。

- 路径 B（未留存当前版本原厂备份）：切勿将已替换的现役分区导入 `stock/`（内置脏基线拦截会主动拒绝；原生支持 NO_AVB 的原厂镜像才可附加 `--stock-is-native-noavb`）。直接执行一次全量 OTA 即可自动归档纯净原厂基线并切换为无损 `LOSSLESS_V2` 容器。

### 3. 状态检查、日志与常用路径

```sh
/data/adb/modules/pabl_ota_bridge/bin/pabld status
/data/adb/modules/pabl_ota_bridge/bin/pabld verify-boot /dev/block/by-name/boot_b
```

- 动态模块描述：`pabld` 自动原子更新 `module.prop` 的 `description=`（如 `[Status: Baseline ✅ | Pinned ✅ | VBHash ✅]`，`VBHash ✅` 要求 `misc+0x3000` 当前槽 `chain_ok=1`、未置位 `VERIFICATION_DISABLED` 且与运行态非零 `ro.boot.vbmeta.digest` / `ro.boot.veritymode` 一致；存在高于当前版本的更新提示时附加 `Available FW ⬆️`）。
- 移植与自改 ROM 的 VBHash 手动重建：针对无法走 `update_engine` OTA 且使用 `flags=3` 空壳或篡改 `vbmeta` 的移植/自改 ROM，`pabld` 采用“开机只读检测提醒 + WebUI 手动 One-shot 重建”交互（不自动静默改写物理分区）：
  - 开机 `BOOT_COMPLETED` 只读检测到活动槽处于 `NO_AVB` 更名布局且存在 `VERIFICATION_DISABLED`、顶层 `AVB0` 损坏或摘要为空时，按槽位与顶层镜像指纹去重发送一次性系统通知，并将模块描述标为 `VBHash ⚠️`。
  - 用户在 WebUI「VBHash 引导摘要修复」卡片点击一键重建（或执行 `pabld rebuild-vbh --apply`）时，依次校验三道门禁：① 必须处于 `NO_AVB` 零空洞更名布局（若检测到 `vbmeta_a` 存在即 `AVB2` 模式则直接阻断，避免未剥离 `fstab` `avb` 时开启校验导致无法开机）；② 按与 UEFI `ResolveNoAvbOemPublicKey()` 完全一致的优先级锁定当前生效的本机 OEM `AVB0` 公钥（无可用公钥时直接拦截，确保 KeyMint `RotDigest` 与 `/data` FBE 解密不受影响）；③ 保持与 UEFI `SelectNoAvbOsVerAndSpl()` 一致的 `OsVersion` 与 `SecurityPatch` 防回滚水位。
  - 写盘前自动将原始 `xbmeta_a` / `vbmeta_b` 备份至 `/data/adb/pabl_ota/backups/vbh_rebuild/slot_<a|b>/orig_vbmeta.img`（重复重建不覆盖首次原始备份），纯 C 合成 `flags=0` 且串联现有合法 `flags=0` 子分区的 `AVB0` 镜像写入并回读校验，同步更新 `misc+0x3000`（`"PVH2"`），重启系统后生效；支持随时通过 WebUI 或 `pabld rebuild-vbh --restore` 一键还原原始镜像。
- 配置文件：`/data/adb/pabl_ota/config.conf`（`pinned_partitions`、`check_oem_pubkey`、`use_pinned_pabl_fb`、`ksud_restore_init_boot`、`ksud_patch_ota`、`ksud_kmi`、`update_manifest_url`、`device_id`、`locale`）。其中 `locale` 默认为 `auto`，模块安装脚本、守护进程核心通知及插件环境变量 `PABL_LOCALE` 按 `config.conf` 显式配置 > Android 系统语言属性 > 默认 `en-US` 优先级解析。
- 日志文件：`/data/adb/pabl_ota/logs/{pabld,service,ksud_patch,ksud_restore}.log`。
- 状态与镜像：`/data/adb/pabl_ota/work/noavb_vbh.bin`、`/data/adb/pabl_ota/last_migration.txt`、`/data/adb/pabl_ota/last_error.txt`。
- 全量子命令与参数见 [pabld 命令手册](pabld-cli.md)。

## AK3 内核包兼容刷写（保留 PABL-FB 前端）

PABL-FB 占用了物理 `boot_<slot>` 前端 8 MiB - 4 KiB 与 `0x7FF000` 的 PABT 元数据，而系统内普通 AnyKernel3 刷写（以及 KernelSU / Magisk / SukiSU-Nova 管理器自带的 AK3 入口）会把内核包自带的 `update-binary` / `anykernel.sh` 直接跑在裸 boot 块设备上，从偏移 0 读写从而覆盖 PABL-FB。模块通过 `pabld flash-ak3`（WebUI 更新页「刷入 AK3 内核」卡片、Console/Miuix 双主题均有入口）提供兼容刷写，无需修改任何内核包：

1. 门禁：`ota-check` 必须空闲；目标槽（默认活动槽，`--slot a|b` 可跨槽，需 `resetprop`）必须为有效 PABL-FB 前端且存在 PABT 尾随内核；zip 必须包含 `anykernel.sh`、`META-INF/com/google/android/update-binary`（上限 256 MiB，解包上限 512 MiB / 4096 条目，拒绝路径穿越与符号链接）。
2. 影子块设备：`pabl_ak3_dump_boot_fd()` 按 PABT 把尾随内核无损还原为标准 boot.img（原厂 AVB0 签名块与恢复原字段的 `AVBf` footer 原样保留，并补齐到原分区尺寸）写入 `work/ak3/boot_<slot>.img`；挂到 loop 设备后，在子进程私有挂载命名空间（`unshare(CLONE_NEWNS)` + `MS_PRIVATE`）内 bind-mount 覆盖 `boot_<slot>` 的真实块设备节点，其余分区与 `/data` 完全不受影响。
3. 原样执行 AK3：使用内核包自带的 busybox `ash` 运行其 `update-binary 3 1 <zip> <slot>`（`OUTFD=1`，`POSTINSTALL`/`AKHOME` 布局与 SukiSU-Nova 相同，applet 目录前置到 PATH），因此 repack、cmdline 修改以及包内捆绑的模块安装逻辑（如 LunarKernel 的 `install_lunar_module` 直接事务性替换 `/data/adb/modules/lunarkernelmodule`）与在其他管理器下一致。若存在 `ksud`，会像 SukiSU-Nova 一样向 `update-binary` 注入 `mkbootfs` 包装（`exec ksud mkbootfs "$@"`）以兼容带 ramdisk 的内核包。
4. 落盘：子进程成功后如果虚拟镜像未变化（例如包只安装了模块）则不改动 boot；否则按固件 `ValidateAndPlanTrailingBootImage` 规则规划（裸镜像 / 零填充 / 紧凑 AVB `flags=0x0E`），备份旧 PABT 块与旧尾随负载到 `/data/adb/pabl_ota/backups/ak3/boot_<slot>.{meta,img}`，只写 `0x800000` 起的负载（先写负载、清零负载后一扇区与分区尾扇区、最后写入 `0x7FF000` 4 KiB PABT）并全量回读校验 CRC32 与 SHA-256；前端 `0..0x7FF000` 一字节不动。失败时物理 boot 保持原样。
5. VBH 与告警：新内核未保留原厂 AVB0 签名块、或 AVB0 公钥与当前槽 OEM 公钥不一致时输出告警但仍按约定放行；完成后自动执行 `pabld sync-vbh --slot active` 刷新 `misc+0x3000` 的 PVH2 记录。若重启后 `/data` 无法解密，可从 `backups/ak3/` 取回旧尾随内核或使用 `pabld rebuild-vbh`。日志追加至 `/data/adb/pabl_ota/logs/ak3_flash.log`。

低层排障命令 `pabld ak3-probe`、`pabld ak3-dump-boot`、`pabld ak3-flash-boot` 可单独使用，规则与固件 `TrailingBoot.c` 一致。

## 自更新与双主题 WebUI（Miuix / Console）

模块通过 `module.prop` 的 `updateJson` 对接多设备清单 `update.json`（`schemaVersion: 2`，支持 `devices` 与 `aliases`，由 `scripts/generate_update_json.py` 生成；`versionCode` 取自 `git rev-list --count HEAD`，版本名取自根目录 `VERSION`）。内置单页 WebUI 位于 `android_ota/module_template/webroot/`，启动早期通过固定 Console 风格的加载遮罩（`#pabl_boot_splash`，最短展示 0.75 秒以消除瞬时闪烁）覆盖偏好读取、语言包加载与目标主题挂载过程以避免 Miuix 主题闪现 Console 界面（含异常回退超时保护）；默认使用经典 Console（轻量等宽五选项卡控制台布局，页签拆分与 Miuix 保持一致），支持与 Miuix（基于 Vue 3 + `miuix-vue` 标准组件的五页底部导航布局，支持跟随系统/浅色/深色色彩模式）两种主题无缝互切并持久化至 `localStorage`（Miuix 主题在旧版 WebView 加载异常时自动回退至 Console）：

- 展示模块/固件版本、`Primary Boot OS` 与 `misc+0x2000` 更新提示；提供一键 `Reboot to PABL-FB`（写入 `misc+0x1000` 一次性标志并重启）。
- 支持多语言切换（`i18n.js` 按需加载 `locales/en.js` 与 `locales/zh-CN.js`，支持跟随系统 `auto` 并与 `config.conf` 中的 `locale` 双向同步，启动时优先采用 `config.conf` 显式值），命令执行优先通过 `ksu.spawn()` 在后台异步运行（仅在旧版管理器缺失 `ksu.spawn` 时回退 `ksu.exec()`），避免阻塞 WebView UI 线程；启动与变更后刷新通过单次 `pabld webui-init --json`（含 `vbh` 与可选 `--include-status`）合并获取状态，连续切换多个插件启停开关时经防抖合并为单次 `pabld plugins batch --json`，守护进程侧同步支持 `RELOAD_ASYNC` 防抖合并与单连接 `BATCH` 协议。
- 在线刷入 PABL-FB 前段时严格校验设备 `aliases` 匹配与 64 位 SHA-256，由 `pabld fetch-url` 流式下载（绕过 WebView CORS，支持继承反代前缀），先写非活动槽再写活动槽并保留 `0x7FF000` `PABT` 元数据；双主题更新页仅在检测到高于当前版本的 PABL-FB 更新或选定本地固件镜像后才展示对应刷入选项、目标槽位策略与刷入日志。
- 本地镜像与插件选择统一使用 `pabld list-dir` 单层浏览弹窗（绕过 FUSE，直读 `/data/media/0`）与 SAF `stage-b64` stdin 流式上传。
- 支持策略配置、`misc+0x1000` 开机提示枚举切换（运行横幅 / 5 秒阻塞状态提示 / 不显示；AVB2 Passthrough 自动禁用状态提示项）、显示早期日志开关（等效于 `oem toggle-log-display <0|1>`，控制 UEFI 启动早期及退出 PABL-FB 界面至内核交接前的日志是否上屏）、原厂 `init_boot` 影子导出、镜像导入、移植/自改 ROM 的 VBHash 一键重建与备份还原，以及插件管理（安装/启停/配置/沙箱 `<iframe srcdoc>` 页面）。
- 首次打开弹出带 10 秒倒计时的非商业许可声明弹窗；顶部提示横幅在 `ksud_restore_init_boot` 开启时显示。
- 当检测到当前活动槽位未安装 PABL-FB 时，Console 与 Miuix 双主题 WebUI 均会在顶部显示显著告警横幅（区分双槽位均未安装与仅非活动槽位存在两种情况），并隐藏重启进入 PABL-FB、更新检查/在线与本地刷入、OTA/Root/Recovery 设置、VBHash 修复、插件管理与状态诊断等其他功能入口，仅保留基础设备与槽位状态、刷新按钮、语言/主题外观切换及软件声明入口。

## WebUI 维护流程与构建门禁

文件位置：

- 静态入口与语言包：`android_ota/module_template/webroot/{index.html,i18n.js,logo.svg,locales/en.js,locales/zh-CN.js}`（不进入 WSL2 `$WORK_DIR`，由 `build_module.sh` 原地打包）；安装脚本与守护进程核心通知采用单源词条 `android_ota/i18n/messages.json`，由 `android_ota/i18n/gen_i18n.py` 在构建期生成 C 头文件与模块内 `i18n.sh`（不入库）。
- Miuix Vue 源码：`android_ota/webui_src/`（基于 Vue 3 + `miuix-vue` + Vite，通过 `package-lock.json` 锁定依赖版本）。构建产物 `webroot/miuix/miuix-ui.{js,css}` 已在 `.gitignore` 排除且不再入库，由 `android_ota/build_module.sh` 在 WSL2（依赖由 `scripts/setup_wsl_env.sh` 准备的 Linux 原生 Node.js >= 20，并在 `$WORK_DIR/webui_build/` ext4 缓存 `node_modules`）或 GitHub Actions（`actions/setup-node@v4`）构建期实时经 `npm ci && npm run build` 编译并注入打包目录。注意宿主机 Fastboot 预览器 `tools/fastboot_ui_sim/web/index.html` 与模块 WebUI 完全独立。

必须遵守的硬门禁：

- i18n 1:1 对齐：`index.html` 与 `android_ota/webui_src/src/` 引用的全部键（及 `page.title`）必须在 `locales/en.js` 与 `locales/zh-CN.js` 同时定义且无死键，对象字面量须为严格合法 JSON；`customize.sh`、`hotinstall.sh` 与守护进程核心通知引用的键必须与 `android_ota/i18n/messages.json` 严格 1:1 对齐。
- Shell 安全与零残留：传给 `ksu.exec()` 的任何路径或用户输入必须经过 `shQuote()` 转义；严禁添加 `system/` 目录或恢复 `action.sh`。
- 兼容与防回流：保留 `build_module.sh` 中对已移除旧接口的防回流校验与双主题桥接检查，在线刷入须保留设备匹配与 SHA-256 强制门禁，新增 `pabld` 子命令能力时兼顾旧版回退路径。
- 验证与交付：所有改动保持纯 LF（`\n`）；同步更新 `test_pabld_*.c` 或内嵌断言后，在 WSL2 先执行 `bash <WSL_REPO_ROOT>/scripts/build.sh --lock-status` 确认无其他构建占用，再运行 `bash <WSL_REPO_ROOT>/scripts/build.sh --target ota_module`，确认单测、`i18n_parity` 与 zero `system/` ZIP 校验通过，随后在 Windows 侧提交 Git。
