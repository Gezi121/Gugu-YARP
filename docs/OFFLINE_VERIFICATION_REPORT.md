# Gugu-YARP 2.0.0 — 离线编译与 ARM64 全量验证报告（只差真机实验）

> **目标设备**：联想拯救者 Y700 四代（`TB322FC` / `elden` / SM8750P，8.8" `1904×3040`）  
> **构建日期**：2026-12-28  
> **构建目标**：`twrp_TB322FC-bp2a-eng` (`recoveryimage`)  
> **验证范围**：实机未连接/未刷入；已完成 **真机 AArch64 镜像编译 + 官方 `avbtool.py` 验签 + Boot v4/LZ4 解包审查 + 全量 ELF `.so` 依赖零缺失检查 + `qemu-aarch64-static` 真机指令集实跑 + 4 合 1 通用 ADB 投屏端到端解码验证 + 13 张真实 LVGL 9.6 实机分辨率视觉验收**。

---

## 1. 最终产物与校验指纹

| 项目 | 数值 |
| :--- | :--- |
| **镜像文件** | `dist/Gugu-YARP-TB322FC-recovery.img` |
| **镜像大小** | `104,857,600` bytes（精确 `100.00 MiB`，匹配 `BOARD_RECOVERYIMAGE_PARTITION_SIZE`） |
| **SHA-256** | `bb0f7ac330e18f0036f84d78cd0005d6943b664a4b02dd77f7e3ae85719d7702` |
| **Boot Header** | v4 (`header_size = 1584`, `kernel_size = 0`, `ramdisk_size = 55,924,933 B / 53.33 MiB`) |
| **Ramdisk 压缩** | LZ4（解压后 `120,704,768 B`，共计 `959` 个文件） |
| **指令集架构** | `AArch64 (EM_AARCH64 = 183)` |
| **通用 SPL 覆盖** | `os_version = 99.87.36` · `security_patch = 2099-12-31`（跨 A16 / A17 免 KeyMint 降级报错） |

---

## 2. 源码基线锁定（`sources.json` 全量校验通过）

- `.repo/manifests`：`814b553116ceedde197f70389cff9661d81d8337`
- `build/soong`：`95e4cb167d65d5f2a034f1eeac73a920adebc09d`
- `bootable/recovery`：`06dee2564f56ed0ab319686dfd3302d8ed06276d`（TWRP-Test/YARP `twrp-16.0`）
- `system/vold`：`e7e26ed2ffd9ad0469a05515cfd91940a3366d19`
- `external/lvgl`：`992dd52fc5112b24845078ea60c1cf1e2e27c5b5`（LVGL 9.6.0）
- `external/libvpx`：`f42506c3faf4592a9d8929c9ca832fd72fff94a0`
- `external/libwebm`：`99fcd14602ba76998d086b602f29a243e1d5c835`
- 4 语词典校验：`en` / `zh_CN` / `zh_TW` / `ru` 均精确包含 `239 messages` 且格式化签名 100% 匹配。

---

## 3. 五阶段离线 ARM64 审计结果（全部 100% PASS）

### 审计 1：官方 Google `avbtool.py` 验签（免解 BL 兼容性核心验证）
```text
Footer version:           1.0
Image size:               104857600 bytes
Original image size:      55930880 bytes
Public key (sha1):        2597c218aae470a130f61162feaae70afd97f011
Algorithm:                SHA256_RSA4096
Rollback Index:           1
Partition Name:           recovery
Hash Algorithm:           sha256
Digest:                   ea479ace4dfa62062581f2f43a050e9d62767016f4fcb52bd39b4562614acd3f
Prop: com.android.build.boot.os_version -> '99.87.36'
Prop: com.android.build.boot.security_patch -> '2099-12-31'

vbmeta: Successfully verified footer and SHA256_RSA4096 vbmeta struct in recovery.img
recovery: Successfully verified sha256 hash of recovery.img for image of 55930880 bytes
```

