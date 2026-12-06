# NetSurf framebuffer frontend (fbtk) — NetSurf's own browser GUI

Vendored from NetSurf's `frontends/framebuffer`: the `fbtk` widget toolkit
(toolbar, URL entry, scrollbars, form controls) and the browser window built on
it. This is the GUI Zenku ships as its browser — the same chrome NetSurf shows
on other platforms.

## What the port provides

- `zenku_fb.c` — the host layer: opens a Zenku compositor window, binds
  libnsfb's RAM surface to the window's pixels (`zenku_nsfb_present`), and
  translates `ZENKU_WIN_EV_*` into `nsfb_event_t` (`zenku_nsfb_event`). Its
  `main` wraps the frontend's own `main` (renamed `framebuffer_main` by the
  build).
- `generated/` — the bitmap font (`font-ns-sans.c/h`) and button/pointer/
  throbber bitmaps, pre-generated so the build needs no font converter:
  - font: `third_party/netsurf/tools/convert_font.c` on `res/fonts/glyph_data`
  - images: NetSurf's `convert_image` on `res/icons`, `res/pointers`,
    `res/throbber`
- The HTTP(S) fetcher and the embedded `resource:` stylesheets come from
  `user/netsurf/nshttp.c` and `nsresources.c`.

## Build

`make netsurf-fbtk` builds it (`third_party/netsurf/fbfront.mk`), and
`make browser-pkg` puts the stripped binary in the installable package.

## Zenku specifics

- libnsfb's surface registration uses ELF constructors, which Zenku's loader
  does not run; `zenku_fb.c` calls `nsfb_register_builtin_surfaces()`.
- The framebuffer options (`fb_toolbar_size`, …) must be compiled into
  `nsoption.c`, so the core build defines `nsframebuffer`.
- `gui.c` registers the Zenku resources and the HTTP(S) fetcher after
  `netsurf_register`/`netsurf_init`.
