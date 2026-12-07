#include <errno.h>
#include <font8x16.h>
#include <gui.h>
#include <stdio.h>
#include <string.h>

#define GUI_CONNECT_TIMEOUT 3000

static int g_expand_buffer = 1;

void gui_set_buffer_expansion(int enabled)
{
    g_expand_buffer = enabled;
}

static int write_all(int fd, const void *buf, size_t len)
{
    const char *p = buf;
    int spins = 0;

    while (len > 0) {
        long n = sys_write(fd, p, len);

        if (n == (long)len) {
            return 0;
        }
        if (n > 0) {
            p += n;
            len -= (size_t)n;
            continue;
        }
        if (n == -EAGAIN && spins++ < 4096) {
            sys_yield();
            continue;
        }
        return -1;
    }
    return 0;
}

static int window_name(char *out, int cap)
{
    unsigned long pid = (unsigned long)sys_getpid();
    char digits[24];
    int n = 0;
    int pos = 0;
    static const char prefix[] = "win-";

    if (cap < 8) {
        return -1;
    }
    for (unsigned i = 0; i < sizeof(prefix) - 1; i++) {
        out[pos++] = prefix[i];
    }
    if (pid == 0) {
        digits[n++] = '0';
    }
    while (pid > 0) {
        digits[n++] = (char)('0' + pid % 10);
        pid /= 10;
    }
    while (n > 0 && pos < cap - 1) {
        out[pos++] = digits[--n];
    }
    out[pos] = '\0';
    return pos;
}

int gui_request(struct gui_window *win, const struct zenku_win_req *req)
{
    if (!win || win->req_fd < 0 || !req) {
        return -1;
    }
    return write_all(win->req_fd, req, sizeof(*req));
}

int gui_wait(struct gui_window *win, struct zenku_win_event *ev,
             int timeout_ms)
{
    struct zenku_pollfd pfd;
    long ready;

    if (!win || !ev || win->evt_fd < 0) {
        return -1;
    }
    pfd.fd = win->evt_fd;
    pfd.events = ZENKU_POLLIN;
    pfd.revents = 0;

    ready = sys_poll(&pfd, 1, timeout_ms);
    if (ready <= 0) {
        return -1;
    }
    if (sys_read(win->evt_fd, ev, sizeof(*ev)) != (long)sizeof(*ev)) {
        return -1;
    }
    if (ev->type == ZENKU_WIN_EV_THEME) {
        win->theme = ev->value;
    }
    return 0;
}

int gui_connect(struct gui_window *win, int buf_w, int buf_h,
                int want_w, int want_h, unsigned int flags,
                const char *title)
{
    struct zenku_win_req req;
    char name[ZENKU_WIN_SHM_NAME];
    size_t bytes;
    int name_len;

    if (!win || buf_w <= 0 || buf_h <= 0 || want_w <= 0 || want_h <= 0) {
        return -1;
    }

    /* Allocate the shared buffer at least as large as the screen so the
     * compositor can maximize the window later without remapping it. */
    if (g_expand_buffer) {
        struct zenku_fb_info fb;
        long fb_fd = sys_open("/dev/fb0", O_RDONLY);

        memset(&fb, 0, sizeof(fb));
        if (fb_fd >= 0) {
            if (sys_ioctl((int)fb_fd, ZENKU_FBIO_GET_INFO, &fb) == 0) {
                if ((int)fb.width > buf_w) {
                    buf_w = (int)fb.width;
                }
                if ((int)fb.height > buf_h) {
                    buf_h = (int)fb.height;
                }
            }
            sys_close((int)fb_fd);
        }
    }
    if (want_w > buf_w) {
        want_w = buf_w;
    }
    if (want_h > buf_h) {
        want_h = buf_h;
    }

    memset(win, 0, sizeof(*win));
    win->req_fd = ZENKU_WIN_REQ_FD;
    win->evt_fd = ZENKU_WIN_EVT_FD;
    win->shm_fd = -1;
    win->width = want_w;
    win->height = want_h;
    win->stride = buf_w;
    win->map_bytes = (size_t)buf_w * (size_t)buf_h *
                     sizeof(unsigned int);
    win->theme = GUI_THEME_DARK;

    name_len = window_name(name, (int)sizeof(name));
    if (name_len < 0) {
        return -1;
    }

    bytes = (size_t)buf_w * (size_t)buf_h * sizeof(unsigned int);
    win->shm_fd = (int)sys_shm_create(bytes, name, name_len);
    if (win->shm_fd < 0) {
        return -1;
    }
    win->pixels = sys_mmap(0, bytes, PROT_READ | PROT_WRITE, MAP_SHARED,
                           win->shm_fd, 0);
    if (win->pixels == MAP_FAILED) {
        win->pixels = 0;
        sys_close(win->shm_fd);
        win->shm_fd = -1;
        return -1;
    }
    memset(win->pixels, 0, bytes);

    memset(&req, 0, sizeof(req));
    req.type = ZENKU_WIN_CREATE;
    req.w = want_w;
    req.h = want_h;
    req.buf_w = buf_w;
    req.buf_h = buf_h;
    req.flags = flags;
    memcpy(req.shm, name, (size_t)name_len + 1);
    if (title) {
        size_t i = 0;

        while (title[i] && i + 1 < ZENKU_WIN_TITLE) {
            req.title[i] = title[i];
            i++;
        }
        req.title[i] = '\0';
        memcpy(win->title, req.title, i + 1);
    }
    if (gui_request(win, &req) != 0) {
        sys_munmap(win->pixels, bytes);
        sys_close(win->shm_fd);
        return -1;
    }

    for (int i = 0; i < 64; i++) {
        struct zenku_win_event ev;

        if (gui_wait(win, &ev, GUI_CONNECT_TIMEOUT) != 0) {
            break;
        }
        if (ev.type == ZENKU_WIN_EV_CONFIGURE) {
            win->id = ev.id;
            win->x = ev.x;
            win->y = ev.y;
            win->width = ev.code > 0 ? (int)ev.code : want_w;
            win->height = ev.value > 0 ? ev.value : want_h;
            if (win->width > buf_w) {
                win->width = buf_w;
            }
            if (win->height > buf_h) {
                win->height = buf_h;
            }
            return 0;
        }
    }

    sys_munmap(win->pixels, bytes);
    sys_close(win->shm_fd);
    win->pixels = 0;
    win->shm_fd = -1;
    return -1;
}

