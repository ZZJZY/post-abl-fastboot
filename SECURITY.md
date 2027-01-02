# 安全政策 / Security Policy

[简体中文](#安全政策) | [English](#security-policy)

---

## 安全政策

### 1. 支持范围与响应预期

本项目（Post-ABL Fastboot / PABL-FB）目前处于早期实验阶段（Alpha），以社区志愿方式维护：

| 版本 / 分支 | 安全维护状态 |
| --- | --- |
| `main` 分支 / 最新 GitHub Release | 尽力维护（Best-effort） |
| 历史旧版本与非官方魔改发行版 | 不受支持 |

- 本项目**不设漏洞赏金计划（No Bug Bounty）**。
- 维护者将按实际精力尽力评估并修复有效报告，不承诺固定的 SLA 响应时限。

### 2. 威胁模型与预期行为（非安全漏洞 / Out of Scope）

PABL-FB 是面向自有高通 Android 设备的 Post-ABL UEFI 引导固件与配套 Root 级 OTA 桥接模块，其运行前提本身包含**设备物理接触、EL1 级自定义引导执行环境（含 NO_AVB 路径）以及 Android 侧 Root 权限（KernelSU）**。

以下行为属于本项目的**设计预期或信任边界之外**，请勿作为安全漏洞提交：

- **物理接触与 USB Fastboot 权限**：本项目不防御具备设备物理接触或 USB 连接权限的攻击者。以下均为设计功能（详见 [docs/fastboot-commands.md](docs/fastboot-commands.md)）：
  - 锁定或解锁状态下默认放行 `fastboot fetch`、非关键分区 `flash` / `erase`、`boot`、`set_active` 等常规命令；
  - 经用户主动操作或按键确认触发的 `fastboot oem toggle-oem-unlock`、Bootloader 解锁与 RPMB 操作；
  - 在 NO_AVB 模式下跳过原厂 AVB2 强制校验并引导自定义内核或 UEFI ESP。
- **Android 侧 Root 环境前提**：`pabld` 以 Root 权限管理分区与影子块设备，以及用户主动安装并执行的第三方 Root 事件插件或 AnyKernel3 内核包自带脚本，均处于用户自行授予的信任边界内。
- **原厂闭源组件与上游缺陷**：从用户本地原厂固件提取的闭源 DXE 二进制、原厂 ABL / XBL / TrustZone / 硬件本身漏洞，以及上游 Project Mu / EDK2 / `mu_aloha_platforms` / CodeLinaro `QcomModulePkg` / KernelSU 的原生问题，请直接向对应上游项目或设备厂商报告。
- **已知硬件与操作安全限制**：[README.md](README.md) 与文档中已明确警告的风险（例如在 PABL-FB 界面无人值守长时间停留或充电带来的温控/电池风险，或用户主动解锁 `unlock_critical` 后误刷关键分区/GPT 导致的变砖）属于操作与硬件安全提示，不属于安全漏洞。

### 3. 受理的安全边界（In Scope）

我们重点关注**违背本项目显式声明的安全不变量、隔离边界或防变砖校验**的问题：

- **Android OTA Bridge（`pabld`）与 WebUI**
  - **本地权限提升**：`/dev/pabl_ota/pabld.sock` 或运行时临时目录权限/访问控制缺陷，导致**非 Root 普通 Android 应用**可向 `pabld` 发送指令、提权或篡改物理分区。
  - **命令注入与 XSS**：WebUI 调用 `ksu.spawn` / `ksu.exec` / `pabld` 处理文件名、路径、配置项、远程清单或插件元数据时存在命令注入，或插件沙箱页（`<iframe srcdoc>`）存在逃逸至宿主 WebUI 权限的缺陷。
  - **归档解包逃逸**：`pabld flash-ak3` 或插件安装包解压时绕过路径穿越（Zip Slip）、符号链接或尺寸/条目数限制。
- **在线更新与刷写完整性校验**
  - 在线更新（`update.json` / `pabld fetch-url`）绕过 SHA-256 哈希校验或设备 `aliases` 匹配校验。
  - `fastboot flash pabl_fb` 绕过 `pabl_fb.device=` 机型强校验，导致异机型固件被刷入。
- **固件内部显式安全门控（EL1）**
  - 无需执行 `fastboot flashing unlock_critical` 即可写入或擦除受保护关键分区与校准分区（如 `persist`、`modemst*`、`xbl`、`raw_abl`、单端 GPT 等）。
  - 绕过默认 `abl` 保护、RPMB 写操作易失门控、首次启动未同意许可时的受限恢复模式，或违背 `DeviceInfoInit` 只读回退等核心不变量。
- **构建、提取与 CI 供应链**
  - `scripts/extract_dxe.py` 绕过锁定原厂固件或补丁后 DXE 的 SHA-256 精确校验。
  - `.github/workflows/` 中的工作流权限配置不当或脚本注入漏洞。

### 4. 如何私密报告漏洞

请**不要**就尚未修复的安全漏洞直接提交公开 Issue 或 Pull Request。

请通过 GitHub 私有漏洞报告（Private Vulnerability Reporting）提交：
- 入口：[提交私有安全报告](https://github.com/WASDDestroy/post-abl-fastboot/security/advisories/new)

提交报告时建议包含以下信息以加快复现与定位：
1. 受影响组件（`UEFI 固件` / `pabld` / `WebUI` / `脚本` / `CI`）及对应的 Commit SHA 或发行版本号；
2. 涉及的设备型号与系统环境（如适用）；
3. 清晰的复现步骤、最小概念验证（PoC）及触发条件；
4. 实际安全影响评估（明确说明突破了哪项安全边界）。

> [!NOTE]
> 请在日志与截图中脱敏个人设备标识（`GSN`、`PSN`、`IMEI`、序列号、MAC 地址等），且不要附带任何原厂闭源二进制或完整分区镜像转储。

在维护者确认并发布修复前，请配合进行负责任的协调披露（Coordinated Disclosure）。

---

## Security Policy

### 1. Supported Versions & Response Expectations

Post-ABL Fastboot (PABL-FB) is currently in early experimental stage (Alpha) and maintained on a volunteer basis:

| Version / Branch | Security Support Status |
| --- | --- |
| `main` branch / latest GitHub Release | Best-effort |
| Older releases & unofficial forks | Not supported |

- This project does **not** offer a bug bounty program.
- Maintainers triage and address valid reports on a best-effort basis with no guaranteed SLA.

### 2. Threat Model & Expected Behavior (Out of Scope)

PABL-FB is a Post-ABL UEFI bootloader firmware and companion root-level Android OTA bridge for personally owned Qualcomm Android devices. Its operating model inherently assumes **physical device access, custom EL1 boot execution (including NO_AVB paths), and root privileges on Android (KernelSU)**.

The following behaviors are **by design or outside our trust boundary** and are **not** considered security vulnerabilities:

- **Physical Access & USB Fastboot Capabilities**: This project does not defend against an attacker with physical access or USB Fastboot connectivity. The following are intentional features (see [docs/fastboot-commands.md](docs/fastboot-commands.md)):
  - Default-allowed standard Fastboot commands (`fastboot fetch`, non-critical `flash` / `erase`, `boot`, `set_active`, etc.) regardless of lock state;
  - User-initiated `fastboot oem toggle-oem-unlock`, Bootloader unlock, or RPMB operations;
  - Bypassing stock AVB2 enforcement in NO_AVB mode to boot custom kernels or UEFI ESP targets.
- **Root-Privileged Android Assumptions**: `pabld` reading/writing block devices under root, as well as third-party root event plugins or AnyKernel3 package scripts voluntarily installed and executed by the user, fall within the user's own trust boundary.
- **Proprietary Stock Firmware & Upstream Issues**: Vulnerabilities in proprietary Qualcomm / OEM DXE binaries extracted from stock firmware, stock ABL / XBL / TrustZone / hardware, or upstream issues in Project Mu / EDK2 / `mu_aloha_platforms` / CodeLinaro `QcomModulePkg` / KernelSU should be reported directly to the respective upstream project or vendor.
- **Documented Hardware & Operational Safety Risks**: Known risks already disclosed in [README.md](README.md) and documentation (such as thermal/battery hazards from unattended charging in PABL-FB, or bricking caused by misusing `unlock_critical`, GPT, or RPMB operations) are safety advisories rather than security vulnerabilities.

### 3. In-Scope Security Boundaries

We welcome reports where an **explicitly documented security invariant, privilege boundary, or integrity check** can be bypassed:

- **Android OTA Bridge (`pabld`) & WebUI**
  - **Local Privilege Escalation**: Improper permissions or access control on `/dev/pabl_ota/pabld.sock` or runtime staging directories that allow an **unprivileged (non-root) Android app** to invoke `pabld`, escalate privileges, or modify block devices.
  - **Command Injection & XSS**: Shell/command injection when WebUI invokes `ksu.spawn` / `ksu.exec` / `pabld` with untrusted filenames, paths, configuration values, remote manifests, or plugin metadata; or sandbox escape from plugin `<iframe srcdoc>` views into the host WebUI context.
  - **Archive Extraction Escapes**: Bypassing path traversal (Zip Slip), symlink, or size/entry limits in `pabld flash-ak3` or plugin archive extraction.
- **Update & Flashing Integrity**
  - Bypassing SHA-256 checksum verification or device `aliases` matching in online updates (`update.json` / `pabld fetch-url`).
  - Bypassing strict `pabl_fb.device=` validation in `fastboot flash pabl_fb`, allowing a mismatched device image to be flashed.
- **Explicit Firmware Safety Gates (EL1)**
  - Writing or erasing protected critical/calibration partitions (such as `persist`, `modemst*`, `xbl`, `raw_abl`, single-ended GPT, etc.) without `fastboot flashing unlock_critical`.
  - Bypassing default `abl` write protection, volatile RPMB write gating, first-boot unaccepted-license restricted recovery mode, or core invariants such as `DeviceInfoInit` remaining read-only.
- **Build, Extraction & CI Supply Chain**
  - Bypassing locked stock firmware or patched DXE SHA-256 verification in `scripts/extract_dxe.py`.
  - Workflow permission misconfigurations or script injection vulnerabilities in `.github/workflows/`.

### 4. Reporting a Vulnerability

Please **do not** disclose unpatched security vulnerabilities via public GitHub Issues or Pull Requests.

Instead, report them privately through GitHub Private Vulnerability Reporting:
- Advisory URL: [Submit a Private Security Advisory](https://github.com/WASDDestroy/post-abl-fastboot/security/advisories/new)

To help us reproduce and triage the issue efficiently, please include:
1. Affected component (`UEFI firmware` / `pabld` / `WebUI` / `scripts` / `CI`) and the commit SHA or release version;
2. Target device model and OS/environment details (if applicable);
3. Clear reproduction steps or a minimal proof of concept (PoC);
4. Practical security impact and which explicit boundary is violated.

> [!NOTE]
> Please redact personal device identifiers (`GSN`, `PSN`, `IMEI`, serial numbers, MAC addresses) from any logs or screenshots, and do not attach proprietary OEM binaries or full partition dumps.

Please allow reasonable time for triage and remediation before public disclosure (coordinated disclosure).
