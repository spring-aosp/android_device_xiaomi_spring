#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#

# Inherit from those products. Most specific first.
$(call inherit-product, $(SRC_TARGET_DIR)/product/core_64_bit_only.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/full_base_telephony.mk)

# Inherit some common infinity stuff.
$(call inherit-product, vendor/infinity/config/common_full_phone.mk)

# Inherit from spring device
$(call inherit-product, device/xiaomi/spring/device.mk)

# Infinity-X Specific Flags
INFINITY_BUILD_TYPE := Unofficial
INFINITY_MAINTAINER := "atom7890"
WITH_GAPPS := true

# Device identifiers
PRODUCT_DEVICE := spring
PRODUCT_NAME := infinity_spring
PRODUCT_BRAND := Redmi
PRODUCT_MODEL := 25057RN09G
PRODUCT_MANUFACTURER := Xiaomi

PRODUCT_BUILD_PROP_OVERRIDES += \
    BuildDesc="spring_global-user 16 BP2A.250605.031.A3 16OS3.1.261203.225419201.QCPEGL.S release-keys" \
    BuildFingerprint=Redmi/spring_global/spring:16/BP2A.250605.031.A3/16OS3.1.261203.225419201.QCPEGL.S:user/release-keys \
    DeviceName=spring \
    DeviceProduct=spring_global

# GMS
PRODUCT_GMS_CLIENTID_BASE := android-xiaomi
