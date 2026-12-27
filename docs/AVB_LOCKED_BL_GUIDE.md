# Lenovo Legion Y700 Gen 4 (TB322FC) Locked-BL AVB 防爆红与签名技术指南

## 1. 为什么 Y700 四代免解 BL 刷入未签名镜像会「爆红 (Red State)」？

联想拯救者 Y700 四代（`TB322FC` / SM8750P）出厂 Bootloader 使用 **AOSP 公开测试密钥 `testkey_rsa4096.pem`**（公钥 SHA-1：`2597c218aae470a130f61162feaae70afd97f011`，算法：`SHA256_RSA4096`）进行 AVB 2.0 校验。因此即便不解锁 Bootloader，只要修改后的分区镜像符合 `vbmeta` 链与密钥签名规则，ABL 仍可正常引导进入系统（Green / Yellow State）。

实测提取自 `TB322FC` 原厂底包 `vbmeta.img` 的分区验证拓扑如下：

| 分区 | 分区大小 | 原厂 `vbmeta` 验证方式 | Rollback Loc | 未签名直接刷入后果 |
| --- | --- | --- | --- | --- |
| `boot` | 96 MiB | **Chain Partition**（独立链式签名） | `3` | 立即爆红（Red State） |
| `recovery` | 100 MiB | **Chain Partition**（独立链式签名） | `1` | 无法进入 Recovery / 爆红 |
| `vbmeta_system` | 64 KiB | **Chain Partition**（独立链式签名） | `2` | 立即爆红 |
| `init_boot` | 8 MiB | **Inline Hash**（哈希内联写入 `vbmeta`） | — | 立即爆红（KSU/SukiSU/BakaSU 常见踩坑！） |
| `vendor_boot` | 96 MiB | **Inline Hash**（哈希内联写入 `vbmeta`） | — | 立即爆红 |
| `dtbo` | 32 MiB | **Inline Hash**（哈希内联写入 `vbmeta`） | — | 立即爆红 |

---

## 2. Gugu-YARP 双模式 AVB 签名引擎 (`gugu_avb`)

`Gugu-YARP` 内置原生 C++17 / BoringSSL 签名引擎（`tools/gugu_avb`），完全兼容 Google 官方 `avbtool.py verify_image --follow_chain_partitions`，同时支持以下两种模式：

### 模式 A：非链式签名 (`Non-Chained` — 默认推荐用于 `init_boot` / `vendor_boot` / `dtbo`)
1. 保留原厂分区的 `com.android.build.*.os_version`、`security_patch`、`fingerprint`、`salt` 与 `rollback_index`（防止反回滚触发）。
2. 为目标镜像重新计算 SHA-256 Hash Descriptor 并附加标准 64 字节 `AVBf` Footer。
3. **自动同步更新 `vbmeta_<slot>`** 中对应分区的内联 Hash Descriptor，并使用 `testkey_rsa4096.pem` 重签 `vbmeta`。
4. **优点**：100% 保持原厂 `vbmeta` 结构拓扑，不占用额外 Rollback Index Location。

### 模式 B：链式签名 (`Chained` — 默认用于 `boot` / `recovery`，也可提升 `init_boot` 为独立链分区)
1. 使用 `testkey_rsa4096.pem`（或用户自定义 PEM 密钥）对目标镜像自身的 AVB VBMeta 块进行 `SHA256_RSA4096` 独立签名并写入 `AVBf` Footer。
2. 若目标分区原为 `vbmeta` 内联哈希（如 `init_boot`），自动将其**提升为 `ChainPartitionDescriptor`**（自动分配未占用的 Rollback Index Location，例如 loc `4`）并同步重签 `vbmeta`。
3. **优点**：一旦提升为链式分区，后续再单独刷入已签名的 `init_boot` 或 `boot` 时，无需再反复改动 `vbmeta`！

---

## 3. 刷入前防爆红校验与拦截（Pre-Flash Guard）

在 `Gugu-YARP` 中刷入 `.img` 至关键分区（`boot`、`init_boot`、`vendor_boot`、`dtbo`、`recovery`、`vbmeta*`）前，确认页会实时运行 `gugu_avb::preflight_check()` 并展示 ColorOS 护盾卡片：
- **`SAFE_GREEN`（绿标安全）**：镜像签名与当前槽位 `vbmeta` 完全匹配，免解 BL 可直接安全刷入。
- **`NEEDS_SIGN_NONCHAINED` / `NEEDS_SIGN_CHAINED`（红/黄预警）**：检测到未签名或哈希不匹配。
  - 若开启 **「刷入前自动 AVB 签名」**（默认开启）：滑动确认后自动完成签名与 `vbmeta` 同步，校验达到 `SAFE_GREEN` 后再写入分区。
  - 若关闭自动签名且开启 **「拦截未签名关键分区镜像刷入」**（默认开启）：直接阻止危险刷入并在终端提示原因，彻底杜绝手误变砖。