void gui_commit(struct gui_window *win)
{
    struct zenku_win_req req;

    if (!win || win->id == 0) {
        return;
    }
    memset(&req, 0, sizeof(req));
    req.type = ZENKU_WIN_COMMIT;
    req.id = win->id;
    req.w = win->width;
    req.h = win->height;
    gui_request(win, &req);
}

void gui_destroy(struct gui_window *win)
{
    struct zenku_win_req req;

    if (!win) {
        return;
    }
    if (win->id != 0) {
        memset(&req, 0, sizeof(req));
        req.type = ZENKU_WIN_DESTROY;
        req.id = win->id;
        gui_request(win, &req);
    }
    if (win->shm_fd >= 0) {
        sys_close(win->shm_fd);
        win->shm_fd = -1;
    }
    if (win->req_fd >= 0) {
        sys_close(win->req_fd);
        win->req_fd = -1;
    }
    if (win->evt_fd >= 0) {
        sys_close(win->evt_fd);
        win->evt_fd = -1;
    }
}

void gui_palette(int theme, struct gui_palette *out)
{
    if (!out) {
        return;
    }
    if (theme == GUI_THEME_LIGHT) {
        out->bg = 0xFCFCFA;
        out->panel = 0xF8F8F6;
        out->panel_alt = 0xE9E8E4;
        out->text = 0x1B1C1D;
        out->dim = 0x6B6F73;
        out->accent = 0x2E3033;
        out->accent_soft = 0x53575B;
        out->edge = 0xD7D5D0;
        out->selection = 0xDDDCD7;
    } else {
        out->bg = 0x121315;
        out->panel = 0x151618;
        out->panel_alt = 0x1E2022;
        out->text = 0xE8E9EA;
        out->dim = 0x8C9095;
        out->accent = 0xD6D8DA;
        out->accent_soft = 0xA9ADB1;
        out->edge = 0x2B2D30;
        out->selection = 0x34373A;
    }
}

void gui_pixel(struct gui_window *win, int x, int y, unsigned int rgb)
{
    if (!win || !win->pixels) {
        return;
    }
    if (x < 0 || y < 0 || x >= win->width || y >= win->height) {
        return;
    }
    win->pixels[(unsigned long)y * (unsigned long)win->stride + (unsigned long)x] =
        rgb & 0x00FFFFFFu;
}

