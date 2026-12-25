# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at https://mozilla.org/MPL/2.0/.
#
# Authors:
#	Nyabsi <nyabsi@sovellus.cc>
#	Ronald Burns <github@ronaldburns.dev>

# make               build/firmware.elf, .bin and .fw (Watchman firmware format)
# make BOARD_TYPE=x  the same for another board, into build-x/; the board is
#                    include/board/board_x.h and src/board/board_x.c
# make FEATURE_OPENHOUSE=1
#                    the same with what only openhouse uses, into build-x-openhouse/
# make clean
# make format
# make check-format

BOARD_TYPE ?= tl448k6d

OUT ?= build$(if $(filter tl448k6d,$(BOARD_TYPE)),,-$(BOARD_TYPE))$(if $(FEATURE_OPENHOUSE),-openhouse)

CC      := clang
OBJCOPY := llvm-objcopy
SIZE    := llvm-size

TOOLCHAIN := $(abspath $(dir $(shell command -v $(CC)))..)

ASF   := sdk/asf-3.29.0
RTOS  := thirdparty/freertos-9.0.0/Source
UZLIB := thirdparty/uzlib-2.9.5/src


# ---- Sources ----

OURS := $(sort $(shell find src -name "*.c" -not -path "src/board/*")) \
	src/board/board_$(BOARD_TYPE).c

ASF_SRCS := \
	common/services/delay/sam/cycle_counter.c \
	common/services/usb/class/hid/device/udi_hid.c \
	common/services/usb/udc/udc.c \
	common/utils/interrupt/interrupt_sam_nvic.c \
	sam/drivers/efc/efc.c \
	sam/drivers/flexcom/flexcom.c \
	sam/drivers/matrix/matrix.c \
	sam/drivers/pmc/pmc.c \
	sam/drivers/pmc/sleep.c \
	sam/drivers/tc/tc.c \
	sam/drivers/udp/udp_device.c \
	sam/drivers/usart/usart.c \
	sam/drivers/wdt/wdt.c \
	sam/services/flash_efc/flash_efc.c \
	sam/utils/cmsis/samg/samg55/source/templates/system_samg55.c

RTOS_SRCS := \
	event_groups.c \
	list.c \
	queue.c \
	tasks.c \
	timers.c \
	portable/GCC/ARM_CM4F/port.c

UZLIB_SRCS := \
	adler32.c \
	crc32.c \
	tinflate.c \
	tinfzlib.c

SRCS := $(OURS) \
	$(addprefix $(ASF)/,$(ASF_SRCS)) \
	$(addprefix $(RTOS)/,$(RTOS_SRCS)) \
	$(addprefix $(UZLIB)/,$(UZLIB_SRCS))

OBJS := $(addprefix $(OUT)/,$(notdir $(SRCS:.c=.o)))

vpath %.c $(sort $(dir $(SRCS)))


# ---- Include paths ----

ASF_INC := \
	common/boards \
	common/boards/user_board \
	common/services/clock \
	common/services/delay \
	common/services/delay/sam \
	common/services/ioport \
	common/services/sleepmgr \
	common/services/usb \
	common/services/usb/class/hid \
	common/services/usb/class/hid/device \
	common/services/usb/udc \
	common/utils \
	sam/drivers/efc \
	sam/drivers/flexcom \
	sam/drivers/matrix \
	sam/drivers/pdc \
	sam/drivers/pio \
	sam/drivers/pmc \
	sam/drivers/supc \
	sam/drivers/tc \
	sam/drivers/udp \
	sam/drivers/usart \
	sam/drivers/wdt \
	sam/services/flash_efc \
	sam/utils \
	sam/utils/cmsis/samg/samg55/include \
	sam/utils/cmsis/samg/samg55/source/templates \
	sam/utils/fpu \
	sam/utils/header_files \
	sam/utils/preprocessor

INC := \
	conf \
	$(sort $(shell find include -type d)) \
	$(OUT)/cmsis \
	$(UZLIB) \
	thirdparty/json.h \
	$(RTOS)/include \
	$(RTOS)/portable/GCC/ARM_CM4F \
	$(addprefix $(ASF)/,$(ASF_INC))


# ---- Flags ----

CPU := --target=arm-none-eabi -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard

CFLAGS  := $(CPU) -std=gnu11 -Os -g -ffile-prefix-map=$(CURDIR)=. -ffile-prefix-map=$(TOOLCHAIN)=toolchain -ffunction-sections -fdata-sections -fno-builtin \
	   -D__SAMG55G19__ -DBOARD=USER_BOARD -DBOARD_HEADER='"board_$(BOARD_TYPE).h"' $(addprefix -I,$(INC)) \
	   $(if $(FEATURE_OPENHOUSE),-DFEATURE_OPENHOUSE)
LDFLAGS := $(CPU) -nostartfiles -T linker.ld -Wl,--gc-sections,--nmagic

$(OUT)/sob.o: CFLAGS += -ffp-contract=off # This ensures that the arithmetics stay consistent
$(OUT)/system_samg55.o: CFLAGS += -DSystemInit=asf_SystemInit
$(OUT)/identity.o: CFLAGS += -DBUILD_TIME=$(or $(SOURCE_DATE_EPOCH),$(shell date +%s))u

$(addprefix $(OUT)/,$(notdir $(OURS:.c=.o))): CFLAGS += -Wall -Wextra

# ---- Rules ----

all: $(OUT)/firmware.fw

$(OUT)/firmware.fw: $(OUT)/firmware.bin scripts/pack_firmware.py
	python3 -I scripts/pack_firmware.py $< $@

$(OUT)/firmware.bin: $(OUT)/firmware.elf
	$(OBJCOPY) -O binary $< $@
	$(SIZE) $<

$(OUT)/firmware.elf: $(OBJS) linker.ld
	$(CC) $(LDFLAGS) -o $@ $(OBJS)

$(OUT)/%.o: %.c Makefile | $(OUT)/cmsis/.done
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<

# clang rejects vfpcc, so we patch it here.
$(OUT)/cmsis/.done:
	mkdir -p $(@D)
	cp $(ASF)/thirdparty/CMSIS/Include/*.h $(@D)/
	sed -i 's/ : "vfpcc"//' $(@D)/core_cmFunc.h
	touch $@

clean:
	rm -rf $(OUT)

FORMATTED := $(shell find src include -name "*.[ch]")

format:
	clang-format -i --style=file $(FORMATTED)

check-format:
	@clang-format --dry-run --Werror --style=file $(FORMATTED)
	@echo "check-format: all fine"

.PHONY: all clean format check-format

-include $(OBJS:.o=.d)
