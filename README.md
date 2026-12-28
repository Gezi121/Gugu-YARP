<div align="center">

# Gugu-YARP

### 为联想拯救者 Y700 四代 (`TB322FC`) 打造的旗舰级开源 Recovery

**大厂无边框视觉 · Android 16 / 17 多系统解密 · 免解 BL 防爆红护盾 · 9008 转卡刷/直刷 · 4 合 1 通用 ADB 投屏远控**

[![Device](https://img.shields.io/badge/Device-Lenovo%20Legion%20Y700%20Gen4%20(TB322FC)-1677FF?style=for-the-badge)](https://github.com/Gezi121/Gugu-YARP)
[![Base](https://img.shields.io/badge/Base-YARP%20twrp--16.0%20%7C%20LVGL%209.6-6366F1?style=for-the-badge)](https://github.com/TWRP-Test/android_bootable_recovery)
[![Decrypt](https://img.shields.io/badge/Decrypt-Android%2016%20%26%2017%20SPU-00B578?style=for-the-badge)](docs/DECRYPT_A16_A17.md)
[![Cast](https://img.shields.io/badge/ADB%20Cast-scrcpy%20%7C%20VNC%20%7C%20screencap-0EA5E9?style=for-the-badge)](#-默认启用全生态通用-4-合-1-usb-adb-投屏与远程协助)
[![License](https://img.shields.io/badge/License-Apache--2.0-475569?style=for-the-badge)](https://www.apache.org/licenses/LICENSE-2.0)

**作者：Ge_zi** &nbsp;｜&nbsp; **咕咕交流群（QQ）：`811503622`** &nbsp;｜&nbsp; **默认语言：简体中文（内置简/繁/英/俄 4 语言）**

[核心亮点](#-为什么选择-gugu-yarp) · [全界面与功能图鉴](#-全界面与功能深度图鉴) · [通用 ADB 远程投屏](#-默认启用全生态通用-4-合-1-usb-adb-投屏与远程协助) · [底层技术逻辑](#-底层技术架构与安全逻辑) · [离线编译与验收](#-arm64-实机镜像编译与-5-阶段离线验收) · [刷入与构建](#-快速上手刷入与编译) · [致谢](#-开源致谢-credits)

</div>

> [!IMPORTANT]
> **公益开源免费声明**：**本 REC 为公益开源免费，如付费购买请进行申诉退款差评！**  
> 本项目全部源代码、设备树、原生 C++ 工具链及构建脚本均以 Apache-2.0 协议在 [Gezi121/Gugu-YARP](https://github.com/Gezi121/Gugu-YARP) 公开透明维护。

<div align="center">
<table>
  <tr>
    <td align="center" width="50%">
      <img src="screenshots/01_home_dark.png" alt="Gugu-YARP 深色 OLED 无边框首页" width="380" /><br />
      <b>深色 · OLED 无边框钛黑（默认）</b><br />
      <sub>HarmonyOS Sans SC Bold + Medium 双字重 · 8.8 英寸平板专属排版</sub>
    </td>
    <td align="center" width="50%">
      <img src="screenshots/02_home_light.png" alt="Gugu-YARP 浅色丝瓷白首页" width="380" /><br />
      <b>浅色 · 丝瓷白柔和浮层</b><br />
      <sub>对标 ColorOS 15 / iPadOS 18 视觉层级 · 无廉价线框堆叠</sub>
    </td>
  </tr>
</table>
</div>

---

## ✨ 为什么选择 Gugu-YARP？

传统第三方 Recovery 在 **拯救者 Y700 四代（`TB322FC` / SM8750P）** 上长期面临“免解 BL 容易爆红变砖、跨 A16/A17 解密失败、9008 线刷包必须找电脑、电池熔断盲测风险、远程协助黑屏无法投屏”等痛点。**Gugu-YARP** 基于现代 LVGL 9.6 (`YARP twrp-16.0`) 重构全套交互与底层工具链，一站式解决全部痛点：

| 维度 | 传统 Recovery 痛点 | Gugu-YARP 2.0.0 旗舰方案 |
| :--- | :--- | :--- |
| **视觉与交互** | 2009 年老字体、满屏灰框按钮、英文默认界面 | **ColorOS 15 / iPadOS 18 无边框语言** + **HarmonyOS Sans SC `Bold`/`Medium` 双字重** + 8.8" (`1904×3040`) 专属 Bento 构图 + 默认简体中文 |
| **A16 / A17 `/data` 解密** | 换系统（ZUXOS ↔ ColorOS）或升 A17 后 KeyMint 报 `KEY_REQUIRES_UPGRADE` / SPU 抢锁卡死 | 顺序化 `fox_spu_bringup.sh` + `dma_heap` 权限修正 + 通用未来 SPL (`99.87.36 / 2099-12-31`) + `ext4/erofs` 双兼容 + 中文解密失败排查指引 |
| **免解 BL 防爆红** | 刷完内核/Root 忘记签名重启直接红字变砖；ZUX A17 / A16-358 新版 ABL 签名不兼容 | 原生 C++ **`gugu_avb`** 三重闸门：刷前校验拦截 + 链式/非链式一键签名 + A17/358 ABL 检测与 `vbmeta_system → vbmeta` 自动迁移 + 实验性防回滚分析 |
| **9008 线刷包支持** | 9008 线刷包只能插电脑用 QFIL/刷机工具，且容易误刷覆盖 Recovery 或格丢序列号 | 原生 C++ **`gugu_edl`** 支持**一键转 ZIP64 卡刷包**与**免转换流式直刷**，硬锁定跳过 `GPT/devinfo/persist/userdata`，内置 **Rec 双向防覆盖校验** |
| **分区卡刷包打包** | 手工 `dd` 提取镜像再打包繁琐且容易漏签、误带 `devinfo` 泄露本机序列号 | 独立 **「制作分区卡刷包」** 工作台：4 大一键预设（含独立 `recovery` 链式包）+ 永久屏蔽敏感分区 + 打包前强制 AVB 体检与异常标红提醒 |
| **联网与 Root 修补** | Recovery 无 Wi-Fi、每次更新 KernelSU/SukiSU 必须回系统或借电脑提取重签 | 完整移植高通 **Peach v2 Wi-Fi** + 原生 **`gugu_patcher`**，直接拉取 6 大 GitHub 仓库最新 Release，支持 **本机提取 / 自选本地 `.img`** 一键修补签名 |
| **序列号与电池自检** | 误格 `devinfo/persist` 丢码无救；盲读电池节点易触发联想原厂 MM8013 熔断 | 原生 **`gugu_sn`**（写入前强制备份到下载目录 + 红感叹号 3 秒确认弹窗 + 双清提醒）+ 严格按需手动触发的 **双电芯熔断自检**（零自动读取） |
| **远程协助与投屏** | Recovery 下没有 `SurfaceFlinger`/`ART`，`scrcpy`/紫罗兰/联想工具箱全部失效 | 默认启用 **4 合 1 通用 USB ADB 投屏栈**：原生 C++ `app_process` + H.264 `I_PCM` 编码器，让 **紫罗兰 3.7 / LenovoPadTools / 官方 scrcpy / VNC / screencap** 开箱即用 |

---

## 📱 全界面与功能深度图鉴

> 以下全部 13 张图片均由 [`tools/lvgl_preview`](tools/lvgl_preview) 链接真实上游 **LVGL 9.6.0 (`liblvgl_twrp`) + HarmonyOS Sans SC 双字重 + Gugu-YARP 真实页面源码**，在 `1904×3040` (`119mm × 190mm`) 帧缓冲直接渲染生成。

---

### 1. 旗舰仪表盘首页（深色 OLED / 浅色丝瓷白）

- **顶部公益防骗声明栏**：醒目展示绿色 `[公益免费]` 徽章与 **「本REC为公益开源免费 · 如付费购买请进行 `申诉退款差评`」**（Recovery 界面深浅主题下均采用高对比度鲜红加粗高亮，拒绝任何倒卖引流）。
- **大厂「关于本机」式无边框设备遥测卡**：实时呈现当前设备（`拯救者 Y700 四代 · TB322FC · SM8750P · Android 16 / 17`）、当前活跃槽位（`槽位 A / B`）以及 **引导校验（AVB）、用户数据（解密状态）、无线网络（Wi-Fi SSID）、序列号（SN 健康度）** 四项核心体征。
- **2×2 核心高频 Bento 网格**：直达 **安装刷入**、**AVB 签名护盾**、**9008 转卡刷**、**GitHub 修补** 四大核心工作流。
- **宽松双列功能清单 + 独立专属行**：合理留白排布 **序列号自救、恢复、Wi-Fi、挂载、清除、高级、备份、设置**；下方独立成行放置 **「制作分区卡刷包」**；最底部独立双列并排 **「关于 Gugu-YARP」** 与 **「电池信息检测」**。
- **悬浮四键胶囊底栏**：左侧独立圆角返回键，右侧胶囊集成 **首页 / 终端 / 关于 / 电源**；顶部下拉快捷面板支持 **Wi-Fi / 截屏 / 熄屏 / WebM 录屏**。

---

### 2. 免解 BL AVB 防爆红护盾 · A17/358 适配 · 防回滚分析（`gugu_avb`）

<div align="center">
<table>
  <tr>
    <td align="center" width="50%">
      <img src="screenshots/03_avb_guard_dark.png" alt="AVB 签名护盾、A17/358 迁移与防回滚分析" width="380" /><br />
      <b>AVB 签名护盾主工作台</b>
    </td>
    <td align="center" width="50%">
      <img src="screenshots/04_preflash_avb_warning.png" alt="刷入前防爆红警告拦截" width="380" /><br />
      <b>刷入确认页 · 实时 AVB 防爆红拦截卡</b>
    </td>
  </tr>
</table>
</div>

- **三道防爆红安全闸门**：
  1. **刷前自动校验（Pre-Flash Guard）**：在「安装刷入」选中 `boot` / `init_boot` / `vendor_boot` / `dtbo` / `recovery` / `vbmeta*` 时自动触发 `gugu_avb` 校验；若发现未签名、公钥不匹配或与当前 `vbmeta` 哈希冲突，立即在确认页弹出**高亮防爆红警示卡**并默认提供「刷入前自动签名」与「链式 / 非链式」模式开关。
  2. **双模式 AVB 2.0 原生签名**：
     - **非链式模式（Non-Chained，免解 BL 首选）**：以 `AOSP testkey_rsa4096` 为目标镜像计算内联哈希描述符，同步更新当前槽位 `vbmeta` 与 `vbmeta_system`，完美适配 Y700 四代免解 BL 校验链；
     - **链式模式（Chained Partition）**：直接为分区追加独立 RSA-4096 AVB Footer（如 `recovery` 独立链式槽位 `loc=1`），不改动根 `vbmeta`。
  3. **重启前槽位体检**：点击重启系统前自动扫描当前活跃槽位所有关键引导分区，发现潜在爆红风险即弹出二次阻断提示。
- **ZUX A17 / A16-358 专属 ABL 检测与描述符迁移**：
  - 自动读取当前槽位 `abl` 并比对已知兼容免解版 `abl` 的 SHA-256（`f663a333ab1636cd...`），精准识别 ZUXOS A17 / A16-358 新版 ABL 导致的 AOSP 签名失效问题；
  - 内置 **`migrate-a17`** 逻辑：一键将 `init_boot` 哈希描述符从 `vbmeta_system` 剥离并安全迁入根 `vbmeta`，配套替换旧版兼容 `abl` 后彻底消除爆红。
- **防回滚值分析与对齐重签（实验性）**：
  - 实时解析当前槽位 `vbmeta` / `vbmeta_system` / `boot` / `recovery` / `init_boot` / `vendor_boot` / `dtbo` 全部 `rollback_index` 并自动换算安全补丁时间戳；
  - 提供实验性 `--rollback-index` 对齐重签能力，同时在界面明确区分**不可逆硬件 QFPROM 熔断位**与**软件 AVB 回滚索引**，杜绝误导。

---

### 3. 高通 9008 线刷包转卡刷 & 流式直刷（`gugu_edl`）

<div align="center">
<table>
  <tr>
    <td align="center" width="50%">
      <img src="screenshots/07_edl_9008_dark.png" alt="9008 线刷包转卡刷与直刷" width="380" /><br />
      <b>纯 9008 线刷包转换与流式直刷页</b>
    </td>
    <td align="center" width="50%">
      <img src="screenshots/09_pack_parts_dark.png" alt="独立制作分区卡刷包工作台" width="380" /><br />
      <b>独立「制作分区卡刷包」工作台</b>
    </td>
  </tr>
</table>
</div>

- **三入口智能发现 9008 线刷包**：自动扫描内置存储与 OTG U 盘、支持页内 **「自选 9008 目录 / `rawprogram*.xml`」**，并在首页 **「安装刷入」** 文件浏览器中直接识别 `rawprogram*.xml` 一键跳转。
- **双引擎刷写方案**：
  - **转为标准卡刷包（ZIP64 STORE 无压缩）**：突破传统 ZIP 4 GiB 单文件上限，全速流式打包超大 `super.img` 与全套 `update-binary` 刷写脚本；
  - **免转换流式直刷**：内置 **Android Sparse (`0xED26FF3A`) 原生 C++ 流式解码器**，无需先解压/转包，零额外磁盘占用直接写入目标块设备并联动 `gugu_avb` 签名。
- **精妙的 Recovery 双向保护策略（防误覆盖丢 Rec）**：
  - **制作 9008 转卡刷包时**：提供 **「将包内 recovery 替换为本机 Gugu-YARP」** 选项（**默认不勾选**，保留原包纯净性，按需开启）；
  - **9008 直接刷入本机时（反向防呆）**：**默认勾选「不刷入包内 rec 并刷后检测卡槽防覆盖」**——刷前自动记录当前 Gugu-YARP 的 SHA-256 与镜像快照，刷写时跳过 9008 包内原厂 `recovery`，刷完立即复核卡槽哈希，若检测到被改写则自动无感回滚恢复；另提供可选 **「直刷双保险：刷入完成后自动再重刷一遍 Gugu-YARP」**。
- **硬件级安全红线**：引擎永久硬编码跳过 `PrimaryGPT` / `BackupGPT` / `devinfo` / `persist` / `spunvm` / `userdata`，默认跳过高危底层固件分区，彻底杜绝线刷丢码与误触发硬件防回滚。

---

### 4. 独立「制作分区卡刷包」工作台

- 从 9008 页面完全解耦独立呈现，一键为本机分区制作标准可刷入卡刷 ZIP：
  - **4 大一键快捷预设**：
    1. **一键制作 `boot` 内核卡刷包**
    2. **一键制作 `init_boot + vbmeta` 卡刷包**
    3. **一键制作完整引导包**（`boot` + `init_boot` + `vendor_boot` + `dtbo` + `vbmeta` 5 分区）
    4. **一键制作 `recovery` 卡刷包**（独立链式分区，**不捆绑 `vbmeta`**）
  - **自定义多选标签芯片**：自由勾选 `boot` / `init_boot` / `vendor_boot` / `dtbo` / `recovery` / `vbmeta` / `vbmeta_system` / `odm` / `system_ext`，并永久硬屏蔽 `devinfo` / `persist` / `spunvm` / `userdata` 防止打包泄露隐私序列号。
  - **打包前强制 AVB 体检**：逐个核查所选分区签名状态；若检测到签名异常，弹出醒目红字 **`[签名异常提醒]`** 告知具体分区原因，并支持勾选「异常时自动重签修复」再打包。

---

### 5. Peach v2 Wi-Fi + GitHub 一键在线修补与签名（`gugu_patcher`）

<div align="center">
<table>
  <tr>
    <td align="center" width="50%">
      <img src="screenshots/05_github_patch_dark.png" alt="GitHub 一键在线修补与签名" width="380" /><br />
      <b>GitHub 一键在线修补 · 本机提取 / 自选镜像</b>
    </td>
    <td align="center" width="50%">
      <img src="screenshots/08_modules_rescue_light.png" alt="Root 模块救砖管理（浅色）" width="380" /><br />
      <b>Root 模块救砖管理（`/data/adb/modules`）</b>
    </td>
  </tr>
</table>
</div>

- **Recovery 完整 Wi-Fi 无线链路**：完整适配拯救者 Y700 四代高通 **`qca_cld3_peach_v2`** 芯片驱动、`qrtr-ns` + `cnss-daemon` + `wpa_supplicant` + `dhcpcd` 守护栈，以及独立 **RFC 1035 UDP DNS 解析器**（解决静态 Recovery 下 bionic DNS 失效问题）与国内友好的连通性检测。
- **6 大主流 Root / 内核仓库直连拉取**：内置 **KernelSU**、**SukiSU-Nova**、**BakaSU**、**KernelSU-Next**、**AnyKernel3**、**APatch** 最新 Release API 解析，支持 **GitHub 直连 / `gh-proxy.org` / `ghfast.top`** 一键切换。
- **双镜像源自由切换**：
  - **本机当前分区提取（默认）**：自动提取当前槽位 `boot` / `init_boot` → 本地备份原镜像 → 应用修补 → `gugu_avb` 自动签名 → 安全刷回；
  - **自选本地镜像 (`.img`)**：呼出原生文件浏览器挑选存储/U 盘中任意 `.img` → 自动修补并完成 AVB 签名 → 导出至 `/sdcard/Gugu-YARP/patched/`，**绝不覆盖本机当前槽位**。
- **Root 模块救砖 & 开发者崩溃日志抓取**：
  - **模块救砖页**：直接扫描 `/data/adb/modules`，一键写入 `disable` 标志禁用导致卡米的异常模块；
  - **开发者日志抓取（`gugu_grab_logs.sh`）**：Recovery 开机早期自动抢救易失性 `/sys/fs/pstore/*`（`ramoops` 死机/Kernel Panic 现场），高级页一键打包 `pstore` + `last_kmsg` + `dmesg` + `logcat` + `fox_spu.log` + `tombstones` + `AVB/ARB 诊断` 至 `/sdcard/Gugu-YARP/logs/GuguLog_*.tar.gz`。

---

### 6. Y700 序列号检测、备份与原地自救（`gugu_sn`）

<div align="center">
<table>
  <tr>
    <td align="center" width="50%">
      <img src="screenshots/06_sn_rescue_dark.png" alt="Y700 序列号检测与自救" width="380" /><br />
      <b>Y700 序列号检测 · 备份 · 生成自救页</b>
    </td>
    <td align="center" width="50%">
      <img src="screenshots/11_sn_confirm_modal.png" alt="SN 高危写入红感叹号 3 秒确认弹窗" width="380" /><br />
      <b>高危写入防误触 · 红感叹号 3 秒倒计时弹窗</b>
    </td>
  </tr>
</table>
</div>

- **精准健康体检与双区同步**：实时读取并比对本机 `devinfo` 与 `/mnt/vendor/persist/.sn.bin` 序列号（GSN / PSN / SKU / 版本），一眼识别格丢、损坏或双区不一致状态。
- **完整版本与 SN 自定义**：支持 **普通版 / 白金独角兽版** 切换，支持 **随机生成** 或 **自定义输入 `HA` 后 6 位**（仅导出镜像或直接写入本机），原地补丁写入绝不破坏 BL 标志位与 SPU/Wi-Fi 校准区。
- **三重防呆安全保障**：
  1. 点击 **「一键自救写入本机」** 时强制弹出 **红感叹号 (`!`) 高危确认弹窗**，确定按钮默认锁定 **3 秒倒计时（`3s → 2s → 1s → 确定写入`）** 防止误触；
  2. 确认写入前**默认自动备份当前原机序列号**（含 SHA-256 校验清单）至 **`/sdcard/Download/Y700_SN_Backup/`** 与 `/sdcard/Gugu-YARP/sn_backup/`；
  3. 页面、弹窗与完成回调三处醒目提醒：**「序列号 (SN) 发生变动后必须执行双清（清除 Cache + 格式化 Data）」**。

---

### 7. 电池信息检测与原厂双电芯熔断自检 & 关于页

<div align="center">
<table>
  <tr>
    <td align="center" width="50%">
      <img src="screenshots/12_battery_fuse_dark.png" alt="电池健康度与双电芯熔断自检" width="380" /><br />
      <b>按需手动触发 · 电池健康度与双电芯熔断自检</b>
    </td>
    <td align="center" width="50%">
      <img src="screenshots/10_about_dark.png" alt="关于 Gugu-YARP（作者、交流群与 YARP 原作者鸣谢）" width="380" /><br />
      <b>关于 Gugu-YARP · 作者 / 交流群 / 原作者鸣谢</b>
    </td>
  </tr>
</table>
</div>

- **电池信息与双电芯 MM8013 (`0xF2`) 熔断自检（参考咕咕控制台 `BatteryFuseCheckUi`）**：
  - **严格零自动读取**：开机与进入页面时**绝对不主动触碰任何电量计节点**，避免高频触发原厂 ADSP 的 MM8013 `0xF2` Unseal/Seal 流程；页面醒目展示底层风险警示与实时的插电提醒（检测 `usb_online`）。
  - **手动按需一次性读取 + 内存缓存**：点击读取按钮后，以 **300ms 串行间隔** 采集 `/sys/class/power_supply/battery/*`（估算健康度 SOH、满电/设计容量、循环次数、温度、电压、电流）及 `/sys/class/qcom-battery/{fg1_voltage,fg2_voltage,battery1_manufacturer,battery2_manufacturer,fg1_produce_date,fg2_produce_date}`；成功后单次开机内存缓存（失败触发 30 秒冷却）。
  - **精准还原联想原厂熔断判定逻辑**：完整对齐联想 ADSP (`0x6004c460` / `0x6004c790`) 与 ZUXOS AP 判定规则——逐项核验**生产日期合法性、双电芯生产跨度（≤365/366 天）、电芯厂商一致性（`STATE=2`）、双电芯静态电压（≥3000mV）**并直观给出当前是否熔断结论。
- **关于页面**：顶部居中呈现 **作者 `Ge_zi`**（像素鸽子头像）与 **咕咕交流群 `811503622`**（“挡道，纯哈气”群头像）、标红防骗声明，以及底部完整的 **上游 YARP 原作者（柒柒喵、Col_or、ChinatsuHinata 等）与开源社区鸣谢**。

---

## 🖥️ 默认启用全生态通用 4 合 1 USB ADB 投屏与远程协助

**这是 Gugu-YARP 最具实用价值的特色之一**：无论是**碎屏救砖**、**刷机小白找群友/大神远程协助（向日葵 / ToDesk）**，还是**开发者在电脑大屏上用键鼠顺滑操控 Recovery**，只要平板进入 Gugu-YARP 并插上 USB 数据线，无需在平板上做任何设置，**全生态主流电脑端投屏工具开箱即用**！

<div align="center">
  <img src="screenshots/13_adb_cast_showcase.png" alt="Gugu-YARP 全生态通用 4 合 1 USB ADB 投屏与远程操控" width="100%" />
</div>

### 为什么别人做不到的 `scrcpy` 在 Gugu-YARP Recovery 里能直接用？

普通 Recovery 精简掉了 Android 的 `ART (Java 虚拟机)`、`SurfaceFlinger` 和 `MediaCodec`，因此电脑端工具箱（**紫罗兰 3.7**、**LenovoPadTools**、**官方 `scrcpy`**、**QtScrcpy**、**搞机助手**）推送 `scrcpy-server.jar` 并调用 `app_process` 时必然报错退出。

**Gugu-YARP** 在底层自研了 **4 合 1 零空闲开销通用投屏架构**：

```mermaid
flowchart LR
    FB["LVGL 9.6 帧缓冲 libgui2 (1904x3040)"]
    HUB["gugu_adb_cast 中心服务 (无连接零 CPU 占用)"]
    INP["LVGL 原生触控/按键输入队列"]

    P1["/system/bin/app_process (scrcpy v1/v2/v3 + 纯 C++ H.264 I_PCM)"]
    P2["RFC 6143 VNC 服务 (127.0.0.1:5900 / RFB 3.8)"]
    P3["/system/bin/screencap + input + wm"]
    P4["GuguCast 二进制压缩流 (127.0.0.1:27183)"]

    C1["紫罗兰 3.7 / LenovoPadTools / 官方 scrcpy / QtScrcpy / 搞机助手"]
    C2["RealVNC / TigerVNC / TightVNC / noVNC"]
    C3["各类 ADB 截屏反控助手 / 自动化脚本"]
    C4["仓库自带零依赖客户端 (tools/gugu_cast_pc.py)"]

    FB --> HUB
    HUB --> P1
    HUB --> P2
    HUB --> P3
    HUB --> P4
    P1 <-->|"USB ADB 抽象域套接字"| C1
    P2 <-->|"adb forward 5900"| C2
    P3 <-->|"adb exec-out / shell"| C3
    P4 <-->|"adb forward 27183"| C4
    P1 -->|"触控 / 滚轮 / 按键"| INP
    P2 -->|"指针 / 快捷键"| INP
    P3 -->|"tap / swipe / keyevent"| INP
    P4 -->|"远控触控 / 底部三键"| INP
```

### 四种投屏方式一览（按需任选）

| 投屏方式 | 适配电脑端软件 | 使用方法 | 特点与亮点 |
| :--- | :--- | :--- | :--- |
| **① 原生 `scrcpy` v1/v2/v3** | **紫罗兰工具箱 3.7**、**LenovoPadTools**、官方 **`scrcpy`**、**QtScrcpy**、**搞机助手**、**Escrcpy** | 插上 USB 数据线，在软件里直接点击「投屏」或执行 `scrcpy` | 零 Java/ART 依赖；纯 C++ **H.264 Baseline `I_PCM`**（BT.601 标准色域无损画面）；自动准备 `/data/local/tmp`（未解密锁屏页也能投）；优雅禁用音频流（`0x00000000`）；支持鼠标点击/拖动/滚轮翻页/右键返回 |
| **② 标准 VNC (RFB 3.8)** | RealVNC / TigerVNC / TightVNC / UltraVNC / noVNC | `adb forward tcp:5900 tcp:5900` 后连接 `127.0.0.1:5900` | 通用跨平台标准协议，支持 Win / macOS / Linux / 网页 noVNC 直连与指针/快捷键操控 |
| **③ 标准 Android ADB 工具链** | 任意依赖 `screencap` / `input` / `wm` 的工具箱与脚本 | `adb exec-out screencap -p > rec.png`<br/>`adb shell input tap 952 1520`<br/>`adb shell wm size` | 完整补齐 Recovery 缺失的 `screencap`（真实 PNG & AOSP Raw v2）、`input`（`tap/swipe/motionevent/keyevent`）与 `wm`（`size`/`density`） |
| **④ 原生 `GuguCast`** | 仓库自带单脚本客户端 [`tools/gugu_cast_pc.py`](tools/gugu_cast_pc.py) | `python tools/gugu_cast_pc.py` | 仅需 Python 标准库（`tkinter`/`zlib`/`socket`），免装任何第三方依赖，自带底部「返回 / 首页 / 电源」远控按键 |

> [!TIP]
> **隐私与安全保证**：全部投屏与控制监听端口均严格绑定在 **本机回环 `127.0.0.1` 或 Linux 抽象域套接字**，**绝不在 Wi-Fi / 局域网 / 公网暴露任何监听端口**，仅能通过物理 USB 数据线经由 `adb` 访问；无电脑连接时自动零帧率静默，**0% 空闲 CPU 占用**。

---

## ⚙️ 底层技术架构与安全逻辑

### 1. Android 16 & Android 17 多系统 `/data` 全自动解密链路

全面兼容 **ZUXOS A16 / ZUXOS 2.5 A17 / ColorOS 16 / ColorOS 17**，彻底解决跨 ROM 解密卡死与 `KEY_REQUIRES_UPGRADE`：

```mermaid
flowchart TD
    A["on early-init / on fs 极早阶段"] --> B["提前挂载 /firmware /persist /spunvm 并修正 dma_heap 为 0660"]
    B --> C["twrp.cpp 等待 /dev/dri/card0 与 panel0-backlight 就绪"]
    C --> D["fox_spu_bringup.sh 顺序拉起 sec_nvm -> spdaemon -> KeyMint/Gatekeeper/Weaver SPU"]
    D --> E["system/vold/Weaver1.cpp 80 次自动重试等待 Weaver AIDL 就绪"]
    E --> F["通用未来 SPL 覆盖 (99.87.36 / 2099-12-31) 挂载解密 ext4 / erofs"]
    F -->|成功| G["进入已解密状态 · 解锁模块管理 / 备份 / 内置存储"]
    F -->|失败| H["屏幕直显中文解密失败排查指引卡片与 /tmp/fox_spu.log 诊断"]
```

### 2. 免解 BL 三重防爆红闭环

```mermaid
flowchart LR
    U["用户刷入 ZIP / IMG / 9008 / GitHub 修补"] --> G1["闸门 1：刷前 preflight_image 校验目标分区签名与 ABL 布局"]
    G1 -->|安全| F["安全写入目标分区"]
    G1 -->|异常| W["高亮防爆红警告卡 · 一键 AOSP testkey 重签与 A17/358 迁移"]
    W --> S["gugu_avb 链式 / 非链式签名与 vbmeta 同步"]
    S --> F
    F --> G2["闸门 2：9008 直刷 Rec 卡槽 SHA-256 防覆盖校验"]
    G2 --> G3["闸门 3：重启系统前全槽位防爆红体检"]
```

---

## ✅ ARM64 实机镜像编译与 5 阶段离线验收

本镜像已完成真实 **AArch64 (`twrp_TB322FC-bp2a-eng`)** 全量编译并通过 5 阶段离线终验（详细完整日志见 [docs/OFFLINE_VERIFICATION_REPORT.md](docs/OFFLINE_VERIFICATION_REPORT.md)）：

| 验证阶段 | 核心内容 | 实测结果 |
| :--- | :--- | :---: |
| **1. Google 官方 `avbtool.py` 验签** | `SHA256_RSA4096` (`key=2597c218`) + `99.87.36 / 2099-12-31` + `55,930,880 B` 镜像哈希核验 | **100% PASS** |
| **2. Boot v4 & LZ4 Ramdisk 解包** | `104,857,600 B` (精确 `100.00 MiB`)，`53.33 MiB` LZ4 解压出 `959` 个文件，27 项核心组件全在位 | **100% PASS** |
| **3. AArch64 ELF `.so` 依赖全检** | `readelf -d` 扫描 `recovery`、`libgui2.so`、8 大原生工具及全部 SPU/Wi-Fi HAL 共 `184` 条依赖 | **0 缺失 PASS** |
| **4. `qemu-aarch64-static` 真机指令实跑** | 实编 ARM64 `gugu_avb` 对照原厂 `TB322FC vbmeta.img` 与实编 `recovery.img` 通过链式验签 **`CHAINED OK (loc=1, key=2597c218)`**；`gugu_edl` / `gugu_sn` / `gugu_patcher` / `app_process` / `screencap` / `wm` 全部真机指令集实跑通过 | **100% PASS** |
| **5. 4 合 1 通用投屏 + LVGL 视觉验收** | `scrcpy v2.4 / v3.1` H.264 `I_PCM` 经真实 FFmpeg 零报错解码还原原色；VNC / `screencap` / `input` / `wm` 6/6 全通；13 张实机分辨率截图逐张核验 | **100% PASS** |

- **当前验证构建 SHA-256**：`11e37c1b4370940e37df390b283f68dc0853bff0340b6c4705a832319f71dd8c`

---

## 🚀 快速上手：刷入与编译

### 刷入方法（已解锁或免解 BL 通用）

> [!WARNING]
> **免解 BL 机型必读**：Gugu-YARP 镜像已自带标准 `AOSP testkey_rsa4096` 链式签名（兼容原厂 `vbmeta` `loc=1` 链式槽位）。若设备处于 **ZUXOS A17 或 A16-358 新版 ABL**，请先阅读 [免解 BL AVB 与 A17/358 适配指南](docs/AVB_LOCKED_BL_GUIDE.md)。

```bash
# 1. 校验下载或编译产出的镜像 SHA-256
sha256sum Gugu-YARP-TB322FC-recovery.img

# 2. 进入 Fastboot 模式刷入双槽位 recovery 分区并重启进入 Gugu-YARP
fastboot flash recovery_a Gugu-YARP-TB322FC-recovery.img
fastboot flash recovery_b Gugu-YARP-TB322FC-recovery.img
fastboot reboot recovery
```

### 本地从源码同步编译（Ubuntu 22.04 / 24.04 / WSL2）

```bash
export YARP_SOURCE_DIR=/build/yarp
bash scripts/build-gugu-yarp.sh sync      # 拉取 sources.json 锁定的上游提交并自动安装 TB322FC 设备树
bash scripts/build-gugu-yarp.sh patch     # 幂等注入全部 Gugu-YARP 补丁并校验 4 语词典
bash scripts/build-gugu-yarp.sh build     # 编译 twrp_TB322FC-bp2a-eng recoveryimage
bash scripts/build-gugu-yarp.sh package   # 校验 Boot v4 / AVB / 字体 / 工具链并输出至 dist/
```

> 仓库同步提供完整 GitHub Actions 云端自动化编译模板：[`scripts/github-actions-build-gugu-yarp.yml`](scripts/github-actions-build-gugu-yarp.yml)（Fork 后复制到 `.github/workflows/` 即可一键云编译，无需任何私有密钥）。

---

## 📂 仓库目录结构

```text
Gugu-YARP/
├── device/lenovo/TB322FC/       # 联想拯救者 Y700 四代完整开源设备树（A16/A17 解密 + Peach v2 Wi-Fi + 崩溃日志 + wm）
├── recovery/
│   ├── gui2_additions/          # 8 大原生功能页 + gugu_services + 4 合 1 gugu_adb_cast + 双字重 HarmonyOS Sans SC + 10 枚矢量 SVG
│   └── apply_gugu_yarp_patches.py  # 全量幂等补丁注入脚本（大厂无边框主题 + 默认中文 + 9008 安装集成 + A16/17 解密）
├── tools/
│   ├── gugu_avb/                # 原生 C++17 AVB 2.0 校验、链式/非链式签名、A17/358 迁移与实验性 ARB 检测
│   ├── gugu_edl/                # 原生 C++17 高通 9008 XML 解析、Sparse 流式解码、ZIP64 转换、Rec 防覆盖与分区打包
│   ├── gugu_patcher/            # 原生 C++17 HTTPS + RFC 1035 DNS + GitHub 6 大仓库在线修补与双镜像源引擎
│   ├── gugu_sn/                 # 原生 C++17 Y700 四代 devinfo + persist/.sn.bin 检测、SHA-256 备份与原地自救
│   ├── gugu_cast_tools/         # 原生 C++17 通用投屏工具链（scrcpy app_process + H.264 I_PCM / screencap / input）
│   ├── gugu_cast_pc.py          # 电脑端零依赖 USB ADB 实时投屏与远控客户端
│   └── lvgl_preview/            # 主机端真实 LVGL 9.6.0 无头 PNG 视觉渲染验收器
├── scripts/                     # 源码锁定、全自动编译、镜像结构校验与 CI 模板
├── docs/                        # 5 份全流程专题技术文档与离线 ARM64 验收报告
└── screenshots/                 # 13 张真实 LVGL 9.6 实机分辨率预览与投屏展示图
```

---

## 📖 专题技术文档

- [免解 BL AVB 防爆红、ZUX A17/358 适配与实验性防回滚指南](docs/AVB_LOCKED_BL_GUIDE.md)
- [高通 9008 线刷包转卡刷、流式直刷与 Rec 防覆盖指南](docs/EDL_9008_GUIDE.md)
- [Android 16 & Android 17 多系统 `/data` SPU 解密技术说明](docs/DECRYPT_A16_A17.md)
- [Y700 四代序列号检测、自动备份与原地自救指南](docs/SN_RESCUE_GUIDE.md)
- [ARM64 离线编译与 5 阶段全量验证报告（含 QEMU 实跑日志）](docs/OFFLINE_VERIFICATION_REPORT.md)

---

## 🙏 开源致谢 (Credits)

- **Gugu-YARP 作者与维护**：**Ge_zi**（咕咕交流群 QQ：**`811503622`**）
- **上游核心框架 [TWRP-Test / YARP](https://github.com/TWRP-Test/android_bootable_recovery)**：感谢现代 LVGL `gui2` Recovery 框架原作者与核心维护者——**柒柒喵 (`lingqiqi5211`)**、**Col_or (`color597`)**、**ChinatsuHinata (`YorokobiMaster`)** 及 TWRP-Test 全体贡献者
- **基础生态与组件**：[TeamWin Recovery Project (TWRP)](https://github.com/TeamWin/android_bootable_recovery) · [LVGL 9.6](https://github.com/lvgl/lvgl) · HarmonyOS Sans SC
- **Root 与内核修补生态**：[KernelSU](https://github.com/tiann/KernelSU) · [SukiSU-Nova](https://github.com/SukiSU-Nova/SukiSU-Nova) · [BakaSU](https://github.com/Baka-SU/BakaSU) · [KernelSU-Next](https://github.com/KernelSU-Next/KernelSU-Next) · [AnyKernel3](https://github.com/osm0sis/AnyKernel3) · [APatch](https://github.com/bmax121/APatch)
- **协议与技术参考**：[Genymobile / scrcpy](https://github.com/Genymobile/scrcpy) · [Eternal-Dash / DashRoot](https://github.com/Eternal-Dash/DashRoot)
