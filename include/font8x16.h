#ifndef ZENKU_FONT8X16_H
#define ZENKU_FONT8X16_H

/* Shared 8x16 bitmap font used by the UEFI console, the kernel console, and
 * the userland toolkit. Glyph `c` starts at index c * 16; each row is one
 * byte, most significant bit leftmost. */
#define ZENKU_FONT_WIDTH  8
#define ZENKU_FONT_HEIGHT 16

extern const unsigned char zenku_font8x16[4096];

#endif /* ZENKU_FONT8X16_H */
