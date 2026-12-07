# Zenku build configuration
# Shared by the top-level Makefile and, later, the subsystem makefiles.

PROJECT       := zenku
OS_NAME       := Zenku
OS_CODENAME   := Thunder
OS_VERSION    := 0.7.0
ISO_LABEL     := ZENKU

BUILD         := build

# ---------------------------------------------------------------------------
# Toolchain detection
#
# Prefer a real x86_64-elf cross compiler when it is on PATH. Otherwise fall
# back to the host compiler with freestanding flags. Override explicitly with:
#     make CROSS=x86_64-elf-
# or  make CROSS=            (force host fallback)
# ---------------------------------------------------------------------------
CROSS ?= $(shell command -v x86_64-elf-gcc >/dev/null 2>&1 && echo x86_64-elf- || true)

ifeq ($(strip $(CROSS)),)
  CC             := gcc
  LD             := ld
  OBJCOPY        := objcopy
  STRIP          := strip
  TOOLCHAIN_KIND := host-fallback
else
  CC             := $(CROSS)gcc
  LD             := $(CROSS)ld
  OBJCOPY        := $(CROSS)objcopy
  STRIP          := $(CROSS)strip
  TOOLCHAIN_KIND := cross
endif

NASM      ?= nasm
XORRISO   ?= xorriso
QEMU      ?= qemu-system-x86_64
MKE2FS    ?= mke2fs
DD        ?= dd
MTOOLS    ?= mformat

# Kernel compiler flags (used from Phase 1 onward)
KERNEL_CFLAGS := \
  -std=gnu11 -O2 -g -Wall -Wextra -Werror=return-type \
  -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
  -fno-stack-clash-protection -fno-builtin -fno-omit-frame-pointer \
  -mno-red-zone -mcmodel=kernel -mno-sse -mno-mmx -mno-80387 -mno-avx \
  -Iinclude -Ikernel -Ikernel/fs -Ikernel/net -Ikernel/exec -Ikernel/sched -Ikernel/syscall -Idrivers -Ifs

# 64-bit bootloader-stage compiler flags. Stage3 runs in long mode and shares
# the freestanding ext2/string code with the kernel, so it is built as x86_64
# with the small code model (it executes in the low identity map).
STAGE3_CFLAGS := \
  -std=gnu11 -O2 -g -Wall -Wextra -Werror=return-type \
  -m64 -ffreestanding -fno-pie -fno-pic -fno-stack-protector -fno-builtin \
  -mno-red-zone -mno-sse -mno-mmx -mno-80387 -mno-avx \
  -Iinclude -Ifs

# User-space compiler flags (used from Phase 5 onward). User code may use
# SSE/x87 floating point: the kernel enables the FPU and saves/restores the
# vector state on every context switch. AVX is kept off because FXSAVE does
# not preserve the upper halves of the YMM registers.
USER_CFLAGS := \
  -std=gnu11 -O2 -g -Wall -Wextra \
  -ffreestanding -fno-pie -fno-stack-protector -fno-builtin \
  -mno-avx \
  -Ilibc/include -Iinclude -Iuser/libgui -Iuser/net -Iuser/browser -Ithird_party/bearssl/inc

# BearSSL is built from source into user space. Its OS-seeding hooks
# (/dev/urandom, time(), RDRAND) are disabled: Zenku feeds the DRBG from the
# kernel CSPRNG instead, so BearSSL stays fully freestanding.
BEARSSL_CFLAGS := \
  -Ithird_party/bearssl/inc -Ithird_party/bearssl/src \
  -DBR_USE_URANDOM=0 -DBR_USE_UNIX_TIME=0 \
  -DBR_USE_WIN32_RAND=0 -DBR_USE_WIN32_TIME=0 -DBR_RDRAND=0 \
  -DBR_SSE2=0 -DBR_AES_X86NI=0 -DBR_POWER8=0

# QEMU
QEMU_MEMORY   ?= 2G
QEMU_COMMON   := -m $(QEMU_MEMORY) -machine pc -vga std -no-reboot -no-shutdown \
                 -device e1000,netdev=net0 -netdev user,id=net0
QEMU_FLAGS    ?=