同时，在 **重启系统 (Reboot -> System)** 前，`Gugu-YARP` 会自动对当前活动槽位的 `boot` / `init_boot` / `vendor_boot` / `dtbo` 与 `vbmeta` 执行实时防爆红体检；如存在未签名异常，重启页顶部会弹出醒目红色警告提示先前往 **AVB 签名与防爆红** 一键修复。

---

## 4. ZUX A17 / A16-358 特殊适配与防回滚（ARB）检测（实验性）

### 4.1 ZUX A17 / A16-358 `abl` 与 `vbmeta_system` 变更说明
从 ZUXOS A16-358 及 ZUXOS A17 开始，官方底层做了两项影响免解 BL 签名的变动：
1. **新版 `abl` 校验收紧**：若设备当前运行新版 A17 / A16-358 `abl`，直接用 AOSP `testkey_rsa4096` 签名可能被拒。Gugu-YARP 内置 `gugu_avb inspect-abl` 实时比对当前槽位 `abl` 的 SHA-256（兼容旧版免解 `abl` SHA-256 为 `f663a333ab1636cd53b4671e2fbcf0ad00be2cb3353c57f50c5ca27ca4a8375f`），并在 AVB 护盾页第一时间提示是否需要先回退兼容旧版 `abl`。
2. **`init_boot` 描述符迁至 `vbmeta_system`**：原厂 A17/358 将 `init_boot` 哈希描述符放入 `vbmeta_system` 而非 `vbmeta`。Gugu-YARP 提供一键 **「A17/358 迁移 `init_boot`」**（`gugu_avb migrate-a17`），且在刷前签名与 9008 转换时自动触发：
   - 从 `vbmeta_system` 干净剥离 `init_boot` 哈希及属性（完整保留 `pvmfw`、`system`/`system_ext`/`product` 与原 `rollback_index`）；
   - 将最新 `init_boot` 哈希描述符迁入 `vbmeta` 并同步重签两者。

### 4.2 防回滚（Anti-Rollback / ARB）检测与对齐重签（实验性）
> **重要事实说明**：高通 SM8750 平台存在两层防回滚机制：
> 1. **硬件级 QFPROM eFuse / RPMB 熔断计数器**：一旦刷入更高版本底层固件（`xbl` / `tz` / `aop` 等）触发熔断，**硬件不可逆且软件无法清零**；因此 Gugu-YARP 的 9008 引擎默认屏蔽底层固件分区是最核心的防熔断手段。
> 2. **软件级 AVB `rollback_index`**：记录在 `vbmeta` / `vbmeta_system` / `boot` 等分区头部（例如 `1788566400` 对应 `2026-09-05`）。当需要降级刷入旧版 `boot` / `vbmeta_system` 时，若其 `rollback_index` 低于当前槽位历史最高值会导致免解 BL 爆红。Gugu-YARP 提供 **「对齐回滚索引（实验性）」**，支持检测各分区实时回滚索引并将目标分区按当前槽位最高值重签，规避降级时的 AVB 回滚拒绝。

---

## 5. 命令行工具用法 (`gugu_avb`)

```bash
# 查看镜像 AVB 结构与公钥 SHA-1
gugu_avb inspect /sdcard/init_boot.img

# 检测当前槽位 abl 兼容性（兼容旧版 vs A17/358 新版）
gugu_avb inspect-abl /dev/block/by-name/abl_a

# 检测当前槽位 AVB 防回滚索引（实验性）
gugu_avb arb-inspect _a

# A17 / 358 一键从 vbmeta_system 剥离 init_boot 并迁入 vbmeta
gugu_avb migrate-a17 vbmeta_system.img vbmeta_system_fixed.img \
  vbmeta.img vbmeta_fixed.img init_boot.img

# 刷入前防爆红校验
gugu_avb preflight /sdcard/ksu_init_boot.img init_boot /dev/block/by-name/vbmeta_a

# 非链式签名（同步生成重签后的 vbmeta）
gugu_avb sign-nonchained /sdcard/ksu_init_boot.img /tmp/init_boot_signed.img \
  init_boot --vbmeta-in /dev/block/by-name/vbmeta_a --vbmeta-out /tmp/vbmeta_signed.img

# 链式签名（可选 --rollback-index 对齐回滚索引）
gugu_avb sign-chained /sdcard/new_boot.img /tmp/boot_signed.img boot --rollback-index 1788566400
```
