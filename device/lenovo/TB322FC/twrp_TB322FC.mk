#
# Copyright (C) 2025 The Android Open Source Project
#
# SPDX-License-Identifier: Apache-2.0
#

DEVICE_PATH := device/lenovo/TB322FC

# Inherit from device.mk configuration
$(call inherit-product, $(DEVICE_PATH)/device.mk)

## Device identifier
PRODUCT_DEVICE       := TB322FC
PRODUCT_NAME         := twrp_TB322FC
PRODUCT_BRAND        := lenovo
PRODUCT_MODEL        := Lenovo Legion Y700 (TB322FC)
PRODUCT_MANUFACTURER := LENOVO

# twrp-16.0 的 mkbootfs 依赖 fs_config 表，ramdisk 下非标准路径二进制会被
# 无条件改成 0644，因此 exec 权限由 init.recovery.qcom.rc 的 on early-init 补
# （chmod 模式在前、路径在后）。
# on early-init
#     chmod 0755 /vendor/bin/qseecomd
#     chmod 0755 /vendor/bin/spdaemon
#     chmod 0755 /vendor/bin/sec_nvm
#     ...（完整清单见 init.recovery.qcom.rc）

# ---- Theme ---------------------------------------------------------------
# GUI2 不读 TW_THEME/TW_Y_OFFSET 等旧 GUI 布局变量（响应式布局自适应）。
# 保留这些变量无害，但为避免误导不再列出。
# 旧 GUI 的 <slidervalue> libpixelflinger JIT 崩溃（橙狐显示/震动页问题）
# 在 GUI2 中不存在：旧 XML 主题引擎整体未编译进 GUI2 recovery。
