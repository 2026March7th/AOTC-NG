# SPDX-License-Identifier: GPL-3.0-or-later
# Inherit once, in place of the product's previous ARM64 bridge.
PRODUCT_PACKAGES += libaotc aotc-prepare
PRODUCT_SYSTEM_PROPERTIES += \
    ro.dalvik.vm.native.bridge=libaotc.so \
    ro.dalvik.vm.isa.arm64=x86_64
