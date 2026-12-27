# Lenovo Legion Y700 Gen 4 (TB322FC) Android 16 & Android 17 `/data` 解密说明

`Gugu-YARP` 完整保留并整合了已在 Y700 四代（`TB322FC` / SM8750P）Android 16 与 Android 17（ZUXOS 2.5 / ColorOS 16 & 17 移植包）上验证通过的全套 Qualcomm SPU + FBE v2 + Metadata 解密链路：

## 核心解密架构与 5 项关键修复

1. **VINTF 完整 `servicemanager`（PATCH 1 — `base_vendor.mk`）**
   - AOSP 默认的 `servicemanager.recovery` 链接空 VINTF stub，导致所有 AIDL HAL（KeyMint / Gatekeeper / Weaver）注册时被拒并 `SIGABRT`。构建时自动移除 `servicemanager.recovery`，启用完整 `servicemanager` 读取 `/vendor/etc/vintf/manifest.xml`。
2. **SPU Weaver AIDL 冷启动重试（PATCH 2 — `system/vold/Weaver1.cpp`）**
   - SM8750P 的 `weaver-service-spu-qti` 需等待 `sec_nvm` 与 `spdaemon` 加载完 SPU TA 后才就绪；将 `getConfig()` 单次失败改为最多 `80 × 250ms`（20 秒）重试并校验 `keySize > 0 && valueSize > 0`。
3. **DRM 显示节点与背光就绪等待（PATCH 3 — `bootable/recovery/twrp.cpp`）**
   - Y700 四代 `/dev/dri/card0` 与 `/sys/class/backlight/panel0-backlight/brightness` 在 init 启动约 1–2 秒后出现；在 `DataManager::SetDefaultValues()` 前加入有界等待，确保 LVGL GUI2 首次初始化即成功点亮。
4. **严格顺序化 SPU 服务拉起（`fox_spu_bringup.sh` + `init.recovery.qcom.rc`）**
   - 在 `on fs` 阶段提前以 `uid=1000,gid=1000,fmask=0337,dmask=0227` 挂载 `/firmware`、绑定 `/mnt/vendor/persist`、挂载 `/mnt/vendor/spunvm`，并修正 `/dev/dma_heap/qcom,*` 权限为 `0660 system:system`。
   - 严格按 `spcom.ko` → `sec_nvm` → `spdaemon`（自动 3 次重试）→ `keymint-spu` / `gatekeeper-spu` / `weaver-spu` 顺序启动，彻底杜绝 SPU 竞态。
5. **屏幕直出解密诊断信息（PATCH 5 — `partitionmanager.cpp`）**
   - 当 metadata 解密或 `/data` 挂载失败时，直接通过 `gui2_console::write_raw` 将 `twrp.decrypt.reason` 输出到 Recovery 终端屏幕，方便一眼定位原因。