void gui_fill(struct gui_window *win, int x, int y, int w, int h,
              unsigned int rgb)
{
    unsigned int color;

    if (!win || !win->pixels || w <= 0 || h <= 0) {
        return;
    }
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x >= win->width || y >= win->height) {
        return;
    }
    if (x + w > win->width) {
        w = win->width - x;
    }
    if (y + h > win->height) {
        h = win->height - y;
    }

    color = rgb & 0x00FFFFFFu;
    {
        unsigned long off =
            ((unsigned long)y * (unsigned long)win->stride +
             (unsigned long)x) * sizeof(unsigned int);
        unsigned long span =
            ((unsigned long)(h - 1) * (unsigned long)win->stride +
             (unsigned long)w) * sizeof(unsigned int);
        unsigned long base = (unsigned long)win->pixels;

        /* The surfaces live in the shared mapping window; refuse anything
         * that would write outside it. */
        if (base < 0x600000000000UL || base > 0x6000FFFFFFF0UL) {
            return;
        }
        if (win->stride <= 0 || win->stride > 4096 ||
            x < -4096 || y < -4096 || w > 4096 || h > 4096) {
            return;
        }
        if (off + span > win->map_bytes) {
            return;
        }
    }
    for (int row = 0; row < h; row++) {
        unsigned long base = (unsigned long)win->pixels;
        unsigned int *dst = win->pixels +
            (unsigned long)(y + row) * (unsigned long)win->stride +
            (unsigned long)x;

        if ((unsigned long)dst < base ||
            (unsigned long)dst + (unsigned long)w * sizeof(unsigned int) >
                base + win->map_bytes) {
            return;
        }
        for (int col = 0; col < w; col++) {
            dst[col] = color;
        }
    }
}

void gui_clear(struct gui_window *win, unsigned int rgb)
{
    if (!win) {
        return;
    }
    gui_fill(win, 0, 0, win->width, win->height, rgb);
}

void gui_frame(struct gui_window *win, int x, int y, int w, int h,
               unsigned int rgb)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    gui_fill(win, x, y, w, 1, rgb);
    gui_fill(win, x, y + h - 1, w, 1, rgb);
    gui_fill(win, x, y, 1, h, rgb);
    gui_fill(win, x + w - 1, y, 1, h, rgb);
}

void gui_gradient(struct gui_window *win, int x, int y, int w, int h,
                  unsigned int top, unsigned int bottom)
{
    int tr = (int)((top >> 16) & 0xFF);
    int tg = (int)((top >> 8) & 0xFF);
    int tb = (int)(top & 0xFF);
    int br = (int)((bottom >> 16) & 0xFF);
    int bg = (int)((bottom >> 8) & 0xFF);
    int bb = (int)(bottom & 0xFF);

    if (h <= 0) {
        return;
    }
    for (int row = 0; row < h; row++) {
        int r = tr + (br - tr) * row / h;
        int g = tg + (bg - tg) * row / h;
        int b = tb + (bb - tb) * row / h;

        gui_fill(win, x, y + row, w, 1,
                 ((unsigned int)r << 16) | ((unsigned int)g << 8) |
                 (unsigned int)b);
    }
}

static void glyph(struct gui_window *win, int x, int y, unsigned char c,
                  unsigned int rgb)
{
    const unsigned char *bitmap = zenku_font8x16 + (unsigned)c * 16;

    for (int row = 0; row < ZENKU_FONT_HEIGHT; row++) {
        unsigned char bits = bitmap[row];

        if (!bits) {
            continue;
        }
        for (int col = 0; col < ZENKU_FONT_WIDTH; col++) {
            if (bits & (0x80u >> col)) {
                gui_pixel(win, x + col, y + row, rgb);
            }
        }
    }
}

void gui_text_n(struct gui_window *win, int x, int y, const char *text,
                int len, unsigned int rgb)
{
    if (!win || !text) {
        return;
    }
    for (int i = 0; i < len && text[i]; i++) {
        glyph(win, x + i * ZENKU_FONT_WIDTH, y, (unsigned char)text[i], rgb);
    }
}

int gui_text_width(const char *text)
{
    int n = 0;

    if (!text) {
        return 0;
    }
    while (text[n]) {
        n++;
    }
    return n * ZENKU_FONT_WIDTH;
}

void gui_text(struct gui_window *win, int x, int y, const char *text,
              unsigned int rgb)
{
    if (!text) {
        return;
    }
    gui_text_n(win, x, y, text, gui_text_width(text) / ZENKU_FONT_WIDTH, rgb);
}

void gui_text_center(struct gui_window *win, int cx, int y, const char *text,
                     unsigned int rgb)
{
    int width;

    if (!text) {
        return;
    }
    width = gui_text_width(text);
    gui_text(win, cx - width / 2, y, text, rgb);
}

int gui_uint(char *out, unsigned long value)
{
    char digits[24];
    int n = 0;
    int pos = 0;

    if (!out) {
        return 0;
    }
    if (value == 0) {
        digits[n++] = '0';
    }
    while (value > 0) {
        digits[n++] = (char)('0' + value % 10);
        value /= 10;
    }
    while (n > 0) {
        out[pos++] = digits[--n];
    }
    out[pos] = '\0';
    return pos;
}

int gui_uint_pad(char *out, unsigned long value, int width)
{
    char digits[24];
    int n = gui_uint(digits, value);
    int pos = 0;

    if (!out) {
        return 0;
    }
    while (n < width) {
        out[pos++] = '0';
        width--;
    }
    for (int i = 0; i < n; i++) {
        out[pos++] = digits[i];
    }
    out[pos] = '\0';
    return pos;
}
