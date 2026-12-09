# -----------------------------------------------------------------------------
# CH32V203C6T6 bring-up 固件
#
#   make          -> build/ch32v203_led.{elf,bin,hex,map} + 段大小
#   make size
#   make clean
#
# 工具链: riscv64-unknown-elf-gcc (bare metal newlib)
#   apt install gcc-riscv64-unknown-elf binutils-riscv64-unknown-elf
# -----------------------------------------------------------------------------

# 两个独立固件，用 APP 选择：
#   make            -> ch32v203_led.bin  转轮控制（CAN 主站 + 状态机）
#   make APP=simple -> ch32v203_io.bin   极简 IO 联动（DI1 反相到 DO1）
APP ?= control

ifeq ($(APP),simple)
TARGET   := ch32v203_io
MAIN_SRC := src/simple.c
APP_SRCS :=
else ifeq ($(APP),uart2)
TARGET   := ch32v203_uart2
MAIN_SRC := src/uart2_test.c
APP_SRCS :=
else ifeq ($(APP),do3)
TARGET   := ch32v203_do3
MAIN_SRC := src/do3_test.c
APP_SRCS :=
else ifeq ($(APP),rs485)
TARGET   := ch32v203_485
MAIN_SRC := src/rs485_test.c
APP_SRCS :=
else
TARGET   := ch32v203_led
MAIN_SRC := src/main.c
APP_SRCS := src/pwm.c src/fx.c src/fx_tables.c src/control.c
endif

BUILD_DIR := build

CROSS   := riscv64-unknown-elf-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
OBJDUMP := $(CROSS)objdump
SIZE    := $(CROSS)size

# CH32V203 = RV32IMAC；GCC>=13 需显式声明 Zicsr / Zifencei（core_riscv.h 里有 fence.i）
ARCH      := -march=rv32imac_zicsr_zifencei -mabi=ilp32

# -ffreestanding / -fno-builtin 必须留着：否则 GCC 会把 memset/strlen 这类循环
# 优化成对 memset/strlen 的调用，而这两个符号正是我们自己实现的 -> 无限递归爆栈
CFLAGS    := $(ARCH) -Os -g3 -std=gnu11 -Wall -Wextra -ffreestanding -fno-builtin \
             -ffunction-sections -fdata-sections -fno-common \
             -Isrc -Isrc/inc -Isdk/inc
ASFLAGS   := $(ARCH) -g3 -Isrc -Isrc/inc -Isdk/inc

LDSCRIPT  := ld/ch32v203c6.ld
LDFLAGS   := $(ARCH) -T $(LDSCRIPT) -nostartfiles -nostdlib \
             -Wl,--gc-sections -Wl,--no-warn-rwx-segments \
             -Wl,-Map=$(BUILD_DIR)/$(TARGET).map -Wl,--print-memory-usage
LDLIBS    := -lgcc

SRCS_C := $(MAIN_SRC) src/board.c src/util.c $(APP_SRCS) \
          src/clocks.c sdk/src/core_riscv.c \
          sdk/src/ch32v20x_rcc.c sdk/src/ch32v20x_gpio.c sdk/src/ch32v20x_usart.c \
          sdk/src/ch32v20x_adc.c sdk/src/ch32v20x_can.c sdk/src/ch32v20x_misc.c \
          sdk/src/ch32v20x_flash.c sdk/src/ch32v20x_exti.c
SRCS_S := src/startup_ch32v203.S

# 启动代码放最前：.init/.vector/handle_reset 紧贴 0x00000000，
# 不会被排到镜像尾部（否则跳转到高地址一旦出问题就是整机静默）
OBJS   := $(patsubst %.S,$(BUILD_DIR)/%.o,$(SRCS_S)) \
          $(patsubst %.c,$(BUILD_DIR)/%.o,$(SRCS_C))
DEPS   := $(OBJS:.o=.d)

ELF := $(BUILD_DIR)/$(TARGET).elf
BIN := $(BUILD_DIR)/$(TARGET).bin
HEX := $(BUILD_DIR)/$(TARGET).hex

.PHONY: all clean size

all: $(ELF) $(BIN) $(HEX) size

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD_DIR)/%.o: %.S
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -c $< -o $@

$(ELF): $(OBJS) $(LDSCRIPT)
	$(CC) $(OBJS) $(LDFLAGS) $(LDLIBS) -o $@

$(BIN): $(ELF)
	$(OBJCOPY) -O binary $< $@

$(HEX): $(ELF)
	$(OBJCOPY) -O ihex $< $@

size: $(ELF)
	@echo
	$(SIZE) $(ELF)

clean:
	rm -rf $(BUILD_DIR)

-include $(DEPS)

# -----------------------------------------------------------------------------
# PC 端灯效预览：把 src/fx.c 原样编译到主机上跑一遍，把四路亮度画成 PNG。
# 因为跑的是同一份代码，图里看到的就是板子上会发生的。
#   make preview -> build/show.png
# 需要主机 gcc（apt install gcc）和 node。
# -----------------------------------------------------------------------------
HOSTCC  ?= gcc
NODE    ?= node

.PHONY: preview
preview: $(BUILD_DIR)
	$(HOSTCC) -O2 -Wall -Wextra -Isrc/inc -o $(BUILD_DIR)/preview \
	    tools/preview.c src/fx.c src/fx_tables.c
	$(BUILD_DIR)/preview 22000 > $(BUILD_DIR)/frames.bin
	$(NODE) tools/preview.mjs $(BUILD_DIR)/frames.bin $(BUILD_DIR)/show.png 0 22000 4
