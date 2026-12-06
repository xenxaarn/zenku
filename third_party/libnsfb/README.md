# libnsfb (vendored, not yet linked)

NetSurf's framebuffer frontend (`third_party/netsurf/fb`) is built on
**libnsfb**, a small framebuffer-abstraction library: surfaces, plot
primitives, and an event queue. It is vendored here because porting NetSurf's
own browser GUI (`fbtk`, in `third_party/netsurf/fb/fbtk`) requires it.

Status: **compiles** against Zenku's libc, but is not yet part of any build
target. Only the RAM surface and the 32-bit plotters are kept; the X/SDL/
Wayland/VNC backends are removed.

Build set that compiles cleanly:

```
src/libnsfb.c src/cursor.c src/palette.c
src/surface/surface.c src/surface/ram.c
src/plot/api.c src/plot/util.c src/plot/generic.c
src/plot/32bpp-xrgb8888.c src/plot/32bpp-xbgr8888.c
```

Needs `-nostdinc -isystem $(gcc -print-file-name=include)`, plus
`compat/endian.h`, `compat/utils/log.h`, the NetSurf compat headers, and
Zenku's `libc/include`.

Still to do before it can back NetSurf's GUI:

1. Generate the framebuffer frontend's bitmap font (`font-ns-sans.h`) with
   `tools/convert_font` from `frontends/framebuffer/res/fonts/glyph_data`.
2. Supply `getopt.h` (used by `frontends/framebuffer/gui.c`).
3. Replace `framebuffer.c` (which opens `/dev/fb0`) with a Zenku backend that
   provides `framebuffer_initialise/resize/finalise/set_surface` over a RAM
   surface, blits it into the compositor window buffer, and translates
   `ZENKU_WIN_EV_*` into `nsfb_event_t`.
4. Wire `gui.c`, `fbtk/`, `corewindow.c`, `bitmap.c`, `fetch.c` into the build
   and link it instead of `user/netsurf`.
