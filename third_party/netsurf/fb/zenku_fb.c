/*
 * Zenku host layer for NetSurf's framebuffer frontend (fbtk).
 *
 * The vendored frontend draws into a libnsfb RAM surface; this file binds that
 * surface to a Zenku compositor window and feeds compositor events back to
 * fbtk as nsfb events. It also owns the process entry point: it opens the
 * window, then hands control to the frontend's own main (renamed to
 * framebuffer_main at compile time).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <zenku.h>
#include <gui.h>
#include <libnsfb.h>
#include <libnsfb_event.h>
#include <libnsfb_plot.h>
#include <libnsfb_cursor.h>

extern void nsfb_register_builtin_surfaces(void);

static struct gui_window g_fbwin;
static int g_ready;

/* Translate one compositor event into an nsfb event. Returns false when the
 * event is not one fbtk needs. */
static bool translate(const struct zenku_win_event *ev, nsfb_event_t *out)
{
    memset(out, 0, sizeof(*out));
    switch (ev->type) {
    case ZENKU_WIN_EV_KEY:
        if (!ev->value) {
            return false;
        }
        out->type = NSFB_EVENT_KEY_DOWN;
        /* The compositor sends Enter as '\n'; fbtk only acts on NSFB_KEY_RETURN. */
        out->value.keycode = (ev->code == '\n' || ev->code == '\r')
            ? NSFB_KEY_RETURN
            : (enum nsfb_key_code_e)ev->code;
        return true;
    case ZENKU_WIN_EV_BUTTON:
        /* keycode and vector share a union; only the keycode may be set here.
         * fbtk takes click coordinates from the surface cursor location, which
         * zenku_nsfb_event updates before returning. */
        out->type = ev->value ? NSFB_EVENT_KEY_DOWN : NSFB_EVENT_KEY_UP;
        out->value.keycode = (ev->code == ZENKU_BTN_LEFT)
            ? NSFB_KEY_MOUSE_1
            : (ev->code == ZENKU_BTN_RIGHT ? NSFB_KEY_MOUSE_3
                                           : NSFB_KEY_MOUSE_2);
        return true;
    case ZENKU_WIN_EV_POINTER:
        out->type = NSFB_EVENT_MOVE_ABSOLUTE;
        out->value.vector.x = ev->x;
        out->value.vector.y = ev->y;
        return true;
    case ZENKU_WIN_EV_CONFIGURE:
        out->type = NSFB_EVENT_RESIZE;
        out->value.resize.w = (int)ev->code;
        out->value.resize.h = ev->value;
        return true;
    case ZENKU_WIN_EV_CLOSE:
        out->type = NSFB_EVENT_CONTROL;
        out->value.controlcode = NSFB_CONTROL_QUIT;
        return true;
    default:
        return false;
    }
}

/* libnsfb RAM surface input hook. */
bool zenku_nsfb_event(nsfb_t *nsfb, nsfb_event_t *event, int timeout)
{
    struct zenku_win_event ev;

    for (;;) {
        if (gui_wait(&g_fbwin, &ev, timeout) != 0) {
            return false; /* timeout */
        }
        if (ev.type == ZENKU_WIN_EV_BUTTON) {
            /* fbtk_click() resolves the target from the cursor location, not
             * from the event, so move the surface cursor to the click point. */
            nsfb_bbox_t loc;
            loc.x0 = ev.x;
            loc.y0 = ev.y;
            loc.x1 = ev.x;
            loc.y1 = ev.y;
            nsfb_cursor_loc_set(nsfb, &loc);
        }
        if (translate(&ev, event)) {
            return true;
        }
        /* Ignore events fbtk does not model and keep waiting (briefly). */
        timeout = 0;
    }
}

/* libnsfb RAM surface update hook: blit the drawn region to the window. */
int zenku_nsfb_present(nsfb_t *nsfb, nsfb_bbox_t *box)
{
    uint8_t *src;
    int linelen;
    int w;
    int h;
    int x0 = 0;
    int y0 = 0;
    int x1;
    int y1;

    if (!g_ready || !g_fbwin.pixels) {
        return 0;
    }
    if (nsfb_get_buffer(nsfb, &src, &linelen) != 0 || !src) {
        return 0;
    }
    if (nsfb_get_geometry(nsfb, &w, &h, NULL) != 0) {
        return 0;
    }
    x1 = w;
    y1 = h;
    if (box) {
        x0 = box->x0 < 0 ? 0 : box->x0;
        y0 = box->y0 < 0 ? 0 : box->y0;
        x1 = box->x1 > w ? w : box->x1;
        y1 = box->y1 > h ? h : box->y1;
    }
    if (x1 > g_fbwin.width) {
        x1 = g_fbwin.width;
    }
    if (y1 > g_fbwin.height) {
        y1 = g_fbwin.height;
    }
    if (x1 <= x0 || y1 <= y0) {
        return 0;
    }
    for (int y = y0; y < y1; y++) {
        const unsigned int *row =
            (const unsigned int *)(src + (size_t)y * (size_t)linelen);
        unsigned int *dst = g_fbwin.pixels +
            (size_t)y * (size_t)g_fbwin.stride;

        memcpy(dst + x0, row + x0, (size_t)(x1 - x0) * sizeof(unsigned int));
    }
    gui_commit(&g_fbwin);
    return 0;
}

/* The frontend's own main, renamed at compile time. */
extern int framebuffer_main(int argc, char **argv);

int main(long argc, char **argv)
{
    int width = 820;
    int height = 620;

    /* libnsfb's RAM surface cannot be resized safely here, so keep this
     * window at its native size instead of letting the compositor grow it. */
    gui_set_buffer_expansion(0);
    if (gui_connect(&g_fbwin, width, height, width, height, 0, "Browser")
        != 0) {
        printf("netsurf: no compositor; run from the desktop\n");
        return 1;
    }
    g_ready = 1;

    /* The Zenku ELF loader does not run constructors, so register the
     * libnsfb surfaces explicitly. */
    nsfb_register_builtin_surfaces();

    return framebuffer_main((int)argc, argv);
}
