# SPDX-License-Identifier: GPL-3.0-or-later
# Include aotc-ng.mk in an x86_64 product that already advertises arm64-v8a.
LOCAL_PATH := $(call my-dir)

ifeq ($(TARGET_ARCH),x86_64)
# Read the packaged inventory, never arbitrary files in a developer's tree.
# HLE owns the system routes. The vDSO belongs to the original bridge.
aotc_guest_files := $(shell awk 'NR == FNR {skip[$$1]=1; next} \
    $$2 ~ /^guest\/lib64\/arm64\/[^/]+\.so$$/ {split($$2,p,"/"); \
    if (!(p[4] in skip) && p[4] != "libnative_bridge_vdso.so") print p[4]}' \
    $(LOCAL_PATH)/prebuilt/guest/system_libraries.txt $(LOCAL_PATH)/prebuilt/SHA256SUMS)

ifneq ($(words $(filter libcrypto.so libicuuc.so libsqlite.so,$(aotc_guest_files))),3)
$(error AOTC-NG requires the packaged ARM64 guest library inventory)
endif

# The bridge reads these as data. They must never enter the x86_64 link graph.
define aotc_guest_module
include $$(CLEAR_VARS)
LOCAL_MODULE := aotc_ng_guest_$(1)
LOCAL_MODULE_CLASS := ETC
LOCAL_MODULE_STEM := $(1)
LOCAL_SRC_FILES := prebuilt/guest/lib64/arm64/$(1)
LOCAL_MODULE_PATH := $$(TARGET_OUT_SHARED_LIBRARIES)/aotc/guest
include $$(BUILD_PREBUILT)
endef
$(foreach file,$(aotc_guest_files),$(eval $(call aotc_guest_module,$(file))))

include $(CLEAR_VARS)
LOCAL_MODULE := libaotc
LOCAL_MODULE_CLASS := SHARED_LIBRARIES
LOCAL_MODULE_SUFFIX := .so
LOCAL_MULTILIB := 64
LOCAL_SRC_FILES := prebuilt/libaotc.so
LOCAL_SHARED_LIBRARIES := libc libm libdl liblog
LOCAL_REQUIRED_MODULES := $(addprefix aotc_ng_guest_,$(aotc_guest_files))
LOCAL_STRIP_MODULE := false
include $(BUILD_PREBUILT)

include $(CLEAR_VARS)
LOCAL_MODULE := aotc-prepare
LOCAL_MODULE_CLASS := EXECUTABLES
LOCAL_MULTILIB := 64
LOCAL_SRC_FILES := prebuilt/bin/aotc-prepare
LOCAL_SHARED_LIBRARIES := libc libm libdl
LOCAL_STRIP_MODULE := false
include $(BUILD_PREBUILT)

aotc_guest_files :=
aotc_guest_module :=
endif
