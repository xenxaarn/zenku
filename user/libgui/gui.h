#ifndef ZENKU_GUI_H
#define ZENKU_GUI_H

#include <zenku.h>

/*
 * Minimal client toolkit for the Zenku compositor. A GUI program inherits the
 * request and event pipes on fds 3 and 4, calls gui_connect(), draws into its
 * shared pixel buffer, and calls gui_commit() when the buffer is ready.
 *
 * Buffers are 32-bit 0x00RRGGBB. The client may allocate a larger buffer than
 * the visible window so the compositor can resize it without remapping.
 */

#define GUI_THEME_DARK  0
#define GUI_THEME_LIGHT 1

struct gui_palette {
    unsigned int bg;
    unsigned int panel;
    unsigned int panel_alt;
    unsigned int text;
    unsigned int dim;
    unsigned int accent;
    unsigned int accent_soft;
    unsigned int edge;
    unsigned int selection;
};

struct gui_window {
    int req_fd;
    int evt_fd;
    unsigned int id;
    int shm_fd;
    unsigned int *pixels;
    int stride;   /* pixels per row in the shared buffer */
    size_t map_bytes; /* size of the shared mapping */
    int width;    /* visible client area */
    int height;
    int x;
    int y;
    int theme;
    char title[ZENKU_WIN_TITLE];
};

/* Connect to the compositor: create the shared buffer, send CREATE, and wait
 * for the initial CONFIGURE event. Returns 0 on success. */
/* Allow the compositor to grow this client to full screen. */
void gui_set_buffer_expansion(int enabled);

int gui_connect(struct gui_window *win, int buf_w, int buf_h,
                int want_w, int want_h, unsigned int flags,
                const char *title);

/* Wait for the next compositor event. Returns 0 on success, -1 on timeout or
 * a closed connection. */
int gui_wait(struct gui_window *win, struct zenku_win_event *ev,
             int timeout_ms);

/* Send a request record. Returns 0 on success. */
int gui_request(struct gui_window *win, const struct zenku_win_req *req);

/* Mark the whole visible area as damaged. */
void gui_commit(struct gui_window *win);

/* Send DESTROY and close the client descriptors. */
void gui_destroy(struct gui_window *win);

void gui_palette(int theme, struct gui_palette *out);

/* Drawing helpers, clipped to the visible area. */
void gui_clear(struct gui_window *win, unsigned int rgb);
void gui_fill(struct gui_window *win, int x, int y, int w, int h,
              unsigned int rgb);
void gui_frame(struct gui_window *win, int x, int y, int w, int h,
               unsigned int rgb);
void gui_gradient(struct gui_window *win, int x, int y, int w, int h,
                  unsigned int top, unsigned int bottom);
void gui_pixel(struct gui_window *win, int x, int y, unsigned int rgb);
void gui_text(struct gui_window *win, int x, int y, const char *text,
              unsigned int rgb);
void gui_text_n(struct gui_window *win, int x, int y, const char *text,
                int len, unsigned int rgb);
void gui_text_center(struct gui_window *win, int cx, int y, const char *text,
                     unsigned int rgb);
int gui_text_width(const char *text);

/* Small formatting helpers for status displays. */
int gui_uint(char *out, unsigned long value);
int gui_uint_pad(char *out, unsigned long value, int width);

#endif /* ZENKU_GUI_H */