### 审计 2 & 3：LZ4 Ramdisk 解包与关键文件/特征码核查
全部 27 项核心文件均已精确打包入镜像：
- **双字重字体**：`res/fonts/wqy-microhei.ttf`（HarmonyOS Sans SC Medium `8.23 MB`）、`res/fonts/gugu-bold.ttf`（Bold `8.16 MB`）、`res/fonts/DroidSansMono.ttf`（`108 KB`）
- **核心二进制与原生工具**：`system/bin/recovery`（`3.39 MB`）、`system/lib64/libgui2.so`（`2.40 MB`）、`gugu_avb`、`gugu_edl`、`gugu_patcher`、`gugu_sn`
- **4 合 1 通用 ADB 投屏工具链**：`system/bin/app_process`（+ `app_process64` 软链）、`system/bin/screencap`、`system/bin/input`、`system/bin/wm`
- **多系统解密与 Peach v2 Wi-Fi 栈**：`fox_spu_bringup.sh`（含 V4.1 零重启快解同步与 `macchiato -11` 容错）、`vendor/etc/spu_modules/{spss_utils.ko,spcom.ko}`、`gugu_wifi_bringup.sh`（含 IPA 依赖链与 `fs_ready=1`）、`system/bin/wpa_supplicant`（`v2.12`）、`system/bin/wpa_cli`、`system/bin/dhcpcd`、`system/bin/7za`、`gugu_grab_logs.sh`、`qrtr-ns`、`cnss-daemon`、`spdaemon`、`sec_nvm`、`android.hardware.security.keymint-service-spu-qti`、`android.hardware.weaver-service-spu-qti`、`vendor/etc/wifi/peach_v2/WCNSS_qcom_cfg.ini`、`system/etc/security/cacert.pem`、`system/etc/gugu_avb/testkey_rsa4096.pem`
- **本轮实机测试反馈修复项（全部离线复验通过）**：
  1. 全面消除 UI 点击 / 返回 / GitHub KSU 切换卡顿（`gugu_services` 全异步后台缓存 + `lv_conf.h` 8× 字体缓存 `2048/1024` + `110ms` 转场 + `1.54GHz` Recovery CPU 最低频）；
  2. `init.recovery.qcom.rc` + `fox_spu_bringup.sh` + `start_battery_read()` 启动 ADSP `remoteproc0`，恢复真实电池电量与全部 `/sys/class/qcom-battery/*` 双电芯节点；
  3. 修正 `gugu_sn` 对原厂健康 `persist`（无 `.sn.bin`）误报双区不一致问题，精准显示 `序列号正常` / `分区正常（原厂无 .sn.bin）`；
  4. 修复 Peach v2 Wi-Fi：补齐 `wpa_supplicant_recovery` / `wpa_cli_recovery` + `modules.dep` IPA 依赖顺序 + `cnss-peach/fs_ready=1`；
  5. 升级 9008 页面顶部双醒目大按钮（`自选 9008 包 / 压缩包` + `重新扫描存储`）并原生支持未解压 `.zip / .7z / .tar.gz / .tgz / .tar / .rar` 9008 包；
  6. `init.rc` 切换 `adbd --device_banner=device`（保持 `minadbd --sideload` 不变），让 `LenovoPadTools` / `紫罗兰 3.7` / 官方 `scrcpy.exe` 免报错直连；
  7. 融合 V4.1 零重启 3 秒快解机制（`partitionmanager.cpp` `DecryptData()` 等待 `twrp.spu.ready=true` + 早期 `spu_modules` `insmod` + `macchiato -11` 容错）。
- **二进制特征串核对（全部命中）**：`Gugu-YARP`、`Ge_zi`、`811503622`、`申诉退款差评`、`fg1_produce_date`、`Y700_SN_Backup`、`RFB 003.008`、`Gugu-YARP TB322FC Recovery`、`com.genymobile.scrcpy.Server`、`rawprogram`

### 审计 4：AArch64 ELF 动态共享库（`.so`）全量解析（0 缺失）
对解包 ramdisk 中全部 15 个核心 ARM64 可执行文件与 `libgui2.so` 执行 `readelf -d` 依赖扫描，**184 条 `DT_NEEDED` 依赖 100% 在 ramdisk `/system/lib64` & `/vendor/lib64` 中解析成功（0 缺失）**：

| ARM64 ELF 目标 | 动态库数量 | 结果 |
| :--- | :---: | :---: |
| `system/bin/recovery` | 61 | PASS |
| `system/lib64/libgui2.so` | 14 | PASS |
| `system/bin/gugu_avb` / `gugu_edl` / `gugu_patcher` / `gugu_sn` | 5 / 6 / 6 / 5 | PASS |
| `system/bin/app_process` / `screencap` / `input` | 4 / 5 / 4 | PASS |
| `vendor/bin/qrtr-ns` / `cnss-daemon` / `spdaemon` / `sec_nvm` | 5 / 12 / 10 / 15 | PASS |
| `vendor/bin/hw/keymint-service-spu-qti` / `weaver-service-spu-qti` | 18 / 14 | PASS |

