# Qualcomm 9008 (EDL) 线刷包自动转卡刷 & 流式直刷指南 (`gugu_edl`)

针对联想拯救者 Y700 四代（`TB322FC`）市面上绝大多数底包/移植包均为高通 9008 线刷包的现状，Gugu-YARP 内置了原生 C++17 引擎 `gugu_edl`，无需电脑与 QFIL，直接在 Recovery 内完成：

1. **自动识别与自选目录**：
   - 自动扫描 `/sdcard/Download`、`/sdcard/9008`、`/usbstorage` 等目录下含 `rawprogram*.xml` 的 9008 文件夹；
   - 支持在 9008 专页点击 **「自选 9008 目录 / XML」** 手动浏览任意位置（含 U 盘 OTG）；
   - 在主页 **「安装刷入」** 文件浏览器中直接点选 `rawprogram*.xml` 也会自动识别并跳转至 9008 转换/直刷页。
2. **双模式输出**：
   - **模式 A（一键转为标准卡刷 ZIP64）**：采用 **ZIP64 STORE（无压缩直存）**，突破传统 4 GiB 限制（原生支持 8 GiB+ `super.img`），按 UFS 全速打包，内置 `META-INF/com/google/android/update-binary` 与 `gugu_edl_plan.tsv`，其他 TWRP/YARP 也可直接卡刷。
   - **模式 B（免转换直接流式刷入）**：内置原生 Android Sparse (`0xED26FF3A`) 流式解码器，边解码边写入 UFS 分区，省去一半存储空间。
3. **Recovery 双向保护与替换策略**：
   - **转卡刷包模式**：提供 **「将包内 recovery 替换为本机 Gugu-YARP」** 开关（**默认关闭**）；勾选后自动从当前槽位提取本机 Gugu-YARP 替换或注入生成的卡刷包 `images/recovery.img`。
   - **免转换直接刷入模式（反向保护）**：默认开启 **「直刷保护：不刷入包内 rec 并刷后校验卡槽防覆盖」** —— 刷前锁定本机 Gugu-YARP 卡槽 SHA-256 与镜像快照，跳过包内 `recovery` 分区，刷完后立即复查卡槽哈希确认未被覆盖（如异常自动回写恢复）；另提供 **「直刷双保险：刷入完成后自动再重刷一遍 Gugu-YARP」** 开关。
4. **永久硬锁定安全红线（不可解除）**：
   - 强制跳过 `PrimaryGPT` / `BackupGPT`、`devinfo`（保护 SN 与 BL 状态）、`persist`（保护 `.sn.bin` / SPU 密钥 / Wi-Fi 校准）、`spunvm`、`apdp`、`lenovolock`、`userdata`、`ALIGN_TO_128K_*`。
   - 默认仅处理 **核心 ROM 分区**（`super` / `boot` / `init_boot` / `vendor_boot` / `dtbo` / `vbmeta*` 等），默认不刷底层固件（`xbl` / `abl` / `tz` / `uefi` 等，避免意外抬升硬件防回滚熔断）与 `recovery` 自身。
4. **免解 BL 自动防爆红与 A17/358 自动迁移**：
   - 默认开启「自动对 `boot`/`init_boot` 执行 AVB 防爆红签名」；
   - 若检测到 9008 包属于 ZUX A17 / A16-358 布局（`vbmeta_system` 中包含 `init_boot` 描述符），自动将其从 `vbmeta_system` 剥离并迁入 `vbmeta`，同时保留原 `rollback_index` 与 `pvmfw` 哈希。

## 本机分区卡刷包制作（独立页面，含 AVB 签名校验提醒）

支持通过独立的 **「制作分区卡刷包」** 页面直接从当前槽位导出并制作标准卡刷包 ZIP64（输出至 `/sdcard/Gugu-YARP/packed/`，附带 `update-binary`、`gugu_edl_plan.tsv` 与 `GUGU_PACK_INFO.txt` 校验清单）：

- **4 枚一键快捷预设**：
  - **一键制作 `boot` 内核包**：导出当前槽位 `boot` 并校验链式 AVB；
  - **一键制作 `init_boot + vbmeta` 包**：导出 `init_boot` 与 `vbmeta` 并校验 AVB；
  - **一键制作完整引导包（5 分区）**：一次性打包 `boot + init_boot + vendor_boot + dtbo + vbmeta`；
  - **一键制作 `recovery` 卡刷包**：独立导出当前槽位 `recovery` 并校验链式 AVB（无需打包 `vbmeta`）。
- **自由多选分区**：支持按需勾选 `boot` / `init_boot` / `vendor_boot` / `dtbo` / `recovery` / `vbmeta` / `vbmeta_system` / `odm` / `system_ext`；永久屏蔽 `devinfo`、`persist`、`spunvm`、`userdata` 等隐私/SN 分区防止误打包泄露。
- **打包前强制 AVB 签名校验**：若检测到所选分区存在未签名、签名损坏或与 `vbmeta` 哈希不匹配的情况，页面立即弹出红色 **「[签名异常提醒]」** 并在 `GUGU_PACK_INFO.txt` 写明风险；亦可选开「签名异常时自动 AVB 重签修复」自动修正并同步 `vbmeta` 后再打包。

### CLI 用法示例

```bash
# 仅打包并校验（签名异常会高亮提醒）
gugu_edl pack-parts /sdcard/Gugu-YARP/packed/boot_share.zip --parts boot --slot _a

# 打包 init_boot + vbmeta 并在检测到签名异常时自动修复
gugu_edl pack-parts /sdcard/Gugu-YARP/packed/ksu_share.zip --parts init_boot,vbmeta --slot _a --auto-sign
```
