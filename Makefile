SHELL := /bin/bash
.DEFAULT_GOAL := all

include config.mk

STAGE1_SRC  := boot/stage1/stage1.asm
STAGE2_SRC  := boot/stage2/entry.asm
STAGE2_DEPS := $(wildcard boot/stage2/*.asm) include/boot_offsets.inc

STAGE3_CSRCS := boot/stage3/main.c fs/ext2.c lib/string.c lib/kio.c
STAGE3_ASMS  := boot/stage3/entry.asm
STAGE3_LD    := linker/stage3.ld

KERNEL_CSRCS := kernel/main.c kernel/fb.c kernel/panic.c \
                kernel/console.c kernel/tty.c kernel/disk.c \
                kernel/input.c \
                kernel/arch/x86_64/gdt.c kernel/arch/x86_64/idt.c \
                kernel/arch/x86_64/irq.c kernel/arch/x86_64/cpu.c \
                kernel/mm/pmm.c kernel/mm/vmm.c kernel/mm/heap.c \
                kernel/mm/usercopy.c \
                kernel/fs/ramdisk.c kernel/fs/vfs.c kernel/fs/devfs.c kernel/fs/pipe.c fs/ext2.c \
                kernel/fs/shm.c kernel/fs/pty.c fs/ext2_write.c fs/partition.c \
                kernel/exec/loader.c kernel/sched/process.c kernel/syscall/syscall.c kernel/idle.c \
                kernel/random.c \
                kernel/net/net.c kernel/net/tcp.c kernel/net/socket.c \
                kernel/net/dhcp.c kernel/net/dns.c \
                drivers/pic.c drivers/pit.c drivers/ps2.c drivers/mouse.c drivers/serial.c \
                drivers/time/rtc.c drivers/acpi.c drivers/pci.c drivers/ahci.c \
                drivers/pata.c drivers/e1000.c \
                lib/string.c lib/kio.c
KERNEL_ASMS  := kernel/arch/x86_64/entry.asm \
                kernel/arch/x86_64/gdt_flush.asm \
                kernel/arch/x86_64/user.asm \
                kernel/arch/x86_64/syscall.asm \
                kernel/arch/x86_64/isr.asm
KERNEL_LD    := linker/kernel.ld

UEFI_CC     ?= clang
UEFI_LD     ?= lld-link
UEFI_MKFS   ?= mkfs.fat
UEFI_MMD    ?= mmd
UEFI_MCOPY  ?= mcopy

UEFI_CFLAGS := --target=x86_64-pc-win32 -std=gnu11 -O2 -g \
               -ffreestanding -fno-stack-protector -mno-stack-arg-probe \
               -fno-builtin -mno-sse -mno-mmx -mno-80387 -mno-avx \
               -Wall -Wextra -Werror=return-type -Iinclude -Ifs -Iboot/uefi

UEFI_CSRCS := boot/uefi/main.c boot/uefi/font8x16.c fs/ext2.c \
              lib/string.c lib/kio.c
UEFI_OBJS  := $(patsubst %.c,$(BUILD)/uefi/obj/%.o,$(UEFI_CSRCS))
UEFI_EFI   := $(BUILD)/uefi/BOOTX64.EFI
EFI_IMAGE  := $(BUILD)/efi.img

STAGE2_BIN      := $(BUILD)/boot/stage2.bin
STAGE2_TEST     := $(BUILD)/test/stage2.bin
STAGE3_ELF      := $(BUILD)/stage3/stage3.elf
STAGE3_BIN      := $(BUILD)/boot/stage3.bin
BOOT_IMAGE      := $(BUILD)/boot/boot.img
TEST_IMAGE      := $(BUILD)/test/boot.img
KERNEL_ELF      := $(BUILD)/kernel.elf
KERNEL_TEST_ELF := $(BUILD)/test/kernel.elf
USER_INIT_ELF   := $(BUILD)/user/init.elf
USER_ECHO_ELF   := $(BUILD)/user/echo.elf
USER_SH_ELF     := $(BUILD)/user/sh.elf
USER_CAT_ELF    := $(BUILD)/user/cat.elf
USER_UNAME_ELF  := $(BUILD)/user/uname.elf
USER_LS_ELF     := $(BUILD)/user/ls.elf
USER_WC_ELF     := $(BUILD)/user/wc.elf
USER_PS_ELF     := $(BUILD)/user/ps.elf
USER_SLEEP_ELF  := $(BUILD)/user/sleep.elf
USER_KILL_ELF   := $(BUILD)/user/kill.elf
USER_HEAD_ELF   := $(BUILD)/user/head.elf
USER_CLEAR_ELF  := $(BUILD)/user/clear.elf
USER_PWD_ELF    := $(BUILD)/user/pwd.elf
USER_POWEROFF_ELF := $(BUILD)/user/poweroff.elf
USER_MKDIR_ELF  := $(BUILD)/user/mkdir.elf
USER_RM_ELF     := $(BUILD)/user/rm.elf
USER_TOUCH_ELF  := $(BUILD)/user/touch.elf
USER_SYNC_ELF   := $(BUILD)/user/sync.elf
USER_IPCTEST_ELF := $(BUILD)/user/ipctest.elf
USER_PING_ELF    := $(BUILD)/user/ping.elf
USER_WGET_ELF    := $(BUILD)/user/wget.elf
USER_CURL_ELF    := $(BUILD)/user/curl.elf
USER_INSTALL_BROWSER_ELF := $(BUILD)/user/install-browser.elf
USER_INSTALL_DOOM_ELF := $(BUILD)/user/install-doom.elf
USER_TCPTEST_ELF := $(BUILD)/user/tcptest.elf
USER_BROWSE_ELF := $(BUILD)/user/browse.elf
USER_FPUTEST_ELF := $(BUILD)/user/fputest.elf
USER_NSTEST_ELF := $(BUILD)/user/nstest.elf
USER_NSRENDER_ELF := $(BUILD)/user/nsrender.elf
USER_MEMTEST_ELF := $(BUILD)/user/memtest.elf
USER_WM_ELF     := $(BUILD)/user/wm.elf
USER_TERM_ELF   := $(BUILD)/user/term.elf
USER_ABOUT_ELF  := $(BUILD)/user/about.elf
USER_FILES_ELF  := $(BUILD)/user/files.elf
USER_EDIT_ELF   := $(BUILD)/user/edit.elf
USER_CALC_ELF   := $(BUILD)/user/calc.elf
USER_SETTINGS_ELF := $(BUILD)/user/settings.elf
USER_BIN_DIR    := $(BUILD)/user/bin
BROWSER_PKG_DIR := $(BUILD)/pkg
BROWSER_PKG     := $(BROWSER_PKG_DIR)/browser

DOOM_DIR     := third_party/doomgeneric
DOOM_SRCS    := $(filter-out $(DOOM_DIR)/i_allegromusic.c \
                 $(DOOM_DIR)/i_allegrosound.c $(DOOM_DIR)/i_sdlmusic.c \
                 $(DOOM_DIR)/i_sdlsound.c,$(wildcard $(DOOM_DIR)/*.c))
DOOM_OBJS    := $(patsubst $(DOOM_DIR)/%.c,$(BUILD)/user/obj/$(DOOM_DIR)/%.o,$(DOOM_SRCS))
DOOM_APP     := $(BUILD)/user/doom.elf
DOOM_MATH    := $(BUILD)/user/obj/libc/src/math.o
DOOM_PKG     := $(BUILD)/pkg/doom

FREEDOOM_URL    := https://github.com/freedoom/freedoom/releases/download/v0.13.0/freedoom-0.13.0.zip
FREEDOOM_SHA256 := 3f9b264f3e3ce503b4fb7f6bdcb1f419d93c7b546f4df3e874dd878db9688f59
FREEDOOM_ZIP    := $(BUILD)/freedoom.zip
FREEDOOM_WAD    := $(BUILD)/freedoom1.wad

USER_LIBC_SRCS  := libc/src/string.c libc/src/stdlib.c libc/src/stdio.c \
                   libc/src/unistd.c libc/src/ctype.c libc/src/errno.c \
                   libc/src/time.c
USER_LIBC_OBJS  := $(patsubst %.c,$(BUILD)/user/obj/%.o,$(USER_LIBC_SRCS))
USER_GUI_OBJS   := $(BUILD)/user/obj/user/libgui/gui.o \
                   $(BUILD)/user/obj/boot/uefi/font8x16.o
ROOTFS          := $(BUILD)/rootfs.ext2
ROOTFS_TEST     := $(BUILD)/test/rootfs.ext2
ISO             := $(BUILD)/os.iso
TEST_ISO        := $(BUILD)/test/os.iso
WALLPAPER_PNG   := assets/wallpaper.png
WALLPAPER       := $(BUILD)/default.wall
ICON_PNGS       := assets/icons/terminal.png assets/icons/files.png \
                   assets/icons/edit.png assets/icons/calc.png \
                   assets/icons/settings.png assets/icons/about.png \
                   assets/icons/menu.png assets/icons/browser.png \
                   assets/icons/doom.png
ICONS           := $(BUILD)/zenku.icons

STAGE3_OBJS := $(patsubst %.c,$(BUILD)/stage3/obj/%.o,$(STAGE3_CSRCS)) \
               $(patsubst %.asm,$(BUILD)/stage3/obj/%.o,$(STAGE3_ASMS))
KERNEL_OBJS := $(patsubst %.c,$(BUILD)/kernel/obj/%.o,$(KERNEL_CSRCS)) \
               $(patsubst %.asm,$(BUILD)/kernel/obj/%.o,$(KERNEL_ASMS))
KERNEL_TEST_OBJS := $(patsubst %.c,$(BUILD)/kernel-test/obj/%.o,$(KERNEL_CSRCS)) \
                    $(patsubst %.asm,$(BUILD)/kernel-test/obj/%.o,$(KERNEL_ASMS))

.PHONY: all iso run run-browser debug test test-input test-serial test-fs test-user test-proc test-sh test-wm test-uefi test-net test-fpu test-netsurf test-netsurf-render nsrender test-mem test-install test-host netsurf-fbtk netsurf-core netsurf check check-link ci test-faults fault-test test-disk test-disk-ahci test-disk-pata test-disk-gpt test-disk-faults clean distclean doctor size layout layout-test help boot toolchain stage3 kernel rootfs uefi browser-pkg

all: iso

# ---------------------------------------------------------------------------
# Directories
# ---------------------------------------------------------------------------
$(BUILD)/dirs:
	@mkdir -p $(BUILD)/boot $(BUILD)/test $(BUILD)/obj $(BUILD)/iso
	@touch $@

# ---------------------------------------------------------------------------
# Bootloader: 2 KiB stage1 + stage2 payload
# ---------------------------------------------------------------------------
boot: $(BOOT_IMAGE)

$(STAGE2_BIN): $(STAGE2_DEPS) | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(NASM) -f bin -Ox -I. -o $@ $(STAGE2_SRC)

$(STAGE2_TEST): $(STAGE2_DEPS) | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(NASM) -f bin -Ox -I. -dTEST_EXIT -o $@ $(STAGE2_SRC)

$(BOOT_IMAGE): $(STAGE1_SRC) $(STAGE2_BIN) scripts/build-boot.sh | $(BUILD)/dirs
	scripts/build-boot.sh $(STAGE1_SRC) $(STAGE2_BIN) $@

$(TEST_IMAGE): $(STAGE1_SRC) $(STAGE2_TEST) scripts/build-boot.sh | $(BUILD)/dirs
	scripts/build-boot.sh $(STAGE1_SRC) $(STAGE2_TEST) $@ -dTEST_EXIT

# ---------------------------------------------------------------------------
# Stage3: 64-bit C ext2 + ELF64 loader
# ---------------------------------------------------------------------------
stage3: $(STAGE3_BIN)

$(BUILD)/stage3/obj/%.o: %.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(STAGE3_CFLAGS) -c -o $@ $<

$(BUILD)/stage3/obj/%.o: %.asm | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(NASM) -f elf64 -o $@ $<

$(STAGE3_ELF): $(STAGE3_OBJS) $(STAGE3_LD)
	$(LD) -m elf_x86_64 -T $(STAGE3_LD) -o $@ $(STAGE3_OBJS)

$(STAGE3_BIN): $(STAGE3_ELF)
	$(OBJCOPY) -O binary $< $@
	@size=$$(stat -c%s $@); limit=$$((0x40000)); \
	if [ $$size -gt $$limit ]; then \
		echo "error: stage3.bin is $$size bytes (limit $$limit)" >&2; \
		exit 1; \
	fi

# ---------------------------------------------------------------------------
# UEFI: PE32+ application loaded by firmware, uses the same kernel ABI
# ---------------------------------------------------------------------------
uefi: $(UEFI_EFI)

$(BUILD)/uefi/obj/%.o: %.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(UEFI_CC) $(UEFI_CFLAGS) -c -o $@ $<

$(UEFI_EFI): $(UEFI_OBJS)
	@mkdir -p $(dir $@)
	$(UEFI_LD) /nologo /subsystem:efi_application /entry:efi_main \
		/nodefaultlib /out:$@ $(UEFI_OBJS)

$(EFI_IMAGE): $(UEFI_EFI) $(ROOTFS) scripts/mkefi.sh | $(BUILD)/dirs
	scripts/mkefi.sh $(UEFI_EFI) $(ROOTFS) $@

# ---------------------------------------------------------------------------
# Kernel: higher half at 0xFFFFFFFF80000000, LMA 0x00200000
# ---------------------------------------------------------------------------
kernel: $(KERNEL_ELF)

$(BUILD)/kernel/obj/%.o: %.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(KERNEL_CFLAGS) -c -o $@ $<

$(BUILD)/kernel/obj/%.o: %.asm | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(NASM) -f elf64 -o $@ $<

$(KERNEL_ELF): $(KERNEL_OBJS) $(KERNEL_LD)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T $(KERNEL_LD) -o $@ $(KERNEL_OBJS)

$(BUILD)/kernel-test/obj/%.o: %.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(KERNEL_CFLAGS) -DTEST_EXIT -c -o $@ $<

$(BUILD)/kernel-test/obj/%.o: %.asm | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(NASM) -f elf64 -DTEST_EXIT -o $@ $<

$(KERNEL_TEST_ELF): $(KERNEL_TEST_OBJS) $(KERNEL_LD)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T $(KERNEL_LD) -o $@ $(KERNEL_TEST_OBJS)

# ---------------------------------------------------------------------------
# Fault-injection kernels: one build per exception vector, used by
# `make test-faults` to prove the IDT/panic path is readable.
# ---------------------------------------------------------------------------
FAULT_N   ?= 0
FAULT_DIR := $(BUILD)/fault/$(FAULT_N)
FAULT_OBJS := $(patsubst %.c,$(FAULT_DIR)/obj/%.o,$(KERNEL_CSRCS)) \
              $(patsubst %.asm,$(FAULT_DIR)/obj/%.o,$(KERNEL_ASMS))
FAULT_KERNEL := $(FAULT_DIR)/kernel.elf
FAULT_ROOTFS := $(FAULT_DIR)/rootfs.ext2
FAULT_ISO    := $(FAULT_DIR)/os.iso

$(FAULT_DIR)/obj/%.o: %.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(KERNEL_CFLAGS) -DFAULT_TEST=$(FAULT_N) -c -o $@ $<

$(FAULT_DIR)/obj/%.o: %.asm | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(NASM) -f elf64 -DFAULT_TEST=$(FAULT_N) -o $@ $<

$(FAULT_KERNEL): $(FAULT_OBJS) $(KERNEL_LD)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T $(KERNEL_LD) -o $@ $(FAULT_OBJS)

$(FAULT_ROOTFS): $(FAULT_KERNEL) scripts/mkrootfs.sh | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	scripts/mkrootfs.sh $(FAULT_KERNEL) $@

$(FAULT_ISO): $(BOOT_IMAGE) $(STAGE3_BIN) $(FAULT_ROOTFS) scripts/mkiso.sh
	scripts/mkiso.sh $(BOOT_IMAGE) $@ $(STAGE3_BIN) $(FAULT_ROOTFS)

fault-test: $(FAULT_ISO)
	QEMU=$(QEMU) scripts/run-fault-test.sh $(FAULT_ISO) $(FAULT_N)

test-faults:
	@set -e; for n in 0 1 2 3; do \
		$(MAKE) --no-print-directory fault-test FAULT_N=$$n; \
	done

# ---------------------------------------------------------------------------
# Root filesystem images
# ---------------------------------------------------------------------------
rootfs: $(ROOTFS)

$(BUILD)/user/obj/%.o: %.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c -o $@ $<

$(BUILD)/user/obj/%.o: %.asm | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(NASM) -f elf64 -o $@ $<

# ---------------------------------------------------------------------------
# BearSSL: compiled into user space. The OS-seeding autodetection is turned
# off (see BEARSSL_CFLAGS); user-space crypto gets entropy from SYS_getrandom.
# ---------------------------------------------------------------------------
BEARSSL_SRCS := $(shell find third_party/bearssl/src -name '*.c' | sort)
BEARSSL_OBJS := $(patsubst %.c,$(BUILD)/user/obj/%.o,$(BEARSSL_SRCS))

$(BUILD)/user/obj/third_party/bearssl/%.o: third_party/bearssl/%.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(BEARSSL_CFLAGS) -c -o $@ $<

USER_NET_OBJS := $(BUILD)/user/obj/user/net/tls.o \
                 $(BUILD)/user/obj/user/net/fetch.o \
                 $(BUILD)/user/obj/user/net/trust_anchors.o

# ---------------------------------------------------------------------------
# NetSurf support libraries (vendored). Each library is compiled with only the
# include paths it needs: libparserutils and libcss both ship a
# "utils/utils.h", so their private src directories must not be mixed.
# The generated charset/property/element tables are committed under
# third_party/netsurf (see third_party/netsurf/README.md).
# ---------------------------------------------------------------------------
NS_DIR := third_party/netsurf
NS_CFLAGS := -std=gnu11 -O2 -g -Wall -Wextra -ffreestanding -fno-pie \
             -fno-stack-protector -fno-builtin -mno-avx \
             -Ilibc/include -Iinclude -DWITHOUT_ICONV_FILTER -DNDEBUG \
             -D_ALIGNED=

NS_WAPC_INC := -I$(NS_DIR)/libwapcaplet/include
NS_PU_INC   := $(NS_WAPC_INC) -I$(NS_DIR)/libparserutils/include \
               -I$(NS_DIR)/libparserutils/src
NS_HB_INC   := $(NS_WAPC_INC) -I$(NS_DIR)/libparserutils/include \
               -I$(NS_DIR)/libhubbub/include -I$(NS_DIR)/libhubbub/src
NS_CSS_INC  := $(NS_WAPC_INC) -I$(NS_DIR)/libparserutils/include \
               -I$(NS_DIR)/libcss/include -I$(NS_DIR)/libcss/src
NS_DOM_INC  := $(NS_WAPC_INC) -I$(NS_DIR)/libparserutils/include \
               -I$(NS_DIR)/libhubbub/include -I$(NS_DIR)/libcss/include \
               -I$(NS_DIR)/libdom/include -I$(NS_DIR)/libdom/src \
               -I$(NS_DIR)/libdom/bindings/hubbub

NS_WAPC_SRCS := $(shell find $(NS_DIR)/libwapcaplet/src -name '*.c' | sort)
NS_PU_SRCS   := $(shell find $(NS_DIR)/libparserutils/src -name '*.c' | sort)
NS_HB_SRCS   := $(shell find $(NS_DIR)/libhubbub/src -name '*.c' \
                  ! -name 'autogenerated-element-type.c' | sort)
NS_CSS_SRCS  := $(shell find $(NS_DIR)/libcss/src -name '*.c' \
                  ! -name 'css_property_parser_gen.c' | sort)
NS_DOM_SRCS  := $(shell find $(NS_DIR)/libdom/src -name '*.c' | sort) \
                $(NS_DIR)/libdom/bindings/hubbub/parser.c

NS_WAPC_OBJS := $(patsubst %.c,$(BUILD)/netsurf/obj/%.o,$(NS_WAPC_SRCS))
NS_PU_OBJS   := $(patsubst %.c,$(BUILD)/netsurf/obj/%.o,$(NS_PU_SRCS))
NS_HB_OBJS   := $(patsubst %.c,$(BUILD)/netsurf/obj/%.o,$(NS_HB_SRCS))
NS_CSS_OBJS  := $(patsubst %.c,$(BUILD)/netsurf/obj/%.o,$(NS_CSS_SRCS))
NS_DOM_OBJS  := $(patsubst %.c,$(BUILD)/netsurf/obj/%.o,$(NS_DOM_SRCS))
NS_OBJS      := $(NS_WAPC_OBJS) $(NS_PU_OBJS) $(NS_HB_OBJS) \
                $(NS_CSS_OBJS) $(NS_DOM_OBJS)

$(BUILD)/netsurf/obj/$(NS_DIR)/libwapcaplet/%.o: $(NS_DIR)/libwapcaplet/%.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(NS_CFLAGS) $(NS_WAPC_INC) -c -o $@ $<

$(BUILD)/netsurf/obj/$(NS_DIR)/libparserutils/%.o: $(NS_DIR)/libparserutils/%.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(NS_CFLAGS) $(NS_PU_INC) -c -o $@ $<

$(BUILD)/netsurf/obj/$(NS_DIR)/libhubbub/%.o: $(NS_DIR)/libhubbub/%.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(NS_CFLAGS) $(NS_HB_INC) -c -o $@ $<

$(BUILD)/netsurf/obj/$(NS_DIR)/libcss/%.o: $(NS_DIR)/libcss/%.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(NS_CFLAGS) $(NS_CSS_INC) -c -o $@ $<

$(BUILD)/netsurf/obj/$(NS_DIR)/libdom/%.o: $(NS_DIR)/libdom/%.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(NS_CFLAGS) $(NS_DOM_INC) -c -o $@ $<

include third_party/netsurf/netsurf.mk
include third_party/netsurf/fbfront.mk

$(USER_INIT_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/init/init.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/init/init.o $(USER_LIBC_OBJS)

$(USER_ECHO_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/echo.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/echo.o $(USER_LIBC_OBJS)

$(USER_SH_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/sh/sh.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/sh/sh.o $(USER_LIBC_OBJS)

$(USER_CAT_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/cat.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/cat.o $(USER_LIBC_OBJS)

$(USER_UNAME_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/uname.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/uname.o $(USER_LIBC_OBJS)

$(USER_LS_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/ls.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/ls.o $(USER_LIBC_OBJS)

$(USER_WC_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/wc.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/wc.o $(USER_LIBC_OBJS)

$(USER_PS_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/ps.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/ps.o $(USER_LIBC_OBJS)

$(USER_SLEEP_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/sleep.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/sleep.o $(USER_LIBC_OBJS)

$(USER_KILL_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/kill.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/kill.o $(USER_LIBC_OBJS)

$(USER_HEAD_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/head.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/head.o $(USER_LIBC_OBJS)

$(USER_CLEAR_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/clear.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/clear.o $(USER_LIBC_OBJS)

$(USER_PWD_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/pwd.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/pwd.o $(USER_LIBC_OBJS)

$(USER_POWEROFF_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/poweroff.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/poweroff.o $(USER_LIBC_OBJS)

$(USER_MKDIR_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/mkdir.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/mkdir.o $(USER_LIBC_OBJS)

$(USER_RM_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/rm.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/rm.o $(USER_LIBC_OBJS)

$(USER_TOUCH_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/touch.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/touch.o $(USER_LIBC_OBJS)

$(USER_SYNC_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/sync.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/sync.o $(USER_LIBC_OBJS)

$(USER_IPCTEST_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/ipctest.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/ipctest.o $(USER_LIBC_OBJS)

$(USER_PING_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/ping.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/ping.o $(USER_LIBC_OBJS)

$(USER_WGET_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/wget.o $(USER_NET_OBJS) $(BEARSSL_OBJS) user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/wget.o $(USER_NET_OBJS) $(BEARSSL_OBJS) $(USER_LIBC_OBJS)

$(USER_CURL_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/curl.o $(USER_NET_OBJS) $(BEARSSL_OBJS) user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/curl.o $(USER_NET_OBJS) $(BEARSSL_OBJS) $(USER_LIBC_OBJS)

$(USER_INSTALL_BROWSER_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/install-browser.o $(USER_NET_OBJS) $(BEARSSL_OBJS) user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/install-browser.o $(USER_NET_OBJS) $(BEARSSL_OBJS) $(USER_LIBC_OBJS)

$(USER_INSTALL_DOOM_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/install-doom.o $(USER_NET_OBJS) $(BEARSSL_OBJS) user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/install-doom.o $(USER_NET_OBJS) $(BEARSSL_OBJS) $(USER_LIBC_OBJS)

$(USER_TCPTEST_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/tcptest.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/tcptest.o $(USER_LIBC_OBJS)

$(USER_FPUTEST_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/fputest.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/fputest.o $(USER_LIBC_OBJS)

$(USER_NSTEST_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/nstest.o $(BUILD)/user/obj/user/browser/domcss.o $(BUILD)/user/obj/user/browser/layout.o $(NS_OBJS) user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/nstest.o $(BUILD)/user/obj/user/browser/domcss.o $(BUILD)/user/obj/user/browser/layout.o $(NS_OBJS) $(USER_LIBC_OBJS)

$(BUILD)/user/obj/user/coreutils/nstest.o: user/coreutils/nstest.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(NS_DOM_INC) -c -o $@ $<

$(BUILD)/user/obj/user/browser/domcss.o: user/browser/domcss.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(NS_DOM_INC) -c -o $@ $<

$(USER_MEMTEST_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/memtest.o user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/memtest.o $(USER_LIBC_OBJS)

$(USER_BROWSE_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/browse.o $(BUILD)/user/obj/user/browser/htmltext.o $(USER_NET_OBJS) $(BEARSSL_OBJS) user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/coreutils/browse.o $(BUILD)/user/obj/user/browser/htmltext.o $(USER_NET_OBJS) $(BEARSSL_OBJS) $(USER_LIBC_OBJS)

$(BUILD)/user/obj/user/browser/layout.o: user/browser/layout.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(NS_DOM_INC) -c -o $@ $<

$(USER_WM_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/wm/wm.o $(USER_GUI_OBJS) user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/wm/wm.o $(USER_GUI_OBJS) $(USER_LIBC_OBJS)

$(USER_TERM_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/term/term.o $(USER_GUI_OBJS) user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/term/term.o $(USER_GUI_OBJS) $(USER_LIBC_OBJS)

$(USER_ABOUT_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/about/about.o $(USER_GUI_OBJS) user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/about/about.o $(USER_GUI_OBJS) $(USER_LIBC_OBJS)

$(USER_FILES_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/files/files.o $(USER_GUI_OBJS) user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/files/files.o $(USER_GUI_OBJS) $(USER_LIBC_OBJS)

$(USER_EDIT_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/edit/edit.o $(USER_GUI_OBJS) user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/edit/edit.o $(USER_GUI_OBJS) $(USER_LIBC_OBJS)

$(USER_CALC_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/calc/calc.o $(USER_GUI_OBJS) user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/calc/calc.o $(USER_GUI_OBJS) $(USER_LIBC_OBJS)

$(USER_SETTINGS_ELF): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/settings/settings.o $(USER_GUI_OBJS) user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/settings/settings.o $(USER_GUI_OBJS) $(USER_LIBC_OBJS)

$(WALLPAPER): $(WALLPAPER_PNG) scripts/mkwallpaper.py | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	python3 scripts/mkwallpaper.py $< $@

$(ICONS): $(ICON_PNGS) scripts/mkicons.py | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	python3 scripts/mkicons.py $@ $(ICON_PNGS)

$(ROOTFS): $(KERNEL_ELF) $(USER_INIT_ELF) $(USER_ECHO_ELF) $(USER_SH_ELF) \
           $(USER_CAT_ELF) $(USER_UNAME_ELF) $(USER_LS_ELF) $(USER_WC_ELF) \
           $(USER_PS_ELF) $(USER_SLEEP_ELF) $(USER_KILL_ELF) \
           $(USER_HEAD_ELF) $(USER_CLEAR_ELF) $(USER_PWD_ELF) \
           $(USER_POWEROFF_ELF) $(USER_MKDIR_ELF) $(USER_RM_ELF) \
           $(USER_TOUCH_ELF) $(USER_SYNC_ELF) $(USER_IPCTEST_ELF) \
           $(USER_PING_ELF) $(USER_WGET_ELF) $(USER_CURL_ELF) $(USER_INSTALL_BROWSER_ELF) $(USER_INSTALL_DOOM_ELF) $(USER_TCPTEST_ELF) \
           $(USER_BROWSE_ELF) $(USER_FPUTEST_ELF) \
           $(USER_NSTEST_ELF) $(USER_MEMTEST_ELF) \
           $(USER_WM_ELF) $(USER_TERM_ELF) $(USER_ABOUT_ELF) \
           $(USER_FILES_ELF) $(USER_EDIT_ELF) $(USER_CALC_ELF) \
           $(USER_SETTINGS_ELF) \
           $(WALLPAPER) $(ICONS) $(BROWSER_PKG) $(DOOM_PKG) \
           scripts/mkrootfs.sh | $(BUILD)/dirs
	@rm -rf $(USER_BIN_DIR)
	@mkdir -p $(USER_BIN_DIR)
	cp $(USER_ECHO_ELF) $(USER_BIN_DIR)/echo
	cp $(USER_SH_ELF) $(USER_BIN_DIR)/sh
	cp $(USER_CAT_ELF) $(USER_BIN_DIR)/cat
	cp $(USER_UNAME_ELF) $(USER_BIN_DIR)/uname
	cp $(USER_LS_ELF) $(USER_BIN_DIR)/ls
	cp $(USER_WC_ELF) $(USER_BIN_DIR)/wc
	cp $(USER_PS_ELF) $(USER_BIN_DIR)/ps
	cp $(USER_SLEEP_ELF) $(USER_BIN_DIR)/sleep
	cp $(USER_KILL_ELF) $(USER_BIN_DIR)/kill
	cp $(USER_HEAD_ELF) $(USER_BIN_DIR)/head
	cp $(USER_CLEAR_ELF) $(USER_BIN_DIR)/clear
	cp $(USER_PWD_ELF) $(USER_BIN_DIR)/pwd
	cp $(USER_POWEROFF_ELF) $(USER_BIN_DIR)/poweroff
	cp $(USER_MKDIR_ELF) $(USER_BIN_DIR)/mkdir
	cp $(USER_RM_ELF) $(USER_BIN_DIR)/rm
	cp $(USER_TOUCH_ELF) $(USER_BIN_DIR)/touch
	cp $(USER_SYNC_ELF) $(USER_BIN_DIR)/sync
	cp $(USER_IPCTEST_ELF) $(USER_BIN_DIR)/ipctest
	cp $(USER_PING_ELF) $(USER_BIN_DIR)/ping
	cp $(USER_WGET_ELF) $(USER_BIN_DIR)/wget
	cp $(USER_CURL_ELF) $(USER_BIN_DIR)/curl
	cp $(USER_INSTALL_BROWSER_ELF) $(USER_BIN_DIR)/install-browser
	cp $(USER_INSTALL_DOOM_ELF) $(USER_BIN_DIR)/install-doom
	cp $(USER_TCPTEST_ELF) $(USER_BIN_DIR)/tcptest
	cp $(USER_BROWSE_ELF) $(USER_BIN_DIR)/browse
	cp $(USER_FPUTEST_ELF) $(USER_BIN_DIR)/fputest
	cp $(USER_NSTEST_ELF) $(USER_BIN_DIR)/nstest
	cp $(USER_MEMTEST_ELF) $(USER_BIN_DIR)/memtest
	cp $(USER_WM_ELF) $(USER_BIN_DIR)/wm
	cp $(USER_TERM_ELF) $(USER_BIN_DIR)/term
	cp $(USER_ABOUT_ELF) $(USER_BIN_DIR)/about
	cp $(USER_FILES_ELF) $(USER_BIN_DIR)/files
	cp $(USER_EDIT_ELF) $(USER_BIN_DIR)/edit
	cp $(USER_CALC_ELF) $(USER_BIN_DIR)/calc
	cp $(USER_SETTINGS_ELF) $(USER_BIN_DIR)/settings
	@for f in $(USER_BIN_DIR)/*; do \
		$(STRIP) --strip-debug "$$f" 2>/dev/null || true; \
	done
	scripts/mkrootfs.sh $(KERNEL_ELF) $@ 12 $(USER_INIT_ELF) $(USER_BIN_DIR) \
		$(WALLPAPER) $(ICONS) $(BROWSER_PKG) $(DOOM_PKG)

$(ROOTFS_TEST): $(KERNEL_TEST_ELF) scripts/mkrootfs.sh | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	scripts/mkrootfs.sh $(KERNEL_TEST_ELF) $@

# ---------------------------------------------------------------------------
# ISO images
# ---------------------------------------------------------------------------
iso: $(ISO)

$(ISO): $(BOOT_IMAGE) $(STAGE3_BIN) $(ROOTFS) $(EFI_IMAGE) scripts/mkiso.sh
	scripts/mkiso.sh $(BOOT_IMAGE) $(ISO) $(STAGE3_BIN) $(ROOTFS) $(EFI_IMAGE)

$(TEST_ISO): $(TEST_IMAGE) $(STAGE3_BIN) $(ROOTFS_TEST) scripts/mkiso.sh
	scripts/mkiso.sh $(TEST_IMAGE) $(TEST_ISO) $(STAGE3_BIN) $(ROOTFS_TEST)

# ---------------------------------------------------------------------------
# Run / debug / test
# ---------------------------------------------------------------------------
# A writable /data disk, created on demand, so `make run` can install apps.
DATA_IMG := $(BUILD)/data.img

$(DATA_IMG): scripts/mkdataimg.sh | $(BUILD)/dirs
	scripts/mkdataimg.sh $@ 64 ZENKU_DATA mbr

run: $(ISO) $(DATA_IMG)
	$(QEMU) -cdrom $(ISO) $(QEMU_COMMON) -serial stdio $(QEMU_FLAGS) \
		-drive file=$(DATA_IMG),format=raw,if=ide -boot order=d

run-browser: $(ISO) browser-pkg
	QEMU=$(QEMU) scripts/run-browser-demo.sh $(ISO)

debug: $(ISO)
	$(QEMU) -cdrom $(ISO) $(QEMU_COMMON) -serial stdio -s -S $(QEMU_FLAGS)

test: $(TEST_ISO)
	QEMU=$(QEMU) scripts/run-tests.sh $(TEST_ISO)

test-input: $(ISO)
	QEMU=$(QEMU) scripts/run-input-test.sh $(ISO)

test-serial: $(ISO)
	QEMU=$(QEMU) scripts/run-serial-test.sh $(ISO)

test-fs: $(ISO)
	QEMU=$(QEMU) scripts/run-fs-test.sh $(ISO)

test-user: $(ISO)
	QEMU=$(QEMU) scripts/run-user-test.sh $(ISO)

test-proc: $(ISO)
	QEMU=$(QEMU) scripts/run-proc-test.sh $(ISO)

test-sh: $(ISO)
	QEMU=$(QEMU) scripts/run-sh-test.sh $(ISO)

test-wm: $(ISO)
	python3 scripts/test-wm.py $(ISO)

test-uefi: $(ISO)
	QEMU=$(QEMU) scripts/run-uefi-test.sh $(ISO)

test-net: $(ISO)
	QEMU=$(QEMU) scripts/run-net-test.sh $(ISO)

test-fpu: $(ISO)
	QEMU=$(QEMU) scripts/run-fpu-test.sh $(ISO)

test-netsurf: $(ISO)
	QEMU=$(QEMU) scripts/run-netsurf-test.sh $(ISO)

test-netsurf-render: $(ISO)
	QEMU=$(QEMU) scripts/run-netsurf-render-test.sh $(ISO)

test-mem: $(ISO)
	QEMU=$(QEMU) scripts/run-mem-test.sh $(ISO)

test-install: $(ISO) browser-pkg
	QEMU=$(QEMU) scripts/run-install-test.sh $(ISO)

# ---------------------------------------------------------------------------
# Doom (doomgeneric). The ISO carries the engine at /pkg/doom; `install-doom`
# copies it into /data and adds a dock entry. The Freedoom WAD stays out of
# the image and is downloaded on install (or fetched with `make freedoom-wad`).
# ---------------------------------------------------------------------------
$(BUILD)/user/obj/$(DOOM_DIR)/%.o: $(DOOM_DIR)/%.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -O2 -I$(DOOM_DIR) -c -o $@ $<

$(BUILD)/user/obj/user/doom/dg_zenku.o: user/doom/dg_zenku.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -O2 -I$(DOOM_DIR) -c -o $@ $<

$(DOOM_APP): $(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/doom/dg_zenku.o \
             $(DOOM_OBJS) $(DOOM_MATH) $(USER_GUI_OBJS) user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(BUILD)/user/obj/user/doom/dg_zenku.o \
		$(DOOM_OBJS) $(DOOM_MATH) $(USER_GUI_OBJS) $(USER_LIBC_OBJS)

$(FREEDOOM_WAD): | $(BUILD)/dirs
	@mkdir -p $(BUILD)
	curl -fsSL -o $(FREEDOOM_ZIP) $(FREEDOOM_URL)
	printf '%s  %s\n' $(FREEDOOM_SHA256) $(FREEDOOM_ZIP) | sha256sum -c -
	rm -rf $(BUILD)/freedoom-extract
	python3 -m zipfile -e $(FREEDOOM_ZIP) $(BUILD)/freedoom-extract
	mv $(BUILD)/freedoom-extract/freedoom-0.13.0/freedoom1.wad $@
	rm -rf $(FREEDOOM_ZIP) $(BUILD)/freedoom-extract

$(DOOM_PKG): $(DOOM_APP) | $(BUILD)/dirs
	@mkdir -p $(BUILD)/pkg
	@rm -rf $@
	cp $< $@
	$(STRIP) --strip-debug $@ 2>/dev/null || true

doom-pkg: $(DOOM_PKG)

doom: $(DOOM_APP)

freedoom-wad: $(FREEDOOM_WAD)

.PHONY: doom doom-pkg freedoom-wad

# ---------------------------------------------------------------------------
# Browser package. The ISO carries this package at /pkg/browser, so a bare
# `install-browser` copies it into /data and pins it to the dock; with a URL
# argument it downloads instead. The package is only in the root filesystem as
# a file — the desktop does not run it from there.
# ---------------------------------------------------------------------------
$(BROWSER_PKG): $(USER_NETSURF_FB_ELF) | $(BUILD)/dirs
	@mkdir -p $(BROWSER_PKG_DIR)
	cp $(USER_NETSURF_FB_ELF) $(BROWSER_PKG)
	$(STRIP) --strip-debug $(BROWSER_PKG)
	printf 'name=Browser\nexec=/data/pkg/browser\nwidth=820\nheight=620\nicon=browser\n' \
		> $(BROWSER_PKG_DIR)/browser.app
	@echo "browser package: $(BROWSER_PKG) ($$(stat -c%s $(BROWSER_PKG)) bytes)"

browser-pkg: $(BROWSER_PKG)

# The browser itself (NetSurf's own fbtk GUI).
browser: $(USER_NETSURF_FB_ELF)

.PHONY: browser

# Storage persistence and failure paths. Each target boots the live ISO with
# a prepared data disk attached.
test-disk-ahci: $(ISO)
	scripts/run-disk-test.sh $(ISO) ahci

test-disk-pata: $(ISO)
	scripts/run-disk-test.sh $(ISO) pata

test-disk-gpt: $(ISO)
	scripts/run-disk-test.sh $(ISO) gpt

test-disk-faults: $(ISO)
	scripts/run-disk-test.sh $(ISO) unlabeled
	scripts/run-disk-test.sh $(ISO) badmbr
	scripts/run-disk-test.sh $(ISO) badgpt
	scripts/run-disk-test.sh $(ISO) recover
	scripts/run-disk-test.sh $(ISO) full
	scripts/run-disk-test.sh $(ISO) nodisk

test-disk: test-disk-ahci test-disk-pata test-disk-gpt test-disk-faults

# Full local CI: the same steps as the Woodpecker pipeline in .woodpecker/ci.yml.
ci:
	$(MAKE) -j"$(shell nproc)"
	$(MAKE) check check-link
	$(MAKE) test-host
	$(MAKE) test test-uefi
	$(MAKE) test-disk-ahci test-disk-pata test-disk-faults

# Native unit tests for code shared with the kernel (string/mem, ext2).
test-host:
	$(MAKE) -C tests/host run

check:
	scripts/syntax-check.sh

check-link:
	scripts/syntax-check.sh --link

# Print a Makefile variable (used by scripts/syntax-check.sh).
print-%:
	@echo '$($*)'

# ---------------------------------------------------------------------------
# Toolchain
# ---------------------------------------------------------------------------
toolchain:
	scripts/toolchain.sh

# ---------------------------------------------------------------------------
# Diagnostics and housekeeping
# ---------------------------------------------------------------------------
doctor:
	@echo "Zenku build doctor"
	@echo "  project:   $(PROJECT) $(OS_VERSION) ($(OS_CODENAME))"
	@echo "  toolchain: $(TOOLCHAIN_KIND)"
	@echo "  CC:        $(CC)"
	@echo "  NASM:      $(NASM)"
	@echo "  xorriso:   $(XORRISO)"
	@echo "  QEMU:      $(QEMU)"
	@for tool in $(NASM) $(XORRISO) $(QEMU) $(CC) $(LD) stat $(MKE2FS); do \
		if command -v $$tool >/dev/null 2>&1; then \
			printf '  %-10s %s\n' "$$tool" "$$(command -v $$tool)"; \
		else \
			printf '  %-10s MISSING\n' "$$tool"; \
		fi; \
	done

size: $(BOOT_IMAGE) $(STAGE3_BIN) $(KERNEL_ELF)
	@stat -c '%n: %s bytes' $(BOOT_IMAGE) $(STAGE2_BIN) $(STAGE3_BIN) $(KERNEL_ELF)

layout: $(BOOT_IMAGE)
	scripts/check-layout.sh $(BOOT_IMAGE)

layout-test: $(TEST_IMAGE)
	DEBUG_EXIT=1 scripts/check-layout.sh $(TEST_IMAGE)

clean:
	rm -rf $(BUILD)

distclean: clean
	rm -rf $(BUILD)/toolchain-src $(BUILD)/toolchain-build

help:
	@echo "Zenku build targets"
	@echo "  all        build build/os.iso (default)"
	@echo "  run        boot the ISO in QEMU with a graphical display"
	@echo "  debug      boot under QEMU with a GDB stub (-s -S)"
	@echo "  test       headless boot + serial assertions"
	@echo "  test-input boot, type help via PS/2, check the console"
	@echo "  test-serial type help over COM1 IRQ4, check the console"
	@echo "  test-fs    mount ext2, then ls/cat/stat over COM1"
	@echo "  test-user  run /init in ring 3 and check the syscalls"
	@echo "  test-proc  check fork, exec, wait, pipes, and preemption"
	@echo "  test-sh    run /bin/sh builtins and external commands"
	@echo "  test-uefi  boot the ISO through OVMF"
	@echo "  test-host  run native string/ext2 unit tests"
	@echo "  test-faults inject #DE/#UD/#GP/#PF and check panics"
	@echo "  check      fast syntax check of C/asm/shell/python"
	@echo "  check-link syntax check plus stage3 and kernel links"
	@echo "  boot       build the boot image only"
	@echo "  stage3     build the stage3 loader"
	@echo "  kernel     build the kernel ELF"
	@echo "  rootfs     build the ext2 root filesystem image"
	@echo "  toolchain  bootstrap an x86_64-elf cross toolchain"
	@echo "  doctor     show toolchain and tool availability"
	@echo "  size       report image sizes"
	@echo "  layout     validate the boot image layout"
	@echo "  clean      remove build outputs"
