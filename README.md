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

- **Android 16 / 17 多系统解密**：完全对齐 V4.1 核心加密栈并根治 4 处偶发竞态（移除开机 Wi-Fi 模块加载抢占、完善 `macchiato -11` 温重启稳定等待、`fox_spu_check --hals` 先等 6 大 HAL 发布再起 `keystore2` 与双次稳定性复核、`vendor_dlkm` 兜底挂载及属性重试防合并），支持 ZUXOS / ColorOS 16 & 17 `/data` 解密并在失败时直显中文排查提示。
- **AVB 签名中心 (`gugu_avb`)**：双文件夹架构（「分区签名」+「实时状态」），支持 8 大分区（`boot / init_boot / vendor_boot / dtbo / recovery / vbmeta / vbmeta_system / vbmeta_vendor`）**多选分区统一同步至 1 份 `vbmeta`**，选中分区后**自动切换对应签名方式并灰显禁用不支持项**（链式 / 非链 / AOSP 标准 / 自定义混合链式+非链），每行提供「本地文件框 + 选择 + 勾选默认本机镜像」三段式操作条；「实时状态」内置真实 TB322FC 拓扑校验（精准拦截 `flags!=0`、`loc>3`、链式误降非链、错刷分区头），并配合 5 秒倒计时确认与自动备份回读。
- **9008 线刷包转卡刷 & 直刷 (`gugu_edl`)**：支持已解压目录与未解压 `.zip / .7z / .tar.gz` 压缩包，硬跳过 `GPT / devinfo / persist / userdata`，直刷默认防覆盖 Rec 并刷后校验卡槽；自动按 Y700 四代标准拓扑签名防爆红。
- **独立制作分区卡刷包**：一键制作 `boot`、`init_boot + vbmeta`、完整引导、独立 `recovery` 或自选分区卡刷包，打包前强制 AVB 体检并标红提醒异常。
- **Peach v2 Wi-Fi（系统免密只读同步）+ GitHub 6 步全检一键修补 (`gugu_patcher`)**：`/data` 解密后自动只读同步系统已保存的明文 Wi-Fi 免密直连（绝不写盘/不记录日志，加密项提示手输）；在线修补内置 **6 步端到端校验闭环**（① `magiskboot` 实拆 `boot` 获取真实内核 KMI 兼容 6.18/6.6 + 源头校验 → ② 体积与魔数校验 + `.ko` `vermagic` 匹配核验 → ③ 修补后 `ramdisk.cpio` / `kptools` 产物深检防空修补 → ④ 随分区自动锁定安全 AVB 签名模式与交叉验签 → ⑤ 逐字节 SHA-256 写入回读与失败自动回滚 → ⑥ 实盘 UFS 绿标终检）。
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

### AVB 签名中心（分区签名 / 实时状态）& 刷前防爆红拦截

<div align="center">
<table>
  <tr>
    <td align="center" width="33%">
      <img src="screenshots/03_avb_guard_dark.png" alt="AVB 签名中心 · 分区签名" width="260" /><br />
      <b>分区签名（多选共用 1 份 vbmeta）</b>
    </td>
    <td align="center" width="33%">
      <img src="screenshots/14_avb_live_dark.png" alt="AVB 签名中心 · 实时状态" width="260" /><br />
      <b>实时状态（7 分区真实拓扑体检）</b>
    </td>
    <td align="center" width="33%">
      <img src="screenshots/04_preflash_avb_warning.png" alt="刷前防爆红警告" width="260" /><br />
      <b>刷入确认页 · 自动拦截未签名镜像</b>
    </td>
  </tr>
</table>
</div>

- 双文件夹架构：「分区签名」支持 8 分区**多选共用 1 份 `vbmeta`**、随分区自动切换签名并禁用不支持模式（自定义 = 链式 + 非链同签）、逐分区「本地文件框 + 选择 + 勾选默认本机镜像」及错选防呆拦截，签完输出至 `/sdcard/Download/gugu/` 带日期目录并提供 **5 秒倒计时确认直刷**；「实时状态」完整核验本机 7 大关键分区与主 `vbmeta` 拓扑（`flags=0` / `loc 1~3` / 禁止链式误降非链）并支持一键安全修复。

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

### Wi-Fi 免密同步 · GitHub 6 步全检一键修补 & Root 模块救砖

<div align="center">
<table>
  <tr>
    <td align="center" width="33%">
      <img src="screenshots/15_wifi_saved_dark.png" alt="Wi-Fi 系统免密只读同步" width="260" /><br />
      <b>WLAN · 系统已保存 Wi-Fi 免密直连</b>
    </td>
    <td align="center" width="33%">
      <img src="screenshots/05_github_patch_dark.png" alt="GitHub 一键在线修补与签名" width="260" /><br />
      <b>GitHub 6 步全检修补（自动锁定 AVB）</b>
    </td>
    <td align="center" width="33%">
      <img src="screenshots/08_modules_rescue_light.png" alt="Root 模块救砖管理" width="260" /><br />
      <b>Root 模块管理（反卡米救砖）</b>
    </td>
  </tr>
</table>
</div>

- **WLAN 只读同步**：`/data` 解密后自动解析系统 `WifiConfigStore.xml` 明文热点实现免密直连（绝不写盘/不记录日志），Keystore 加密项正常提示手输。
- **GitHub 6 步全检修补**：按目标分区自动锁定链式/非链模式并灰显禁用不兼容项；真解压 `boot` 识别实测 KMI（兼容 6.18 / 6.6），依次校验资产大小、`.ko` `vermagic`、修补后 `ramdisk.cpio`/`kptools` 产物、AVB 交叉验签、SHA-256 写入回读（异常自动回滚）及实盘 UFS 绿标复核。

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
