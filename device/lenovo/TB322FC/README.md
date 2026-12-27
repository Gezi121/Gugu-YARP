# android_device_lenovo_TB322FC

联想拯救者 Y700 四代（TB322FC，`elden`/`sun` = SM8750）的 **TWRP-Test twrp-16.0（YARP/GUI2）** 设备树。

配套构建仓库：[Gezi121/y700-yarp-build](https://github.com/Gezi121/y700-yarp-build)（GitHub Actions 云端构建，push 到该仓库后手动触发 `Build YARP TB322FC (ccache)`）。

## 来源与差异

本树源自 OrangeFox 移植过程中的设备树（`morannlx` 骨架 + v9j SPU 解密链），针对 twrp-16.0 做了以下改造：

| 改动 | 原因 |
|---|---|
| 移除全部 `OF_*` / 橙狐身份变量 | twrp-16.0 无 OrangeFox vendor |
| `init.recovery.qcom.rc` 增加 `on early-init` chmod 段 | twrp-16 的 mkbootfs 会把 ramdisk 非标准路径文件强制 0644（`fs_config.cpp fix_stat`），vendor 二进制需 init 启动时补可执行位 |
| SPU 服务链增加 20s 兜底触发（`twrp.spu.fallback`） | `twrp.modules.loaded` 依赖 kernel_module_loader 成功加载 `spcom.ko`/`spss_utils.ko`；失败时兜底走 SPU 链，init 动作幂等 |
| `BOOT_SECURITY_PATCH := 2099-12-31` | 对齐官方 twrp_device_xiaomi_sm8850 |
| 移除 `TW_Y_OFFSET`/`TW_H_OFFSET`/`TW_STATUS_ICONS_ALIGN` 等旧 GUI 布局变量 | GUI2 为响应式布局，不读这些变量 |
| 移除 `TARGET_PREBUILT_KERNEL` 依赖 | ramdisk-only recovery（v4 header，kernel_size=0），直接用 GKI 引导 |

## 保留的核心资产（v9j 实测打通 CE 解密）

- **SPU 服务链**：`qseecomd → keymint-qti/keymint-spu-qti → gatekeeper → spdaemon → sec_nvm → spu_weaver`
  事件链 `pil_called(0) → nvm_ready(1) → spu_ready(2)`
- **红线**：绝不能 `start vendor.qti.hardware.spu-service`（ISPUManager 会与 spdaemon 抢 SPU 控制权）
- blobs：`spdaemon`/`sec_nvm`/`libspcom.so`/`libspukeymint*`/keymint+gatekeeper+weaver HAL 与配套 VINTF manifest
- `persist`(ext4) + `spunvm`(vfat) 挂载、`restorecon`、ADSP 固件加载
- 触摸固件（novatek）与振动 RTP 固件

## 构建（本地）

```bash
repo init --depth=1 -u https://github.com/TWRP-Test/platform_manifest_twrp_aosp -b twrp-16.0
repo sync -c -j8
git clone https://github.com/Gezi121/android_device_lenovo_TB322FC device/lenovo/TB322FC
source build/envsetup.sh
lunch twrp_TB322FC-bp2a-eng
mka installclean && mka recoveryimage
# out/target/product/TB322FC/recovery.img
```

## 兼容性

设计目标为 **C16（Android 16）与 C17（ColorOS 17）共用一颗 recovery**。
C16/C17 的 vendor 加密栈已逐字节核对一致（spdaemon/sec_nvm/keymint/weaver 全家桶 + fstab.qcom 均相同），
解密差异在 recovery 侧 vold 合成密码路径 —— twrp-16.0 的 vold 已重做该路径（89 个提交）。
