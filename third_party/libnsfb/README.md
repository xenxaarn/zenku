# libnsfb (vendored)

NetSurf's framebuffer abstraction: surfaces, plot primitives, cursors and an
event queue. Vendored because NetSurf's own browser GUI (`fbtk`) is built on
it. Only the RAM surface and the software plotters are kept; the X, SDL,
Wayland and VNC backends are removed.

Built by `third_party/netsurf/fbfront.mk`:

```
src/libnsfb.c src/cursor.c src/palette.c
src/surface/surface.c src/surface/ram.c
src/plot/api.c src/plot/util.c src/plot/generic.c
src/plot/32bpp-xrgb8888.c src/plot/32bpp-xbgr8888.c
src/plot/16bpp.c src/plot/8bpp.c
```

## Zenku changes

- `compat/endian.h` supplies the byte-order macros.
- The RAM surface takes optional host hooks (`zenku_nsfb_event`,
  `zenku_nsfb_present`) so a frontend can supply input and present the drawn
  region; the hooks are weak, so plain libnsfb builds are unaffected.
- ELF constructors do not run on Zenku, so surface registration is exposed via
  `nsfb_register_builtin_surfaces()` and called explicitly.
