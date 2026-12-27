# Gugu-YARP — Flagship LVGL Recovery for Lenovo Legion Y700 Gen 4 (`TB322FC`)

[![Build Gugu-YARP TB322FC Recovery](https://github.com/Gezi121/Gugu-YARP/actions/workflows/build-gugu-yarp.yml/badge.svg)](https://github.com/Gezi121/Gugu-YARP/actions/workflows/build-gugu-yarp.yml)
![Platform](https://img.shields.io/badge/Device-Lenovo%20Y700%20Gen4%20(TB322FC)-1677FF)
![Android](https://img.shields.io/badge/Decrypt-A16%20%26%20A17%20ZUXOS%2FColorOS-00B578)
![UI](https://img.shields.io/badge/GUI-ColorOS%2015%20%2F%20iPadOS%20Studio%20LVGL%209.6-6366F1)
![License](https://img.shields.io/badge/License-Apache--2.0-slate)

**Gugu-YARP** 是基于 [TWRP-Test/YARP (`twrp-16.0` LVGL `gui2`)](https://github.com/TWRP-Test/android_bootable_recovery) 深度魔改、专为 **联想拯救者 Y700 四代（`TB322FC` / SM8750P）** 打造的旗舰开源 Recovery（默认简体中文，内置中/繁/英/俄 4 语言）：

> **作者：Ge_zi** ｜ **咕咕交流群（QQ）：`811503622`**  
> **公益开源声明：本 REC 为公益开源免费，如付费购买请进行申诉退款差评！**

- **大厂级无边框视觉语言（深色 OLED 黑 & 浅色丝瓷白）+ 双字重 HarmonyOS Sans SC**：
  - 采用 **HarmonyOS Sans SC `Bold` + `Medium`** 真实双字重排版体系与 8.8 英寸 (`1904×3040`) 平板专属构图；
  - 首页采用「关于本机」式无边框设备参数卡 + 2×2 核心功能 Bento 卡片 + 双列分组设置清单，去除冗杂边框与廉价堆叠。
- **Android 16 & Android 17 多系统全自动 `/data` 解密（ZUXOS A16 / ZUXOS 2.5 A17 / ColorOS 16 / ColorOS 17）**：
  - 完整整合高通 SPU + Weaver AIDL + KeyMint + Gatekeeper (`spu` + `default`) + Metadata/FBE v2 顺序拉起链路；
  - 融合通用未来 SPL 覆盖（解决跨版本 KeyMint `KEY_REQUIRES_UPGRADE`）、`erofs` + `ext4` 双文件系统挂载与清晰中文解密失败排查指引。
- **Y700 四代免解 BL「防爆红护盾」、A17/358 适配与防回滚分析 (`gugu_avb`)**：
  - 刷入 `boot` / `init_boot` / `vendor_boot` / `dtbo` / `recovery` / `vbmeta*` 前自动执行 AVB 校验拦截与一键自动签名（支持 **非链式同步 `vbmeta`** 与 **链式 Chain Partition** 双模式），重启系统前自动执行槽位防爆红体检；
  - **ZUX A17 / A16-358 专用适配**：自动检测当前槽位 `abl` 是否为兼容旧版免解 `abl`（对比 SHA-256），支持一键/自动将 `init_boot` 描述符从 `vbmeta_system` 剥离并迁入 `vbmeta`；
  - **防回滚值检测与对齐重签（实验性）**：实时解析全部槽位 AVB `rollback_index`（换算安全补丁日期），支持实验性回滚索引对齐重签，并明确区分不可清零的硬件 QFPROM 熔断与软件 AVB 回滚索引。
- **内置高通 9008 线刷包转卡刷 & 流式直刷 (`gugu_edl`)**：
  - 自动扫描并支持 **手动自选 9008 目录 / `rawprogram*.xml`**，在主页 **「安装刷入」** 文件浏览器中点选 `rawprogram*.xml` 亦可自动识别跳转；
  - 支持 **一键转为 ZIP64 STORE 无压缩标准卡刷包**（突破 4 GiB 限制，全速打包 `super.img`，提供默认关闭的「替换包内 recovery 为本机 Gugu-YARP」选项）及 **免转换流式直刷**（内置 Android Sparse `0xED26FF3A` 流式解码器，反向默认开启「保护不刷包内 rec + 刷后卡槽 SHA-256 校验」，并支持可选「刷后自动重刷巩固一遍 Gugu-YARP」双保险）；
  - 永久硬锁定跳过 `PrimaryGPT`/`BackupGPT`/`devinfo`/`persist`/`spunvm`/`userdata` 防变砖丢码，默认跳过底层固件保护防回滚熔断，并自动联动 `gugu_avb` 防爆红签名与 A17/358 迁移。
- **独立「制作分区卡刷包」页面**：
  - 提供 **「一键制作 `boot` 内核包」**、**「一键制作 `init_boot + vbmeta` 包」**、**「一键制作完整引导包（5 分区）」**、**「一键制作 `recovery` 卡刷包（独立链式分区）」** 快捷按钮及自由多选分区，永久屏蔽 `devinfo`/`persist` 防泄露 SN，打包前强制执行 AVB 签名校验并在签名异常时高亮提醒（支持可选自动修复重签）。
- **Recovery 完整 Wi-Fi（高通 Peach v2）+ GitHub 一键修补签名 (`gugu_patcher`)**：
  - 适配 Y700 四代 `qca_cld3_peach_v2` + `qrtr-ns` + `cnss-daemon` + `wpa_supplicant` + `dhcpcd` + 独立 RFC 1035 UDP DNS 解析器；
  - 直接联网拉取 **KernelSU**、**SukiSU-Nova**、**BakaSU**、**KernelSU-Next**、**AnyKernel3**、**APatch** 最新 Release（支持 GitHub 直连 / `gh-proxy.org` / `ghfast.top`），支持切换 **「本机当前分区提取」**（自动备份 → 修补 → AVB 签名 → 刷入）与 **「自选本地镜像 (.img)」**（浏览选择任意本地/U 盘 `.img` → 修补并完成 AVB 签名 → 导出至 `/sdcard/Gugu-YARP/patched/` 不覆盖本机槽位）。
- **Y700 序列号检测、备份与原地自救 (`gugu_sn`)**：
  - 实时检测本机 `devinfo` 与 `/mnt/vendor/persist/.sn.bin` 一致性，支持 SHA-256 备份还原、普通版 / 白金独角兽版切换、随机 / 自定义 `HA` 后 6 位原地安全修复（不破坏 BL 标志与 SPU/Wi-Fi 校准）；
  - 点击 **「一键自救写入本机」** 时默认弹出带 **红感叹号警示 + 3 秒倒计时防误触确认弹窗**，写入前自动备份当前原机序列号至 `/sdcard/Download/Y700_SN_Backup/`，并在页面与弹窗醒目提示 **序列号变动后必须双清（清除 Cache + 格式化 Data）**。
- **电池信息与双电芯熔断自检（参考咕咕控制台 `BatteryFuseCheckUi`）**：
  - 严格禁止开机或进页自动读取（避免触发 MM8013 `0xF2` Unseal/Seal）；页面醒目展示原厂 ADSP 固件底层潜在风险提示与插电提醒；
  - 手动点击读取后，一次性展示估算健康度 (SOH)、满电/设计容量、循环次数、温度、电压/电流，并按联想原厂 ADSP (`0x6004c790`) + ZUXOS 规则（日期合法性、双电芯跨度 `≤365/366` 天、厂商一致性 `STATE=2`、双电芯电压 `≥3000mV`）逐项核对并判定是否触发原厂熔断，成功后单次开机内存缓存（300ms 串行间隔 + 30s 失败冷却）。
- **开发者与救砖增强工具**：
  - **默认启用全生态通用 USB ADB 投屏与远程操控（4 合 1 协议栈）**：
    - **原生兼容 `scrcpy` v1.x / v2.x / v3.x 协议（实测适配 `紫罗兰工具箱 3.7`、`LenovoPadTools`、官方 `scrcpy`、`QtScrcpy`、`搞机助手`、`Escrcpy`）**：内置原生 C++17 ARM64 `/system/bin/app_process` 协议垫片 + 纯 C++ 无外置依赖 **H.264 Baseline `I_PCM`** 编码器（BT.601 标准色域无损画面），自动创建 `/data/local/tmp`、优雅关闭音频流（`0x00000000`）并完整映射触控/滚轮/按键，**无需 Java/ART/SurfaceFlinger，第三方工具箱直接点击投屏即可用**；
    - **补齐标准 Android `screencap` / `input` / `wm`**：支持 `adb exec-out screencap -p`（真实 PNG）与 AOSP Raw 截屏、`input tap/swipe/motionevent/keyevent`、`wm size/density`，全面兼容任意基于 ADB 截屏反控的工具箱；
    - **内置标准 RFC 6143 VNC (`127.0.0.1:5900`) & 零依赖 `GuguCast` (`127.0.0.1:27183`)**：支持 RealVNC / TigerVNC / TightVNC / noVNC（`adb forward tcp:5900 tcp:5900`）及仓库自带 [tools/gugu_cast_pc.py](tools/gugu_cast_pc.py)（无连接零 CPU 占用）。
  - **开发者崩溃与系统日志抓取（`gugu_grab_logs.sh`）**：开机自动抢救易失性 `/sys/fs/pstore/*` (`ramoops` 死机/Panic 现场日志)，高级页一键打包 `pstore`、`last_kmsg`、`dmesg`、`logcat`、`fox_spu.log`、`tombstones`、`dropbox`、`AVB/ARB` 诊断报告至 `/sdcard/Gugu-YARP/logs/GuguLog_*.tar.gz`；
  - **Root 模块救砖管理（`/data/adb/modules`）**：一键禁用异常模块摆脱卡米重启；下拉快捷面板集成 Wi-Fi / 截屏 / 熄屏 / WebM 录屏。

---

## LVGL 9.6 实机分辨率渲染预览 (`1904×3040` Y700 四代)

> 以下截图均由 `tools/lvgl_preview` 链接真实上游 **LVGL 9.6.0 (`liblvgl_twrp`) + HarmonyOS Sans SC (`Medium` + `Bold`) + Gugu-YARP 真实页面源码** 在 `1904×3040` (`119mm × 190mm`) 帧缓冲直接渲染生成。

| 首页（深色 OLED 无边框） | 首页（浅色丝瓷白） | AVB 护盾 · A17/358 · 防回滚 | 刷前防爆红警告 |
| :---: | :---: | :---: | :---: |
| ![Home Dark](screenshots/01_home_dark.png) | ![Home Light](screenshots/02_home_light.png) | ![AVB Guard](screenshots/03_avb_guard_dark.png) | ![Pre-Flash](screenshots/04_preflash_avb_warning.png) |

| GitHub 在线修补与签名 | Y700 序列号检测与自救 | 9008 线刷包转卡刷 / 直刷 | 本机分区卡刷包制作与预设 |
| :---: | :---: | :---: | :---: |
| ![GitHub Patch](screenshots/05_github_patch_dark.png) | ![SN Rescue](screenshots/06_sn_rescue_dark.png) | ![9008 EDL](screenshots/07_edl_9008_dark.png) | ![Pack Parts](screenshots/09_pack_parts_dark.png) |

| Root 模块救砖管理（浅色丝瓷白） | 关于 Gugu-YARP（作者 / 交流群 / YARP 原作者鸣谢） | SN 高危写入红感叹号 3 秒确认弹窗 | 电池健康度与双电芯熔断自检 |
| :---: | :---: | :---: | :---: |
| ![Modules](screenshots/08_modules_rescue_light.png) | ![About](screenshots/10_about_dark.png) | ![SN Confirm](screenshots/11_sn_confirm_modal.png) | ![Battery Fuse](screenshots/12_battery_fuse_dark.png) |

---

## 默认启用全生态通用 USB ADB 投屏与远程操控

**Gugu-YARP** 在 Recovery 底层完整构建了 **4 合 1 通用 ADB 投屏兼容栈**（默认开机就绪、全部仅绑定本机回环/抽象套接字、无连接零 CPU 占用），不仅自带零依赖客户端，更让 **`紫罗兰工具箱 3.7`、`LenovoPadTools`、官方 `scrcpy`、`QtScrcpy`、`搞机助手`、`秋之盒` 及标准 VNC 客户端** 直接在 Recovery 模式下开箱即用：

![GuguCast Universal USB ADB Screen Mirroring & Remote Control](screenshots/13_adb_cast_showcase.png)

| 投屏方式 | 适用电脑端软件 | 使用方法 |
| :--- | :--- | :--- |
| **原生 `scrcpy` v1/v2/v3 协议** (`/system/bin/app_process` + 纯 C++ H.264 `I_PCM`) | **紫罗兰工具箱 3.7**、**LenovoPadTools**、官方 **`scrcpy`**、**QtScrcpy**、**搞机助手**、**Escrcpy** | 插上 USB 数据线，在工具箱直接点击「投屏」或运行 `scrcpy` |
| **标准 VNC (RFB 3.8)** (`127.0.0.1:5900`) | RealVNC / TigerVNC / TightVNC / noVNC | `adb forward tcp:5900 tcp:5900` 后连接 `127.0.0.1:5900` |
| **标准 Android ADB 工具链** (`screencap` + `input` + `wm`) | 各类 ADB 截屏反控助手 / 自动化脚本 | `adb exec-out screencap -p > rec.png` / `adb shell input tap x y` / `adb shell wm size` |
| **原生 `GuguCast`** (`127.0.0.1:27183`) | 仓库自带零依赖单脚本客户端（Win/macOS/Linux） | `python tools/gugu_cast_pc.py` |

---

## 仓库目录结构

```text
Gugu-YARP/
├── tools/
│   ├── gugu_avb/          # 原生 C++17 AVB 2.0 校验、链式/非链式签名、A17/358 迁移与实验性 ARB 检测
│   ├── gugu_cast_tools/   # 原生 C++17 通用 ADB 投屏工具链（scrcpy app_process + H.264 I_PCM / screencap / input）
│   ├── gugu_edl/          # 原生 C++17 高通 9008 XML 解析、流式 Sparse 解码、ZIP64 转换与直刷引擎
│   ├── gugu_patcher/      # 原生 C++17 HTTPS + RFC 1035 UDP DNS + GitHub KSU/SukiSU/BakaSU/AK3/APatch 修补器
│   ├── gugu_sn/           # 原生 C++17 Y700 四代 devinfo + persist/.sn.bin 检测、SHA-256 备份与原地自救
│   ├── gugu_cast_pc.py    # 电脑端零依赖 USB ADB 实时投屏与远程操控客户端
│   └── lvgl_preview/      # 主机端真实 LVGL 9.6.0 无头 PNG 视觉验收渲染器
├── recovery/
│   ├── gui2_additions/    # 5 大原生功能页 + gugu_services 后端 + 双字重 HarmonyOS Sans SC + 矢量 SVG
│   └── apply_gugu_yarp_patches.py  # 幂等补丁脚本（大厂无边框主题 + 默认中文 + 9008 安装集成 + A16/17 解密）
├── device/lenovo/TB322FC/ # Y700 四代完整开源设备树（A16/17 多系统解密 + Peach v2 Wi-Fi + 崩溃日志抓取）
├── scripts/               # CI 构建、源码锁定、校验与打包脚本
├── docs/                  # AVB/A17/ARB 指南、9008 指南、A16/17 解密说明、SN 自救指南、离线验收报告
├── screenshots/           # 真实 LVGL 9.6 渲染预览图（8 张）
└── .github/workflows/     # GitHub Actions 全自动云端编译 `Gugu-YARP-TB322FC-recovery.img`
```

---

## 云端编译与本地构建

### GitHub Actions 一键编译（推荐）
进入 **Actions → Build Gugu-YARP TB322FC Recovery → Run workflow**，无需任何私有密钥或 Token，自动在 Ubuntu 24.04 Runner 上拉取锁定提交并产出带 AVB 签名的 `Gugu-YARP-TB322FC-recovery.img` 与校验报告。

### 本地同步编译
```bash
export YARP_SOURCE_DIR=/build/yarp
bash scripts/build-gugu-yarp.sh sync
bash scripts/build-gugu-yarp.sh patch
bash scripts/build-gugu-yarp.sh build
bash scripts/build-gugu-yarp.sh package
```

---

## 专题文档

- [免解 BL AVB 防爆红、A17/358 适配与实验性防回滚指南](docs/AVB_LOCKED_BL_GUIDE.md)
- [高通 9008 线刷包自动转卡刷 & 流式直刷指南](docs/EDL_9008_GUIDE.md)
- [Android 16 & Android 17 多系统 `/data` SPU 解密技术说明](docs/DECRYPT_A16_A17.md)
- [Y700 四代序列号检测、备份与原地自救说明](docs/SN_RESCUE_GUIDE.md)
- [离线编译与验证报告](docs/OFFLINE_VERIFICATION_REPORT.md)

---

## 致谢 (Credits)
- [TWRP-Test / YARP](https://github.com/TWRP-Test/android_bootable_recovery) — 上游现代 LVGL `gui2` Recovery 框架（原作者与核心维护者：**柒柒喵 `lingqiqi5211`**、**Col_or `color597`**、**ChinatsuHinata `YorokobiMaster`** 及 TWRP-Test 全体贡献者）
- [TeamWin Recovery Project (TWRP)](https://github.com/TeamWin/android_bootable_recovery)
- [LVGL](https://github.com/lvgl/lvgl) & HarmonyOS Sans SC
- [KernelSU](https://github.com/tiann/KernelSU) · [SukiSU-Nova](https://github.com/SukiSU-Nova/SukiSU-Nova) · [BakaSU](https://github.com/Baka-SU/BakaSU) · [KernelSU-Next](https://github.com/KernelSU-Next/KernelSU-Next) · [AnyKernel3](https://github.com/osm0sis/AnyKernel3) · [APatch](https://github.com/bmax121/APatch)
- [Eternal-Dash / DashRoot](https://github.com/Eternal-Dash/DashRoot) — Y700 免解 BL AVB 签名思路参考
