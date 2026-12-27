# Y700 四代 (`TB322FC`) 序列号检测、备份与自救技术说明 (`gugu_sn`)

在拯救者 Y700 四代进行 9008 线刷救砖、跨版本移植或误格底层分区时，偶尔会出现机身序列号（SN）丢失、变零或不一致的问题。`Gugu-YARP` 原生内置 **`gugu_sn`** 工具与可视化 GUI 页面，无需电脑即可在 Recovery 内完成**体检、安全备份、SHA-256 还原与自救修复**。

## 1. Y700 四代序列号底层存储结构

| 分区 / 文件 | 偏移 | 长度 | 内容 |
| --- | --- | --- | --- |
| `/dev/block/by-name/devinfo` | `0x0000` | 13 B | `"ANDROID-BOOT!"` 魔数 + BL 锁状态位（自救时严格原样保留 `0x0000..0x0dab`） |
| `/dev/block/by-name/devinfo` | `0x0dac` | 8 B | **GSN**（机身 8 位序列号，格式 `HA[0-9A-Z]{6}`） |
| `/dev/block/by-name/devinfo` | `0x0db4` | 23 B | **PSN**（工厂 23 位主序列号，如 `8SSP69...`） |
| `/dev/block/by-name/devinfo` | `0x0e10` | 4 B | 区域码 (`CNXX`) |
| `/dev/block/by-name/devinfo` | `0x0e7e` | 7 B | 机型 (`TB322FC`) |
| `/dev/block/by-name/devinfo` | `0x0e9e` | 变长 | SKU / 版本标识（普通版 / 白金独角兽版） |
| `/mnt/vendor/persist/.sn.bin` | `0x00..0x1F` | 32 B | Null 填充的 **PSN**（权限 `0664`, `1000:1000`, 文件总长 128 B） |
| `/mnt/vendor/persist/.sn.bin` | `0x20..0x3F` | 32 B | Null 填充的 **GSN** (`HAXXXXXX`) |

## 2. 为什么 Gugu-YARP 的原地自救比直接刷别人 `persist.img` 更安全？

盲目刷入他人的 32 MiB `persist.img` 会覆盖本机独有的：
- `/mnt/vendor/persist/secnvm/`、`/spudc/`、`/iar_db/`（**覆盖后会导致 Android 16/17 SPU 解密与 KeyMint 永久失效！**）
- `/mnt/vendor/persist/bd_addr.bin`、`peach_v2/`（Wi-Fi / 蓝牙 MAC 与射频校准）
- `/mnt/vendor/persist/sensors/`、`factory/vibcali_*`（传感器与双 X 轴马达校准）

**Gugu-YARP 自救机制**：
1. 点击 **「一键自救写入本机」** 时先弹出带 **红感叹号警示 + 3 秒倒计时** 的高危确认弹窗，防止误触；
2. 写入前**自动执行双路径本机完整备份**（`devinfo.img` + `persist_sn.bin` + 完整 `persist.img` + `manifest.txt` SHA-256 校验清单，同时保存至 `/sdcard/Gugu-YARP/sn_backup/` 与 **`/sdcard/Download/Y700_SN_Backup/`**）；
3. 对 `devinfo` 仅精准修补 SN/PSN/SKU 区域，**100% 保留 `0x0000..0x0dab`（BL 锁标志与 ABL 校验头不动）**；若 `devinfo` 已被全盘清零，则自动重建合法的 TB322FC 4096 B 结构；
4. 对 `/mnt/vendor/persist` **仅原地更新 128 字节的 `.sn.bin`**（并保持 `0664`、`1000:1000`），本机 SPU / Wi-Fi / 传感器校准数据毫发无损！
5. **重要必做**：序列号（SN）发生变动后，重启进入系统前**必须执行双清（清除 Cache + 格式化 Data）**，否则可能导致系统密钥或激活状态异常。

## 3. 支持的功能与命令

- **版本选择**：普通版 (`Standard`) / 白金独角兽版 (`Platinum Unicorn`)
- **SN 生成方式**：随机生成 `HA` 后 6 位 / 自定义输入 `HA` 后 6 位（推荐被格序列号的用户输入包装盒或机身背壳上的原厂 8 位 SN！）
- **离线导出与本机自救**：既可导出到 `/sdcard/Gugu-YARP/sn_output/`，也可在 Recovery 内一键写入自救。

```bash
# 检测本机序列号健康状态
gugu_sn inspect-device

# 检测外部镜像序列号
gugu_sn inspect-image /sdcard/devinfo.img /sdcard/persist.img

# 一键备份本机序列号与 persist（含 SHA-256 校验清单）
gugu_sn backup

# 从备份安全还原（自动校验 SHA-256）
gugu_sn restore /sdcard/Gugu-YARP/sn_backup/<目录>

# 生成或自救序列号（指定版本 + 随机/自定义 HA 后 6 位）
gugu_sn generate --edition normal --sn random
gugu_sn generate --edition unicorn --sn 2DEMO8 --apply-device
```
