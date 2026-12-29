#
# Copyright (C) 2025 The Android Open Source Project
#
# SPDX-License-Identifier: Apache-2.0
#

# Building with minimal manifest
ALLOW_MISSING_DEPENDENCIES                      := true
BUILD_BROKEN_DUP_RULES                          := true
BUILD_BROKEN_ELF_PREBUILT_PRODUCT_COPY_FILES    := true

BUILD_BROKEN_NINJA_USES_ENV_VARS    += RTIC_MPGEN
BUILD_BROKEN_PLUGIN_VALIDATION      := soong-libaosprecovery_defaults soong-libguitwrp_defaults soong-libminuitwrp_defaults soong-vold_defaults

# Architecture
TARGET_ARCH                 := arm64
TARGET_ARCH_VARIANT         := armv8-a
TARGET_CPU_ABI              := arm64-v8a
TARGET_CPU_VARIANT          := oryon

# A/B
AB_OTA_PARTITIONS := \
    boot \
    init_boot \
    vendor_boot \
    dtbo \
    odm \
    product \
    system \
    system_ext \
    system_dlkm \
    vbmeta \
    vbmeta_system \
    vbmeta_vendor \
    vendor \
    vendor_dlkm

# Bootloader
PRODUCT_PLATFORM                := sun
TARGET_BOOTLOADER_BOARD_NAME    := sun

# Crypto
# ---------------------------------------------------------------------------
# 本机 userdata = FBE v2 + metadata 加密：
#   fileencryption=aes-256-xts:aes-256-cts:v2+inlinecrypt_optimized+wrappedkey_v0
#   metadata_encryption=aes-256-xts:wrappedkey_v0
# 只开 TW_INCLUDE_CRYPTO 时，FBE / metadata 解密代码段在 partitionmanager.cpp 等
# 处被 #ifdef 包裹 → 整段不编译，表现就是「能进 recovery，但解不开 /data」。
# 注意：赋值行绝不能带行内注释 —— make 保留注释前的尾随空格，"true " != "true"
# 会让 Makefile 的字面比较（如 AB_OTA_UPDATER 检查）失败。注释一律放行上方。
BOARD_USES_METADATA_PARTITION := true
BOARD_USES_QCOM_FBE_DECRYPTION := true
TW_INCLUDE_CRYPTO := true
TW_INCLUDE_CRYPTO_FBE := true
TW_INCLUDE_FBE_METADATA_DECRYPT := true
TW_USE_FSCRYPT_POLICY := 2
AB_OTA_UPDATER := true
#TW_INCLUDE_OMAPI                := true   # 待定：启用手机会话的 SE/OMAPI，可能影响 wrapped key 路径
#TW_OMAPI_UUID                   := 636F6D2E6E78702E7365637572697479

# Debug
TARGET_USES_LOGD                := true
TWRP_INCLUDE_LOGCAT             := true
TARGET_RECOVERY_DEVICE_MODULES  += debuggerd
TARGET_RECOVERY_DEVICE_MODULES  += strace
RECOVERY_BINARY_SOURCE_FILES    += $(TARGET_OUT_EXECUTABLES)/debuggerd
RECOVERY_BINARY_SOURCE_FILES    += $(TARGET_OUT_EXECUTABLES)/strace

# File systems
TARGET_USERIMAGES_USE_F2FS := true
TW_USE_DMCTL               := true

# Init
#TARGET_INIT_VENDOR_LIB          := //$(DEVICE_PATH):libinit_oplus_sm87xx
#TARGET_RECOVERY_DEVICE_MODULES  := libinit_oplus_sm87xx

# Kernel
BOARD_KERNEL_IMAGE_NAME     := Image
BOARD_BOOT_HEADER_VERSION   := 4
BOARD_KERNEL_PAGESIZE       := 4096
BOARD_MKBOOTIMG_ARGS        += --header_version $(BOARD_BOOT_HEADER_VERSION)
BOARD_MKBOOTIMG_ARGS        += --pagesize $(BOARD_KERNEL_PAGESIZE)

BOARD_RAMDISK_USE_LZ4       := true

# Partitions
BOARD_PROPERTY_OVERRIDES_SPLIT_ENABLED  := true
BOARD_RECOVERYIMAGE_PARTITION_SIZE      := 0x6400000

BOARD_SUPER_PARTITION_SIZE := 23622320128
BOARD_SUPER_PARTITION_GROUPS := qti_dynamic_partitions
BOARD_QTI_DYNAMIC_PARTITIONS_PARTITION_LIST := system odm product system_ext vendor vendor_dlkm
BOARD_QTI_DYNAMIC_PARTITIONS_SIZE := 23618125824

BOARD_ODMIMAGE_FILE_SYSTEM_TYPE := ext4
TARGET_COPY_OUT_ODM             := odm
TARGET_COPY_OUT_VENDOR          := vendor

