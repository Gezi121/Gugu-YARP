<div align="center">

# Gugu-YARP

### 联想拯救者 Y700 四代 (`TB322FC`) 开源 Recovery

**Android 16 / 17 解密 · 免解 BL 防爆红签名 · 9008 转卡刷/直刷 · GitHub 在线修补 · 4 合 1 通用 ADB 投屏**

[![Device](https://img.shields.io/badge/Device-Lenovo%20Legion%20Y700%20Gen4%20(TB322FC)-1677FF?style=for-the-badge)](https://github.com/Gezi121/Gugu-YARP)
[![Base](https://img.shields.io/badge/Base-YARP%20twrp--16.0%20%7C%20LVGL%209.6-6366F1?style=for-the-badge)](https://github.com/TWRP-Test/android_bootable_recovery)
[![License](https://img.shields.io/badge/License-Apache--2.0-475569?style=for-the-badge)](https://www.apache.org/licenses/LICENSE-2.0)

**作者：Ge_zi** &nbsp;｜&nbsp; **咕咕交流群（QQ）：`811503622`** &nbsp;｜&nbsp; **默认简体中文**

</div>

> [!IMPORTANT]
> **本 REC 为公益开源免费，如付费购买请进行申诉退款差评！**

---

## 功能介绍

- **Android 16 / 17 多系统解密**：支持 ZUXOS / ColorOS 16 & 17 `/data` 自动解密，失败时在屏幕直接显示中文排查提示。
- **AVB 签名中心 (`gugu_avb`)**：双文件夹架构（「分区签名」+「实时状态」），支持 8 大分区（`boot / init_boot / vendor_boot / dtbo / recovery / vbmeta / vbmeta_system / vbmeta_vendor`）**多选分区统一同步至 1 份 `vbmeta`**，选中分区后**自动切换对应签名方式并灰显禁用不支持项**（链式 / 非链 / AOSP 标准 / 自定义混合链式+非链），每行提供「本地文件框 + 选择 + 勾选默认本机镜像」三段式操作条；内置 **6 层免解 BL 防爆红与错选镜像防呆拦截**（魔数/内核头/内嵌分区名校验 + 拓扑死锁 + 批量交叉验签 + 5 秒倒计时确认 + 自动备份回读）。
- **9008 线刷包转卡刷 & 直刷 (`gugu_edl`)**：支持已解压目录与未解压 `.zip / .7z / .tar.gz` 压缩包，硬跳过 `GPT / devinfo / persist / userdata`，直刷默认防覆盖 Rec 并刷后校验卡槽。
- **独立制作分区卡刷包**：一键制作 `boot`、`init_boot + vbmeta`、完整引导、独立 `recovery` 或自选分区卡刷包，打包前强制 AVB 体检并标红提醒异常。
- **Peach v2 Wi-Fi（系统免密同步）+ GitHub 一键修补 (`gugu_patcher`)**：内置 Recovery 无线网络，`/data` 解密后自动只读同步 Android 系统已保存的明文 Wi-Fi 实现免密直连（绝不写盘/不记录日志，系统加密项正常提示手输）；在线拉取 KernelSU / SukiSU-Nova / BakaSU / KernelSU-Next / AnyKernel3 / APatch，支持本机提取或自选本地 `.img` 修补并自动签名。
- **序列号自救 & 电池熔断自检**：支持 `devinfo / persist` 序列号体检、SHA-256 备份与原地自救（写入前强制备份到下载目录 + 红感叹号 3 秒确认 + 双清提示）；支持手动按需读取电池健康度与原厂双电芯熔断状态。
- **4 合 1 通用 USB ADB 投屏**：开机默认启用，开箱兼容 **紫罗兰工具箱 3.7 / LenovoPadTools / 官方 scrcpy / VNC / `screencap` / `input` / `wm`**，方便远程协助与大屏操控。

---

## 界面预览

### 首页（深色 / 浅色）

<div align="center">
<table>
  <tr>
    <td align="center" width="50%">
      <img src="screenshots/01_home_dark.png" alt="深色首页" width="380" /><br />
      <b>深色主题（默认）</b>
    </td>
    <td align="center" width="50%">
      <img src="screenshots/02_home_light.png" alt="浅色首页" width="380" /><br />
      <b>浅色主题</b>
    </td>
  </tr>
</table>
</div>

- 顶部展示公益免费防骗提示，实时显示当前槽位、引导校验、解密状态、Wi-Fi 与序列号；采用 8.8 英寸双列排版，底部独立放置「制作分区卡刷包」「关于」「电池信息检测」。

---

### AVB 签名中心 & 刷前防爆红拦截

<div align="center">
<table>
  <tr>
    <td align="center" width="50%">
      <img src="screenshots/03_avb_guard_dark.png" alt="AVB 签名中心" width="380" /><br />
      <b>AVB 签名中心 · 双文件夹（分区签名 / 实时状态）</b>
    </td>
    <td align="center" width="50%">
      <img src="screenshots/04_preflash_avb_warning.png" alt="刷前防爆红警告" width="380" /><br />
      <b>刷入确认页 · 自动拦截未签名镜像</b>
    </td>
  </tr>
</table>
</div>

- 双文件夹架构：「分区签名」支持 8 分区**多选共用 1 份 `vbmeta`**、随分区自动切换签名并禁用不支持模式（自定义 = 链式 + 非链同签）、逐分区「本地文件框 + 选择 + 勾选默认本机镜像」及错选防呆拦截，签完输出至 `/sdcard/Download/gugu/` 带日期目录并提供 **5 秒倒计时确认直刷**；「实时状态」实时体检本机全分区并内置硬性拓扑防爆红保护。

---

### 9008 线刷包转卡刷 / 直刷 & 制作分区卡刷包

<div align="center">
<table>
  <tr>
    <td align="center" width="50%">
      <img src="screenshots/07_edl_9008_dark.png" alt="9008 线刷包转卡刷与直刷" width="380" /><br />
      <b>9008 转卡刷 / 流式直刷（支持压缩包）</b>
    </td>
    <td align="center" width="50%">
      <img src="screenshots/09_pack_parts_dark.png" alt="独立制作分区卡刷包" width="380" /><br />
      <b>独立制作分区卡刷包（含 AVB 异常提醒）</b>
    </td>
  </tr>
</table>
</div>

- **9008 引擎**：直接选择目录、`rawprogram*.xml` 或未解压 `.zip / .7z / .tar.gz` 线刷包转 ZIP64 卡刷包或流式直刷，默认跳过原包 Rec 并刷后复核卡槽防覆盖。
- **分区打包**：4 大一键预设（含独立 `recovery` 包）+ 自选多分区，打包前执行 AVB 签名校验并屏蔽 `devinfo / persist` 等隐私分区。

---

### GitHub 一键修补签名 & Root 模块救砖

<div align="center">
<table>
  <tr>
    <td align="center" width="50%">
      <img src="screenshots/05_github_patch_dark.png" alt="GitHub 一键在线修补与签名" width="380" /><br />
      <b>GitHub 在线修补（本机提取 / 自选镜像）</b>
    </td>
    <td align="center" width="50%">
      <img src="screenshots/08_modules_rescue_light.png" alt="Root 模块救砖管理" width="380" /><br />
      <b>Root 模块管理（反卡米救砖）</b>
    </td>
  </tr>
</table>
</div>

- 连接 Wi-Fi 后拉取 KSU / SukiSU / BakaSU / KSU-Next / AK3 / APatch 最新版，支持本机分区提取或自选本地 `.img` 修补并自动 AVB 签名；模块页可一键禁用异常模块，高级页支持一键抓取崩溃与系统日志。

---

### Y700 序列号检测与原地自救

<div align="center">
<table>
  <tr>
    <td align="center" width="50%">
      <img src="screenshots/06_sn_rescue_dark.png" alt="Y700 序列号检测与自救" width="380" /><br />
      <b>序列号健康检测 · 备份 · 生成自救</b>
    </td>
    <td align="center" width="50%">
      <img src="screenshots/11_sn_confirm_modal.png" alt="SN 高危写入确认弹窗" width="380" /><br />
      <b>红感叹号 3 秒倒计时防误触弹窗</b>
    </td>
  </tr>
</table>
</div>

- 精准识别本机 `devinfo` 与 `persist` 状态，支持普通版 / 白金独角兽版与随机 / 自定义 `HA` 后 6 位；写入本机前自动备份至 `/sdcard/Download/Y700_SN_Backup/`，并提示序列号变动后必须双清。

---

### 电池信息与熔断检测 & 关于页面

<div align="center">
<table>
  <tr>
    <td align="center" width="50%">
      <img src="screenshots/12_battery_fuse_dark.png" alt="电池健康度与双电芯熔断自检" width="380" /><br />
      <b>按需读取 · 电池信息与原厂双电芯熔断自检</b>
    </td>
    <td align="center" width="50%">
      <img src="screenshots/10_about_dark.png" alt="关于 Gugu-YARP" width="380" /><br />
      <b>关于 Gugu-YARP · 作者 / 交流群 / 原作者鸣谢</b>
    </td>
  </tr>
</table>
</div>

- **电池检测**：绝不自动触碰电量计，手动点击后读取电池健康度、循环次数、温压与双电芯 MM8013 熔断状态（单次读取后内存缓存）。
- **关于页面**：展示作者 `Ge_zi`、咕咕交流群 `811503622` 与上游 YARP 原作者致谢。

---

### 默认启用 4 合 1 通用 USB ADB 投屏与远控

<div align="center">
  <img src="screenshots/13_adb_cast_showcase.png" alt="Gugu-YARP 4 合 1 通用 USB ADB 投屏" width="100%" />
</div>

- 内置原生 C++ `app_process`（`scrcpy` v1/v2/v3 + H.264 `I_PCM`）、标准 VNC (`:5900`)、`screencap / input / wm` 与 `tools/gugu_cast_pc.py`，插上 USB 即可直接用 **紫罗兰 3.7、LenovoPadTools、官方 scrcpy、QtScrcpy 或 VNC** 投屏并鼠标操控；所有端口仅绑定本机回环，无连接时零空闲 CPU 占用。

---

## 快速刷入与编译

```bash
# Fastboot 刷入双槽位（免解 BL 镜像已带 AOSP testkey_rsa4096 链式签名）
fastboot flash recovery_a Gugu-YARP-TB322FC-recovery.img
fastboot flash recovery_b Gugu-YARP-TB322FC-recovery.img
fastboot reboot recovery
```

```bash
# 本地源码编译 (Ubuntu 22.04 / 24.04 / WSL2)
export YARP_SOURCE_DIR=/build/yarp
bash scripts/build-gugu-yarp.sh sync
bash scripts/build-gugu-yarp.sh patch
bash scripts/build-gugu-yarp.sh build
bash scripts/build-gugu-yarp.sh package
```

详细文档：[免解 BL AVB 指南](docs/AVB_LOCKED_BL_GUIDE.md) · [9008 转换指南](docs/EDL_9008_GUIDE.md) · [A16/A17 解密说明](docs/DECRYPT_A16_A17.md) · [序列号自救指南](docs/SN_RESCUE_GUIDE.md) · [离线 ARM64 验收报告](docs/OFFLINE_VERIFICATION_REPORT.md)

---

## 开源致谢

- **作者**：**Ge_zi**（咕咕交流群 QQ：**`811503622`**）
- **上游框架**：[TWRP-Test / YARP](https://github.com/TWRP-Test/android_bootable_recovery)（感谢 **柒柒喵 `lingqiqi5211`**、**Col_or `color597`**、**ChinatsuHinata `YorokobiMaster`** 等原作者与贡献者）
- **开源生态**：TWRP · LVGL 9.6 · HarmonyOS Sans SC · KernelSU · SukiSU-Nova · BakaSU · KernelSU-Next · AnyKernel3 · APatch · scrcpy · DashRoot
