/*
 * Zenku host layer for doomgeneric.
 *
 * Doom renders 640x400 XRGB in DG_ScreenBuffer; this binds that to a Zenku
 * compositor window and feeds the compositor's key events back as Doom keys.
 */

#include <gui.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <zenku.h>

#include "doomgeneric.h"
#include "doomkeys.h"

#define DOOM_W DOOMGENERIC_RESX
#define DOOM_H DOOMGENERIC_RESY

#define KEYQ_SIZE 64
#define KEY_HOLD_MS 90

static struct gui_window win;
static int ready;

static unsigned char keyq[KEYQ_SIZE];
static unsigned int keyq_head;
static unsigned int keyq_tail;

static unsigned char held_key;
static unsigned long held_at;

static void push_key(unsigned char key)
{
    if (key == 0) {
        return;
    }
    keyq[keyq_tail++ % KEYQ_SIZE] = key;
}

static unsigned char map_key(unsigned int code)
{
    switch (code) {
    case ZENKU_KEY_UP:
        return KEY_UPARROW;
    case ZENKU_KEY_DOWN:
        return KEY_DOWNARROW;
    case ZENKU_KEY_LEFT:
        return KEY_LEFTARROW;
    case ZENKU_KEY_RIGHT:
        return KEY_RIGHTARROW;
    case ZENKU_KEY_CTRL:
        return KEY_FIRE;
    case '\n':
    case '\r':
        return KEY_ENTER;
    case 27:
        return KEY_ESCAPE;
    case 8:
    case 127:
        return KEY_BACKSPACE;
    case '\t':
        return KEY_TAB;
    case ' ':
        return KEY_USE;
    default:
        break;
    }
    if (code >= 'A' && code <= 'Z') {
        return (unsigned char)(code - 'A' + 'a');
    }
    if (code >= 32 && code < 127) {
        return (unsigned char)code;
    }
    return 0;
}

static void pump(void)
{
    struct zenku_win_event ev;

    while (gui_wait(&win, &ev, 0) == 0) {
        if (ev.type == ZENKU_WIN_EV_CLOSE) {
            exit(0);
        }
        if (ev.type == ZENKU_WIN_EV_KEY && ev.value) {
            push_key(map_key(ev.code));
        }
    }
}

void DG_Init(void)
{
    ready = 1;
}

void DG_DrawFrame(void)
{
    if (!ready || !win.pixels) {
        return;
    }
    for (int y = 0; y < DOOM_H && y < win.height; y++) {
        unsigned int *dst = win.pixels + (size_t)y * (size_t)win.stride;
        const unsigned int *src = (const unsigned int *)
            ((const unsigned char *)DG_ScreenBuffer +
             (size_t)y * DOOM_W * sizeof(unsigned int));

        memcpy(dst, src, DOOM_W * sizeof(unsigned int));
    }
    gui_commit(&win);
}

void DG_SleepMs(uint32_t ms)
{
    sys_sleep_ms(ms);
}

uint32_t DG_GetTicksMs(void)
{
    return (uint32_t)(sys_getticks() * 10u);
}

void DG_SetWindowTitle(const char *title)
{
    (void)title;
}

int DG_GetKey(int *pressed, unsigned char *key)
{
    unsigned long now;

    if (!ready) {
        return 0;
    }
    pump();
    now = DG_GetTicksMs();

    if (held_key && now - held_at >= KEY_HOLD_MS) {
        *pressed = 0;
        *key = held_key;
        held_key = 0;
        return 1;
    }
    if (!held_key && keyq_head != keyq_tail) {
        held_key = keyq[keyq_head++ % KEYQ_SIZE];
        held_at = now;
        *pressed = 1;
        *key = held_key;
        return 1;
    }
    return 0;
}

static const char *find_wad(void)
{
    static const char *candidates[] = {
        "/data/pkg/doom/freedoom1.wad",
        "/data/freedoom1.wad",
        "/data/doom1.wad",
        "/data/doom.wad",
        "doom1.wad",
        0
    };

    for (int i = 0; candidates[i]; i++) {
        FILE *f = fopen(candidates[i], "rb");

        if (f) {
            fclose(f);
            return candidates[i];
        }
    }
    return 0;
}

int main(long argc, char **argv)
{
    const char *wad;
    char *args[4];

    (void)argc;
    (void)argv;

    wad = find_wad();
    if (!wad) {
        printf("doom: no WAD found; put freedoom1.wad in /data\n");
        return 1;
    }

    gui_set_buffer_expansion(0);
    {
    int crc = gui_connect(&win, DOOM_W, DOOM_H, DOOM_W, DOOM_H, 0, "Doom");
    if (crc != 0) {
        printf("doom: no compositor; run it from the desktop\n");
        return 1;
    }
    }
    ready = 1;

    chdir("/data");

    args[0] = (char *)"doom";
    args[1] = (char *)"-iwad";
    args[2] = (char *)wad;
    args[3] = 0;
    doomgeneric_Create(3, args);
    for (;;) {
        doomgeneric_Tick();
    }
    return 0;
}
