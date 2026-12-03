#ifndef ZENKU_PS2_H
#define ZENKU_PS2_H

#include <types.h>

/*
 * The 8042 output buffer holds a single byte, so a small cap clears a stranded
 * byte or a short burst. This must stay small: the timer tick drains the
 * controller on every tick, and some emulated 8042s (e.g. UTM SE) hold the
 * output bit set, which would otherwise burn the whole tick draining forever.
 */
#define PS2_DRAIN_LIMIT 32

/* Special key codes returned alongside ASCII. */
#define KEY_UP     0x100
#define KEY_DOWN   0x101
#define KEY_LEFT   0x102
#define KEY_RIGHT  0x103
#define KEY_HOME   0x104
#define KEY_END    0x105
#define KEY_DELETE 0x106
#define KEY_INSERT 0x107
#define KEY_PGUP   0x108
#define KEY_PGDN   0x109
#define KEY_F1     0x110

void ps2_init(void);
void ps2_drain(void);
bool ps2_ready(void);
/* Start timer-backed polling; only safe once device init is complete. */
void ps2_drain_enable(void);
bool keyboard_has_key(void);
int keyboard_pop(void);

/* Queue a byte as if it came from the keyboard (used by serial RX). */
void keyboard_inject(int key);

/* Serial RX queue: kept separate so the compositor can own the physical
 * keyboard without the kernel console losing serial input. */
void keyboard_inject_serial(int key);
bool serial_key_has(void);
int serial_key_pop(void);

#endif /* ZENKU_PS2_H */