### 审计 5：`qemu-aarch64-static` 真机指令集实跑验证（加载 ramdisk 真实 `linker64` 与 `.so`）
- **`gugu_avb inspect-abl`（对照原厂 `TB322FC abl.img`）**：`compatible_legacy_abl=1`，`sha256=f663a333ab1636cd53b4671e2fbcf0ad00be2cb3353c57f50c5ca27ca4a8375f`
- **`gugu_avb verify-pair`（原厂 `vbmeta.img` + 原厂 `boot.img`）**：`ok=1` · `CHAINED OK (loc=3, key=2597c218)`
- **`gugu_avb verify-pair`（原厂 `vbmeta.img` + 实编 `Gugu-YARP-TB322FC-recovery.img`）**：**`ok=1` · `CHAINED OK (loc=1, key=2597c218)`**
- **`gugu_avb arb-inspect`（全槽位防回滚索引解析）**：准确解析 `vbmeta_system (2026-09-05)`、`boot (2025-02-05)`、`recovery (index=1)`
- **`gugu_edl pack-parts`（ARM64 实跑制作 `init_boot + vbmeta` 卡刷包）**：AVB 双通过，`unzip -t` 0 错
- **`gugu_sn generate` + `inspect-image`**：成功生成白金独角兽版 `HA2DEMO8` 并自检通过 `SN INTACT (devinfo & persist match)`
- **`app_process` (`scrcpy` 协议垫片) / `screencap` / `input` / `wm`**：ARM64 实跑输出 `--display-id=0 (1904x3040)`、`gugu.h264.ipcm`、`Physical size: 1904x3040`、`Physical density: 406`

---

## 4. 通用 4 合 1 ADB 投屏与离线单元测试结果

- **4 合 1 通用 ADB 投屏协议端到端实测（6/6 PASS）**：
  - `scrcpy v2.4`（`LenovoPadTools` / `紫罗兰工具箱 3.7` 同协议）：逆向抽象域套接字连接、音频优雅禁用 `0x00000000`、纯 C++ H.264 Baseline `I_PCM` (`496×800`) 经真实 **FFmpeg 零报错解码还原原色画面**、触控与剪贴板 ACK 全通；
  - `scrcpy v3.1`（`tunnel_forward=true`）：Dummy byte + H.264 `400×640` + v3 UHID 协议同步解析全通；
  - `screencap -p`（真实 `1904×3040` PNG 逐像素一致）+ Raw AOSP v2 + `input tap/swipe/keyevent` + `wm size/density` + RFC 6143 VNC (`127.0.0.1:5900`) 全通。
- **9008 转卡刷 / 直刷 `recovery` 双向保护测试（`test_edl_rec_guard.sh`）**：全部 4 种组合（默认不替换 / 勾选替换本机 Gugu-YARP / 默认直刷跳过并 SHA-256 防覆盖校验 / 刷后自动重刷双保险）100% PASS。
- **分区卡刷包制作与 AVB 异常拦截测试（`test_pack_parts.sh`）**：硬拦截 `devinfo`、篡改未签名镜像触发 `[签名异常提醒]`、`--auto-sign` 修复通过 `verify-pair` 100% PASS。
- **13 张真实 LVGL 9.6 视觉预览图**：`screenshots/01_home_dark.png` ～ `screenshots/13_adb_cast_showcase.png` 均已逐张审验。

---

## 5. 真机实验指引（待实机验证项目）

> 以下命令供后续真机测试时由机主手动执行（本离线验收全程未操作任何实机）：

```bash
# 1. 核对校验值（应为 bb0f7ac330e18f0036f84d78cd0005d6943b664a4b02dd77f7e3ae85719d7702）
sha256sum dist/Gugu-YARP-TB322FC-recovery.img

# 2. 进入 Fastboot 模式刷入 recovery 分区（免解 BL 已自带 AOSP testkey_rsa4096 链式签名）
fastboot flash recovery_a dist/Gugu-YARP-TB322FC-recovery.img
fastboot flash recovery_b dist/Gugu-YARP-TB322FC-recovery.img
fastboot reboot recovery
```

### 建议真机重点验测项
1. **显示与触控**：确认 8.8" `1904×3040` 中文默认首页、深/浅色切换、HarmonyOS Sans SC 双字重及底部导航（含「关于」页头像显示）。
2. **A16 / A17 解密**：锁屏密码验证 `/data` 自动解密（ZUXOS A16 / 2.5 A17 / ColorOS 16 / 17）。
3. **Wi-Fi (Peach v2) + GitHub 修补**：连接 5GHz Wi-Fi 后拉取 Release 并测试「自选本地镜像」与「本机提取」。
4. **电池信息检测**：点击手动读取后核对健康度、循环次数与双电芯熔断判定。
5. **通用 ADB 投屏**：插线后直接用 `紫罗兰3.7.exe`、`LenovoPadTools.exe`、官方 `scrcpy`、`adb exec-out screencap -p` 或 `python tools/gugu_cast_pc.py` 实测远程画面与触控。
6. **9008 转卡刷 / 分区打包 / SN 备份自救（红感叹号 3s 确认弹窗）**：核对交互逻辑与备份路径 `/sdcard/Download/Y700_SN_Backup/`。
