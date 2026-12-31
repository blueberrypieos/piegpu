# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026 The Blueberry Pie OS Authors
# Usage: make [PIE_SDK=SDK] [PIETOOLCHAIN=DIR] [O=DIR] all
#        make install DESTDIR=DIR [O=DIR]
.DEFAULT_GOAL := all
PIETOOLCHAIN ?= /usr/lib/pietoolchain
CC := $(PIETOOLCHAIN)/toolchain/bin/clang
NM := $(PIETOOLCHAIN)/toolchain/prefix/bin/aarch64-apple-darwin-nm
RESOURCE = $(shell $(CC) -print-resource-dir)
PIE_SDK ?= $(PIETOOLCHAIN)/toolchain/sdk/MacOSX.platform/Developer/SDKs/MacOSX.sdk
PIE_SDKROOT ?= $(PIE_SDK)
PIEDISPLAY_INCLUDE ?= $(PIE_SDKROOT)/usr/include
PIEGFX_INCLUDE ?= $(PIE_SDKROOT)/usr/include/PIEGfx
GPUD_LINK ?= $(PIE_SDKROOT)/usr/lib/pie-gpud/pie-gpud-link
CHECK_SYMBOLS ?= $(PIE_SDKROOT)/usr/share/piedisplay/check-symbols.py
SYMBOL_PROBE ?= $(PIE_SDKROOT)/usr/share/piedisplay/symbol-clash.c
O ?= .
OUT := $(O)
BUILD := $(OUT)/build
OBJ := $(BUILD)/obj
TREE := $(BUILD)/linux
CORE := $(OUT)/libpiegpu-core.dylib
CORE_INSTALL_NAME := /usr/lib/piegpu/libpiegpu-core.dylib
BUNDLE_NAMES := vc4 v3d panfrost adreno
BUNDLES := $(foreach b,$(BUNDLE_NAMES),$(OUT)/piegpu-$(b).bundle)
BUNDLE_EXPORTS := daemon/piegpu.exports
CORE_EXPORTS := daemon/piegpu-core.exports
ABI_LIST := $(BUILD)/abi.list
GPUD_HEADERS := $(addprefix $(BUILD)/include/pie/,gpud_display.h gpud_gpu.h gpud_platform.h gpud_driver.h)
include sources.mk
TARGET := -arch arm64 -mcpu=generic -mmacosx-version-min=26.0
CFLAGS ?= $(TARGET) -O2 -g
LDFLAGS ?= $(TARGET)
COMMON := $(CFLAGS) -fno-omit-frame-pointer
LINK_FLAGS := $(LDFLAGS) -isysroot $(PIE_SDKROOT)
DARWIN_FLAGS := -isysroot $(PIE_SDKROOT) -std=gnu11 -Wall -Wextra -Werror -iquote linuxkpi/include -iquote include -I$(BUILD)/include -I$(PIEGFX_INCLUDE)
L_OBJS := $(addprefix $(OBJ)/linux/,$(GPUD_LINUX_SRCS:.c=.o))
K_OBJS := $(addprefix $(OBJ)/,$(GPUD_LKPI_SRCS:.c=.o))
D_OBJS := $(addprefix $(OBJ)/,$(GPUD_DARWIN_SRCS:.c=.o))
HEADERS := $(shell find linuxkpi/include linuxkpi/stdinc include -type f) $(wildcard daemon/*.h) $(GPUD_HEADERS)
objects = $(addprefix $(OBJ)/,$($(1)_DARWIN_SRCS:.c=.o) $($(1)_LKPI_SRCS:.c=.o)) \
	$(addprefix $(OBJ)/linux/,$($(1)_LINUX_SRCS:.c=.o))
CORE_OBJS := $(call objects,CORE)
VC4_OBJS := $(call objects,VC4)
V3D_OBJS := $(call objects,V3D)
PANFROST_OBJS := $(call objects,PANFROST)
ADRENO_OBJS := $(call objects,ADRENO)
ALL_OBJS := $(sort $(CORE_OBJS) $(VC4_OBJS) $(V3D_OBJS) $(PANFROST_OBJS) $(ADRENO_OBJS))

all: $(CORE) $(BUNDLES) check-symbols check-bundle

$(BUILD)/include/pie/%.h: $(PIEDISPLAY_INCLUDE)/pie/%.h
	@mkdir -p $(dir $@)
	cp $< $@

$(TREE)/.patched: $(GPUD_PATCHES) $(shell find third_party/linux -type f)
	@mkdir -p $(BUILD)
	@rm -rf $(TREE).new
	@mkdir -p $(TREE).new
	@cp -R third_party/linux/. $(TREE).new/
	@set -e; for patch in $(GPUD_PATCHES); do patch -s -p1 -d $(TREE).new < $$patch; done
	@rm -rf $(TREE)
	@mv $(TREE).new $(TREE)
	@touch $@

$(ADRENO_HEADERS): $(TREE)/adreno-registers/%.xml.h: $(TREE)/.patched Makefile sources.mk
	@mkdir -p $(dir $@)
	PYTHONPATH= PYTHONHASHSEED=0 python3 -P -s -S $(MSM_REGISTERS)/gen_header.py --no-validate \
		--rnn $(MSM_REGISTERS) --xml $(MSM_REGISTERS)/adreno/$*.xml \
		c-defines > $@.new
	mv $@.new $@

MSM_OBJS := $(filter $(OBJ)/linux/drivers/gpu/drm/msm/%,$(L_OBJS))
$(MSM_OBJS): $(ADRENO_HEADERS)
$(MSM_OBJS): private GPUD_LINUX_FLAGS += $(ADRENO_FLAGS)

$(addprefix $(TREE)/,$(GPUD_LINUX_SRCS)): $(TREE)/.patched
	@test -f $@

$(L_OBJS): $(OBJ)/linux/%.o: $(TREE)/.patched $(HEADERS) sources.mk Makefile
	@mkdir -p $(dir $@)
	$(CC) $(COMMON) $(GPUD_LINUX_FLAGS) -MMD -MP -c $(TREE)/$*.c -o $@

$(K_OBJS): $(OBJ)/%.o: %.c $(TREE)/.patched $(HEADERS) sources.mk Makefile
	@mkdir -p $(dir $@)
	$(CC) $(COMMON) $(GPUD_LINUX_FLAGS) -MMD -MP -c $< -o $@

$(D_OBJS): $(OBJ)/%.o: %.c $(HEADERS) $(PIEGFX_INCLUDE)/PIEGfx.h Makefile
	@test -n "$(PIE_SDKROOT)" || { echo 'Set PIE_SDKROOT to the PIE SDK.' >&2; exit 1; }
	@mkdir -p $(dir $@)
	$(CC) $(COMMON) $(DARWIN_FLAGS) -MMD -MP -c $< -o $@

$(ABI_LIST): $(GPUD_LINK) Makefile
	@mkdir -p $(dir $@)
	$(NM) -gUj $(GPUD_LINK) | grep -vx _main > $@.new
	@test -s $@.new
	mv $@.new $@

$(CORE): $(CORE_OBJS) $(ABI_LIST) $(CORE_EXPORTS) sources.mk Makefile
	$(CC) $(LINK_FLAGS) -dynamiclib -install_name $(CORE_INSTALL_NAME) -Wl,-exported_symbols_list,$(CORE_EXPORTS) $(CORE_OBJS) \
		$$(sed 's/^/-Wl,-U,/' $(ABI_LIST)) -Wl,-dead_strip -framework IOKit -framework CoreFoundation -o $@

define bundle_rule
$(OUT)/piegpu-$(1).bundle: $($(2)_OBJS) $(CORE) $(BUNDLE_EXPORTS) $(GPUD_LINK) sources.mk Makefile
	$$(CC) $$(LINK_FLAGS) -bundle -bundle_loader $$(GPUD_LINK) -Wl,-exported_symbols_list,$$(BUNDLE_EXPORTS) \
		$$($(2)_OBJS) $$(CORE) -Wl,-dead_strip -framework IOKit -framework CoreFoundation -o $$@
endef
$(eval $(call bundle_rule,vc4,VC4))
$(eval $(call bundle_rule,v3d,V3D))
$(eval $(call bundle_rule,panfrost,PANFROST))
$(eval $(call bundle_rule,adreno,ADRENO))

check:
	./tools/check-licenses.sh

$(BUILD)/symbol-clash.o: $(SYMBOL_PROBE) Makefile
	@mkdir -p $(BUILD)
	$(CC) $(COMMON) -nostdinc -ffreestanding -fno-builtin -c $< -o $@

check-symbols: $(CORE) $(BUNDLES) $(BUILD)/symbol-clash.o
	python3 $(CHECK_SYMBOLS) --sdk $(PIE_SDKROOT) --binary $(CORE) $(addprefix --binary ,$(BUNDLES))
	python3 tools/check-symbols.py --sdk $(PIE_SDKROOT) --checker $(CHECK_SYMBOLS) --obj $(OBJ)
	@if python3 $(CHECK_SYMBOLS) --sdk $(PIE_SDKROOT) --binary $(BUILD)/symbol-clash.o > $(BUILD)/symbol-clash.log 2>&1; then echo 'symbol collision probe was accepted' >&2; exit 1; fi
	@grep -qx 'libSystem symbol clashes: _strcpy' $(BUILD)/symbol-clash.log
	@echo 'symbols: collision refusal passed'

check-bundle: $(CORE) $(BUNDLES)
	python3 tools/check-bundle.py --sdk $(PIE_SDKROOT) --loader $(GPUD_LINK) --library $(CORE) --exports $(CORE_EXPORTS) \
		--core-name $(CORE_INSTALL_NAME) --users $(BUNDLES)
	set -e; for bundle in $(BUNDLES); do \
		python3 tools/check-bundle.py --sdk $(PIE_SDKROOT) --loader $(GPUD_LINK) --exports $(BUNDLE_EXPORTS) \
			--core $(CORE) --core-name $(CORE_INSTALL_NAME) --bundle $$bundle; done

install: all
	install -d $(DESTDIR)/usr/lib/pie-gpud/drivers $(DESTDIR)$(dir $(CORE_INSTALL_NAME))
	install -m 755 $(CORE) $(DESTDIR)$(CORE_INSTALL_NAME)
	install -m 755 $(BUNDLES) $(DESTDIR)/usr/lib/pie-gpud/drivers/
	install -d $(DESTDIR)/usr/share/doc/piegpu-core
	install -m 644 README.md GPU-PROTOCOL.md KERNEL-REQUIREMENTS.md VENDOR.md ACKNOWLEDGEMENTS.md $(DESTDIR)/usr/share/doc/piegpu-core/

clean:
	rm -rf $(BUILD) $(CORE) $(BUNDLES)

-include $(ALL_OBJS:.o=.d)
.PHONY: all install check check-symbols check-bundle clean
