# ---------------------------------------------------------------------------
# NetSurf framebuffer frontend (fbtk): NetSurf's own browser GUI, built
# freestanding against Zenku's libc and driven by a Zenku compositor window.
#
# Needs libnsfb (vendored) and the bitmap font header generated from
# fb/res/fonts/glyph_data by tools/convert_font (see fb/generated/).
# ---------------------------------------------------------------------------

NSFB_DIR := third_party/libnsfb
FB_DIR   := third_party/netsurf/fb

NSFB_GCC_INC := -isystem $(shell $(CC) -print-file-name=include)

NSFB_CFLAGS := $(NS_CFLAGS) $(NSFB_GCC_INC) -I$(NSFB_DIR)/compat \
               -I$(NSFB_DIR)/include -I$(NSFB_DIR)/src

NSFB_SRCS := $(NSFB_DIR)/src/libnsfb.c \
             $(NSFB_DIR)/src/cursor.c \
             $(NSFB_DIR)/src/palette.c \
             $(NSFB_DIR)/src/surface/surface.c \
             $(NSFB_DIR)/src/surface/ram.c \
             $(NSFB_DIR)/src/plot/api.c \
             $(NSFB_DIR)/src/plot/util.c \
             $(NSFB_DIR)/src/plot/generic.c \
             $(NSFB_DIR)/src/plot/32bpp-xrgb8888.c \
             $(NSFB_DIR)/src/plot/32bpp-xbgr8888.c \
             $(NSFB_DIR)/src/plot/16bpp.c \
             $(NSFB_DIR)/src/plot/8bpp.c
NSFB_OBJS := $(patsubst %.c,$(BUILD)/netsurf/obj/%.o,$(NSFB_SRCS))

# fonts and the FBTK frontend
FBF_GEN_SRC := $(wildcard $(FB_DIR)/generated/*.c)
FBF_EXCLUDE := $(FB_DIR)/font_freetype.c
FBF_SRCS := $(filter-out $(FBF_EXCLUDE), \
	$(shell find $(FB_DIR) -maxdepth 1 -name '*.c' | sort)) \
	$(shell find $(FB_DIR)/fbtk -name '*.c' | sort) \
	$(FBF_GEN_SRC)
FBF_OBJS := $(patsubst %.c,$(BUILD)/netsurf/obj/%.o,$(FBF_SRCS))

FBF_CFLAGS := $(NSC_CFLAGS) $(NSFB_GCC_INC) \
	-I$(NSFB_DIR)/compat -I$(NSFB_DIR)/include -I$(NSFB_DIR)/src \
	-I$(FB_DIR)/generated -Ithird_party/netsurf -Iuser/libgui \
	-Iuser/netsurf -Iuser/net \
	-Dnsframebuffer \
	-DNETSURF_HOMEPAGE='"https://example.com/"' \
	-DNETSURF_FB_RESPATH='"/data/netsurf-res"' \
	-DNETSURF_FB_FONTPATH='"/data/netsurf-res/fonts"' \
	-include utils/errors.h

$(BUILD)/netsurf/obj/$(NSFB_DIR)/%.o: $(NSFB_DIR)/%.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(NSFB_CFLAGS) -c -o $@ $<

$(BUILD)/netsurf/obj/$(FB_DIR)/%.o: $(FB_DIR)/%.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(FBF_CFLAGS) -c -o $@ $<

# gui.c holds the frontend's main(); rename it so zenku_fb.c can wrap it.
$(BUILD)/netsurf/obj/$(FB_DIR)/gui.o: $(FB_DIR)/gui.c | $(BUILD)/dirs
	@mkdir -p $(dir $@)
	$(CC) $(FBF_CFLAGS) -Dmain=framebuffer_main -c -o $@ $<

netsurf-fbtk: $(NSFB_OBJS) $(FBF_OBJS)

.PHONY: netsurf-fbtk

# Link NetSurf's own GUI as a user binary.
USER_NETSURF_FB_ELF := $(BUILD)/user/netsurf-fb.elf

NS_FB_EXTRA := $(BUILD)/user/obj/user/netsurf/nshttp.o \
               $(BUILD)/user/obj/user/netsurf/nsresources.o

$(USER_NETSURF_FB_ELF): $(BUILD)/user/obj/user/crt0.o $(NSFB_OBJS) \
                        $(FBF_OBJS) $(NSC_OBJS) $(NSC_COMPAT_OBJS) $(NS_OBJS) \
                        $(NS_FB_EXTRA) $(USER_NET_OBJS) $(BEARSSL_OBJS) $(USER_GUI_OBJS) \
                        user/user.ld $(USER_LIBC_OBJS)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -z max-page-size=4096 -T user/user.ld -o $@ \
		$(BUILD)/user/obj/user/crt0.o $(NSFB_OBJS) $(FBF_OBJS) \
		$(NSC_OBJS) $(NSC_COMPAT_OBJS) $(NS_OBJS) $(NS_FB_EXTRA) \
		$(USER_NET_OBJS) $(BEARSSL_OBJS) $(USER_GUI_OBJS) $(USER_LIBC_OBJS)

netsurf-fbtk: $(USER_NETSURF_FB_ELF)