# Platform
TARGET_BOARD_PLATFORM   := sm87xx
QCOM_BOARD_PLATFORMS    += sm87xx

# Recovery
BOARD_EXCLUDE_KERNEL_FROM_RECOVERY_IMAGE    := true
TARGET_RECOVERY_PIXEL_FORMAT                := RGBX_8888
TW_INCLUDE_FASTBOOTD                        := true

# Tool
TW_ENABLE_ALL_PARTITION_TOOLS := true
TW_INCLUDE_7ZA                := true
TW_INCLUDE_REPACKTOOLS        := true
TW_INCLUDE_RESETPROP          := true
TW_USE_TOOLBOX                := true

# TWRP display
TW_BRIGHTNESS_PATH      := /sys/class/backlight/panel0-backlight/brightness
TW_DEFAULT_BRIGHTNESS   := 1000
TW_FRAMERATE            := 120
TW_DEFAULT_LANGUAGE     := zh_CN
TW_MAX_BRIGHTNESS       := 2047
# NOTE: do NOT set TW_SCREEN_BLANK_ON_BOOT - it drives panel brightness to 0 on
# startup before the UI is ready. Do NOT set TW_NO_SCREEN_BLANK either: Lenovo
# TB322FC's msm_drm dsi_panel_set_backlight (I2C aw99706a) intentionally skips
# brightness=0, so real atomic DRM blanking (gr_fb_blank) is required for the
# power button & idle timeout to actually turn off the aw99706a backlight.
ifeq ($(USE_LANDSCAPE),true)
	RECOVERY_TOUCHSCREEN_FLIP_Y := true
	RECOVERY_TOUCHSCREEN_SWAP_XY := true
	TW_THEME := landscape_hdpi
	TW_ROTATION := 90
else
	RECOVERY_TOUCHSCREEN_FLIP_Y := false
	RECOVERY_TOUCHSCREEN_SWAP_XY := false
	TW_THEME := portrait_hdpi
	TW_ROTATION := 0
endif

# TWRP file system
RECOVERY_SDCARD_ON_DATA     := true
TARGET_USES_MKE2FS          := true
TW_ENABLE_FS_COMPRESSION    := true
TW_INCLUDE_FUSE_EXFAT       := true
TW_INCLUDE_FUSE_NTFS        := true
TW_INCLUDE_NTFS_3G          := true
TW_NO_EXFAT_FUSE            := true

# Version
# 2099/99.87.36 是构建期属性欺骗（只进 recovery 的 build.prop），骗 Keymaster
# 的 patchlevel 比对放行 blob 一次性升级，不代表设备真实补丁级别。
# BOOT_SECURITY_PATCH 按官方 twrp_device_xiaomi_sm8850 同款补齐。
PLATFORM_VERSION                := 99.87.36
PLATFORM_VERSION_LAST_STABLE    := $(PLATFORM_VERSION)
PLATFORM_SECURITY_PATCH         := 2099-12-31
VENDOR_SECURITY_PATCH           := $(PLATFORM_SECURITY_PATCH)
BOOT_SECURITY_PATCH             := $(PLATFORM_SECURITY_PATCH)
ifeq ($(TW_DEVICE_VERSION),)
TW_DEVICE_VERSION               := Gugu-YARP-2.0.2-TB322FC
endif

# Verified Boot
BOARD_AVB_ENABLE := true
BOARD_AVB_RECOVERY_KEY_PATH := external/avb/test/data/testkey_rsa4096.pem
BOARD_AVB_RECOVERY_ALGORITHM := SHA256_RSA4096
BOARD_AVB_RECOVERY_ROLLBACK_INDEX := 1
BOARD_AVB_RECOVERY_ROLLBACK_INDEX_LOCATION := 0

# Vibrator
TW_SUPPORT_INPUT_AIDL_HAPTICS := true

# Other TWRP Configurations
TARGET_RECOVERY_QCOM_RTC_FIX            := true
TW_EXCLUDE_APEX                         := true
TW_EXCLUDE_DEFAULT_USB_INIT             := true
TW_EXTRA_LANGUAGES                      := true
# spcom.ko first: the whole SPU/decrypt chain blocks on /dev/spcom, and the
# loader insmods these serially. Everything after it is unrelated to SPU.
TW_LOAD_VENDOR_MODULES                  := "spcom.ko spss_utils.ko adsp_loader_dlkm.ko stm_st54se_gpio.ko nxp-nci.ko"
TW_LOAD_VENDOR_MODULES_EXCLUDE_GKI      := true
# Real DRM blanking enabled so Power button turns off aw99706a I2C backlight cleanly
# TW_NO_SCREEN_BLANK                    := true
TW_USE_SERIALNO_PROPERTY_FOR_DEVICE_ID  := true
TW_INCLUDE_WIFI                         := true
TW_HAS_EDL_MODE                         := true
