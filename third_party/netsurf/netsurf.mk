# ---------------------------------------------------------------------------
# NetSurf core (vendored) build.
#
# Compiles NetSurf's content/desktop/utils sources plus the Zenku
# compatibility layer freestanding against Zenku's libc. The build is
# hermetic: -nostdinc keeps host glibc headers out (only GCC's own compiler
# headers and the compat/include shims are visible). Optional features that
# need libraries Zenku does not have (JPEG/PNG/GIF/BMP/SVG/WebP/PDF/JS) are
# switched off. Included from the top-level Makefile after the NS_ variables.
# ---------------------------------------------------------------------------

NSC_DIR        := third_party/netsurf/core
NSC_COMPAT_DIR := third_party/netsurf/compat
NSC_GCC_INC    := $(shell $(CC) -print-file-name=include)

NSC_INC := -nostdinc -isystem $(NSC_GCC_INC) -Ithird_party/netsurf \
           -I$(NSC_COMPAT_DIR)/include -I$(NSC_DIR) -I$(NSC_DIR)/include \
           -I$(NSC_DIR)/content -I$(NSC_DIR)/content/handlers \
           $(NS_DOM_INC) -Ilibc/include -Iinclude

NSC_DEFS := -UWITH_JPEG -UWITH_PNG -UWITH_GIF -UWITH_BMP -UWITH_WEBP \
            -UWITH_VIDEO -UWITH_PDF_EXPORT -UWITH_NS_SVG -UWITH_NSSPRITE \
            -DWITHOUT_ICONV_FILTER -DNDEBUG -D_ALIGNED= \
            -Dnsframebuffer \
            -DNETSURF_BUILTIN_LOG_FILTER='"(level:WARNING)"' \
            -DNETSURF_BUILTIN_VERBOSE_FILTER='"(level:VERBOSE)"'

NSC_CFLAGS := $(NS_CFLAGS) $(NSC_INC) $(NSC_DEFS)

# Sources that require libraries or subsystems the port does not provide.
NSC_EXCLUDE := \
	content/fetchers/curl.c \
	content/fetchers/about/testament.c \
	content/fs_backing_store.c \
	content/handlers/image/bmp.c \
	content/handlers/image/gif.c \
	content/handlers/image/ico.c \
	content/handlers/image/jpeg.c \
	content/handlers/image/jpegxl.c \
	content/handlers/image/nssprite.c \
	content/handlers/image/png.c \
	content/handlers/image/rsvg.c \
	content/handlers/image/rsvg246.c \
	content/handlers/image/svg.c \
	content/handlers/image/video.c \
	content/handlers/image/webp.c

NSC_SRCS := $(filter-out $(addprefix $(NSC_DIR)/,$(NSC_EXCLUDE)), \
	$(shell find $(NSC_DIR)/utils $(NSC_DIR)/content $(NSC_DIR)/desktop \
	        -name '*.c' | sort))
NSC_COMPAT_SRCS := $(wildcard $(NSC_COMPAT_DIR)/*.c)

NSC_OBJS        := $(patsubst %.c,$(BUILD)/netsurf/obj/%.o,$(NSC_SRCS))
NSC_COMPAT_OBJS := $(patsubst %.c,$(BUILD)/netsurf/obj/%.o,$(NSC_COMPAT_SRCS))

$(BUILD)/netsurf/obj/$(NSC_DIR)/%.o: $(NSC_DIR)/%.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(NSC_CFLAGS) -c -o $@ $<

$(BUILD)/netsurf/obj/$(NSC_COMPAT_DIR)/%.o: $(NSC_COMPAT_DIR)/%.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(NSC_CFLAGS) -c -o $@ $<

# Build the NetSurf core objects (a library to link the frontend against).
netsurf-core: $(NSC_OBJS) $(NSC_COMPAT_OBJS)

.PHONY: netsurf-core

# ---------------------------------------------------------------------------
# NetSurf frontend (user/netsurf): the Zenku platform layer + main.
# ---------------------------------------------------------------------------
NS_FE_CFLAGS := -Iuser/netsurf -Iuser/net -Iuser/libgui $(NSC_CFLAGS)
NS_FE_SRCS   := $(wildcard user/netsurf/*.c)
NS_FE_OBJS   := $(patsubst %.c,$(BUILD)/user/obj/%.o,$(NS_FE_SRCS))

$(BUILD)/user/obj/user/netsurf/%.o: user/netsurf/%.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(NS_FE_CFLAGS) -c -o $@ $<

$(USER_NSRENDER_ELF): $(BUILD)/user/obj/user/crt0.o $(NS_FE_OBJS) \
                     $(USER_NET_OBJS) $(BEARSSL_OBJS) \
                     $(NSC_OBJS) $(NSC_COMPAT_OBJS) $(NS_OBJS) \
                     $(USER_GUI_OBJS) \
                     user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(NS_FE_OBJS) \
		$(USER_NET_OBJS) $(BEARSSL_OBJS) \
		$(NSC_OBJS) $(NSC_COMPAT_OBJS) $(NS_OBJS) \
		$(USER_GUI_OBJS) $(USER_LIBC_OBJS)

nsrender: $(USER_NSRENDER_ELF)

.PHONY: netsurf
