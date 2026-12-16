ARCH ?= $(shell uname -m)

# Compiler & Linker auto-selection (supports both <arch>-elf-gcc and <arch>-linux-gnu-gcc)
CROSS_PREFIX := $(shell \
	if command -v $(ARCH)-elf-gcc >/dev/null 2>&1; then echo "$(ARCH)-elf-"; \
	elif command -v $(ARCH)-linux-gnu-gcc >/dev/null 2>&1; then echo "$(ARCH)-linux-gnu-"; \
	elif [ "$(ARCH)" = "x86_64" ] && command -v gcc >/dev/null 2>&1; then echo ""; \
	else echo "$(ARCH)-elf-"; fi)

CC := $(CROSS_PREFIX)gcc
AS := $(CROSS_PREFIX)gcc
LD := $(CROSS_PREFIX)ld

BUILD_DIR := build/$(ARCH)
TARGET    := $(BUILD_DIR)/kernel.elf

CFLAGS := -ffreestanding -nostdlib -nostdinc -fno-builtin -fno-stack-protector \
          -fno-pic -fno-pie -O2 -w \
          -Iarch/$(ARCH) -Isrc/include -Iinclude -Iinternal -Ikernel -Dhidden="__attribute__((__visibility__(\"hidden\")))" -Dweak="__attribute__((__weak__))"

ASFLAGS := -ffreestanding -nostdlib -nostdinc -Iarch/$(ARCH)

LDFLAGS := -T arch/$(ARCH)/linker.ld -nostdlib -z max-page-size=0x1000

# Architecture-specific compiler & QEMU flags
ifeq ($(ARCH),x86_64)
    CFLAGS  += -m64 -mno-red-zone -mcmodel=kernel
    QEMU    := qemu-system-x86_64 -serial stdio -display default -device ramfb -device virtio-keyboard-device -device virtio-tablet-device -netdev user,id=net0 -device virtio-net-device,netdev=net0 -drive file=disk.img,format=raw
else ifeq ($(ARCH),i386)
    CFLAGS  += -m32
    QEMU    := qemu-system-i386 -serial stdio -display default -device ramfb -device virtio-keyboard-device -device virtio-tablet-device -netdev user,id=net0 -device virtio-net-device,netdev=net0
else ifeq ($(ARCH),aarch64)
    
    QEMU    := qemu-system-aarch64 -rtc base=localtime -M virt -cpu cortex-a72 -serial stdio -display default -device ramfb -device virtio-keyboard-device -device virtio-tablet-device -netdev user,id=net0 -device virtio-net-device,netdev=net0 -drive file=disk.img,if=none,format=raw,id=hd0 -device virtio-blk-device,drive=hd0 -audiodev alsa,id=snd0 -device AC97,audiodev=snd0 -device loader,file=$(TARGET),cpu-num=0
else ifeq ($(ARCH),arm)
    QEMU    := qemu-system-arm -M virt -serial stdio -display default -device ramfb -device virtio-keyboard-device -device virtio-tablet-device -netdev user,id=net0 -device virtio-net-device,netdev=net0
else ifeq ($(ARCH),riscv64)
    CFLAGS  += -mcmodel=medany
    QEMU    := qemu-system-riscv64 -M virt -serial stdio -display default -device ramfb -device virtio-keyboard-device -device virtio-tablet-device -netdev user,id=net0 -device virtio-net-device,netdev=net0 -drive file=disk.img,if=none,format=raw,id=hd0 -device virtio-blk-device,drive=hd0 -audiodev alsa,id=snd0 -device AC97,audiodev=snd0
else ifeq ($(ARCH),riscv32)
    CFLAGS  += -mcmodel=medany
    QEMU    := qemu-system-riscv32 -M virt -serial stdio -display default -device ramfb -device virtio-keyboard-device -device virtio-tablet-device -netdev user,id=net0 -device virtio-net-device,netdev=net0
endif

# Source & Object Discovery
BOOT_SRC    := $(wildcard arch/$(ARCH)/*.S)
LIBC_SRCS   := $(shell find src -name '*.c' 2>/dev/null)
KERNEL_SRCS := $(wildcard kernel/*.c icons/*.c sound/*.c drivers/*.c apps/*.c terminal/*.c)

BOOT_OBJ    := $(patsubst %.S,$(BUILD_DIR)/%.o,$(BOOT_SRC))
LIBC_OBJS   := $(patsubst %.c,$(BUILD_DIR)/%.o,$(LIBC_SRCS))
KERNEL_OBJS := $(patsubst %.c,$(BUILD_DIR)/%.o,$(KERNEL_SRCS))
ALL_OBJS    := $(BOOT_OBJ) $(LIBC_OBJS) $(KERNEL_OBJS)

.PHONY: all clean run

all: $(TARGET)

$(TARGET): $(ALL_OBJS) arch/$(ARCH)/linker.ld
	@mkdir -p $(dir $@)
	$(LD) $(LDFLAGS) $(ALL_OBJS) $(shell $(CC) $(CFLAGS) -print-libgcc-file-name) -o $@
	@echo "Built $(TARGET) successfully!"

$(BUILD_DIR)/%.o: %.S
	@mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

run: $(TARGET)
	$(if $(filter aarch64,$(ARCH)),$(QEMU),$(QEMU) -kernel $(TARGET))

clean:
	rm -rf build
