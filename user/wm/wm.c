#include <errno.h>
#include <font8x16.h>
#include <gui.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <types.h>
#include <zenku.h>

#define WM_MAX_WINDOWS  8
#define WM_REQ_MAX      256
#define WM_TITLE_H      30
#define WM_BORDER       1
#define WM_PANEL_H      44
#define WM_MIN_W        240
#define WM_MIN_H        160
#define WM_CLOSE_SIZE   14
#define WM_GRIP_SIZE    16
#define CURSOR_W        12
#define CURSOR_H        18

static const char *const cursor_sprite[CURSOR_H] = {
    "X           ",
    "XX          ",
    "X.X         ",
    "X..X        ",
    "X...X       ",
    "X....X      ",
    "X.....X     ",
    "X......X    ",
    "X.......X   ",
    "X........X  ",
    "X.....XXXXX ",
    "X..X..X     ",
    "X.X X..X    ",
    "XX  X..X    ",
    "X    X..X   ",
    "     X..X   ",
    "      X..X  ",
    "      XX    ",
};

struct theme {
    unsigned int wall_top;
    unsigned int wall_bottom;
    unsigned int panel;
    unsigned int panel_alt;
    unsigned int panel_line;
    unsigned int text;
    unsigned int dim;
    unsigned int accent;
    unsigned int accent_soft;
    unsigned int title_active;
    unsigned int title_idle;
    unsigned int window_bg;
    unsigned int edge;
    unsigned int shadow;
    unsigned int danger;
};

static const struct theme g_themes[2] = {
    {
        0x0E0F10, 0x17181A, 0x151618, 0x1E2022, 0x2A2C2F,
        0xE8E9EA, 0x8C9095, 0xD6D8DA, 0xA9ADB1,
        0x222427, 0x17181A, 0x121315, 0x2B2D30, 0x050506, 0xD06A6A,
    },
    {
        0xF4F3F0, 0xE9E7E2, 0xF8F8F6, 0xE9E8E4, 0xD7D5D0,
        0x1B1C1D, 0x6B6F73, 0x2E3033, 0x53575B,
        0xE6E5E1, 0xF1F0EC, 0xFCFCFA, 0xD7D5D0, 0xBDBCB8, 0xB84C4C,
    },
};

struct wm_app {
    char title[48];
    char path[256];
    int w;
    int h;
    int icon;
};

#define WM_MAX_APPS 16
static struct wm_app g_apps[WM_MAX_APPS];
static int g_app_count;

/* Icon pack indices (see ICON_PNGS in the Makefile). */
#define ICON_MENU 6

/* Launcher is a grid of app icons; the last cell toggles the theme. */
#define MENU_COLS  3
#define MENU_CELL  46
#define MENU_PAD   8
#define MENU_ICON  ICON_MENU   /* "view-app-grid" icon in the pack */

static void app_add(const char *title, const char *path, int w, int h, int icon)
{
    struct wm_app *a;

    if (g_app_count >= WM_MAX_APPS) {
        return;
    }
    a = &g_apps[g_app_count++];
    snprintf(a->title, sizeof(a->title), "%s", title);
    snprintf(a->path, sizeof(a->path), "%s", path);
    a->w = w;
    a->h = h;
    a->icon = icon;
}

struct screen {
    struct zenku_fb_info info;
    unsigned int *pixels;
    int pitch_px;
    int standard;
};

struct wm_window {
    bool used;
    bool created;
    bool fixed;
    bool focused;
    unsigned int id;
    int pid;
    int req_fd;
    int evt_fd;
    int shm_fd;
    unsigned int *pixels;
    int stride;
    int buf_w;
    int buf_h;
    int x;
    int y;
    int w;
    int h;
    int z;
    int app;   /* launcher app index, or -1 for client-created windows */
    bool minimized;
    bool maximized;
    int rx;    /* geometry to restore when un-maximizing */
    int ry;
    int rw;
    int rh;
    char title[ZENKU_WIN_TITLE];
    unsigned char reqbuf[WM_REQ_MAX];
    int reqlen;
};

static struct screen g_scr;

/* Double buffering: draw into g_back, then copy the dirty rect to the
 * scanned-out framebuffer (g_front) in one pass so partial redraws never tear. */
static unsigned int *g_front;
static int g_dirty_x0;
static int g_dirty_y0;
static int g_dirty_x1;
static int g_dirty_y1;
static struct wm_window g_windows[WM_MAX_WINDOWS];
static unsigned int g_next_id = 1;
static int g_top_z;
static int g_theme;
static int g_running = 1;

static unsigned char *g_wall;
static int g_wall_w;
static int g_wall_h;
static unsigned long g_wall_bytes;
static bool g_wall_ready;
/* Precomputed source-column and source-row maps, so the wallpaper blit needs
 * no per-pixel division (the drag path relies on it being cheap). */
static int *g_wall_sx;
static int *g_wall_sy;

/* App icons, packed RGBA and indexed in the launcher's app order. */
static unsigned char *g_icons;
static int g_icon_count;
static int g_icon_w;
static int g_icon_h;
static bool g_icons_ready;

static unsigned int g_saved[CURSOR_W * CURSOR_H];
static int g_cursor_x;
static int g_cursor_y;
static int g_cursor_visible;

/* Save-under buffer for the window being dragged or resized: the framebuffer
 * content beneath its frame, so a move restores the background instead of
 * re-blitting the wallpaper (which made the window flicker). */
static unsigned int *g_drag_save;
static int g_drag_save_x;
static int g_drag_save_y;
static int g_drag_save_w;
static int g_drag_save_h;

static int g_clip_x0;
static int g_clip_y0;
static int g_clip_x1;
static int g_clip_y1;

static bool g_menu_open;
static char g_menu_query[16];
static int g_menu_qlen;
static char g_notify[48];
static unsigned long g_notify_until;
static int g_notify_active;

static int g_drag_slot = -1;
static int g_resize_slot = -1;
static int g_grab_dx;
static int g_grab_dy;
static int g_resize_w;
static int g_resize_h;
static int g_resize_mx;
static int g_resize_my;
static int g_btn_slot = -1;

static uint8_t g_shift;
static uint8_t g_ctrl;
static uint8_t g_alt;
static uint8_t g_caps;
static uint8_t g_extended;
static unsigned int g_buttons;

static int spawn_client(const char *path, const char *arg, const char *title,
                        int w, int h, int app);
static void apply_theme(int theme);
static void drag_save_begin(struct wm_window *w);
static void drag_save_free(void);
static void clamp_window(struct wm_window *w);

static void print(const char *s)
{
    size_t n = 0;

    while (s[n]) {
        n++;
    }
    sys_write(1, s, n);
}

static unsigned long now_ms(void)
{
    struct zenku_timespec ts;

    if (sys_clock_gettime(ZENKU_CLOCK_MONOTONIC, &ts) == 0) {
        return (unsigned long)ts.tv_sec * 1000ul +
               (unsigned long)(ts.tv_nsec / 1000000l);
    }
    return sys_getticks() * 10ul;
}

static unsigned int pack(unsigned int rgb)
{
    unsigned int r = (rgb >> 16) & 0xFF;
    unsigned int g = (rgb >> 8) & 0xFF;
    unsigned int b = rgb & 0xFF;
    unsigned int value = 0;

    if (g_scr.info.red_size) {
        value |= (r >> (8 - g_scr.info.red_size)) << g_scr.info.red_pos;
    }
    if (g_scr.info.green_size) {
        value |= (g >> (8 - g_scr.info.green_size)) << g_scr.info.green_pos;
    }
    if (g_scr.info.blue_size) {
        value |= (b >> (8 - g_scr.info.blue_size)) << g_scr.info.blue_pos;
    }
    return value;
}

static const struct theme *theme(void)
{
    return &g_themes[g_theme & 1];
}

static void clip_reset(void)
{
    g_clip_x0 = 0;
    g_clip_y0 = 0;
    g_clip_x1 = (int)g_scr.info.width;
    g_clip_y1 = (int)g_scr.info.height;
}

static void clip_set(int x, int y, int w, int h)
{
    if (x > g_clip_x0) {
        g_clip_x0 = x;
    }
    if (y > g_clip_y0) {
        g_clip_y0 = y;
    }
    if (x + w < g_clip_x1) {
        g_clip_x1 = x + w;
    }
    if (y + h < g_clip_y1) {
        g_clip_y1 = y + h;
    }
    if (g_clip_x0 < 0) {
        g_clip_x0 = 0;
    }
    if (g_clip_y0 < 0) {
        g_clip_y0 = 0;
    }
    if (g_clip_x1 > (int)g_scr.info.width) {
        g_clip_x1 = (int)g_scr.info.width;
    }
    if (g_clip_y1 > (int)g_scr.info.height) {
        g_clip_y1 = (int)g_scr.info.height;
    }
    if (g_clip_x0 > g_clip_x1) {
        g_clip_x0 = g_clip_x1;
    }
    if (g_clip_y0 > g_clip_y1) {
        g_clip_y0 = g_clip_y1;
    }
}

static void mark_dirty(int x, int y, int w, int h)
{
    int width = (int)g_scr.info.width;
    int height = (int)g_scr.info.height;

    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > width) {
        w = width - x;
    }
    if (y + h > height) {
        h = height - y;
    }
    if (w <= 0 || h <= 0) {
        return;
    }
    if (x < g_dirty_x0) {
        g_dirty_x0 = x;
    }
    if (y < g_dirty_y0) {
        g_dirty_y0 = y;
    }
    if (x + w > g_dirty_x1) {
        g_dirty_x1 = x + w;
    }
    if (y + h > g_dirty_y1) {
        g_dirty_y1 = y + h;
    }
}

static void present(void)
{
    if (!g_front || g_dirty_x0 >= g_dirty_x1 || g_dirty_y0 >= g_dirty_y1) {
        return;
    }
    for (int row = g_dirty_y0; row < g_dirty_y1; row++) {
        unsigned long off = (unsigned long)row *
                            (unsigned long)g_scr.pitch_px + g_dirty_x0;

        memcpy(g_front + off, g_scr.pixels + off,
               (size_t)(g_dirty_x1 - g_dirty_x0) * sizeof(unsigned int));
    }
    g_dirty_x0 = (int)g_scr.info.width;
    g_dirty_y0 = (int)g_scr.info.height;
    g_dirty_x1 = 0;
    g_dirty_y1 = 0;
}

static void fill(int x, int y, int w, int h, unsigned int rgb)
{
    mark_dirty(x, y, w, h);
    unsigned int color = pack(rgb);
    int x0 = x < g_clip_x0 ? g_clip_x0 : x;
    int y0 = y < g_clip_y0 ? g_clip_y0 : y;
    int x1 = x + w > g_clip_x1 ? g_clip_x1 : x + w;
    int y1 = y + h > g_clip_y1 ? g_clip_y1 : y + h;

    if (x0 < 0) {
        x0 = 0;
    }
    if (y0 < 0) {
        y0 = 0;
    }
    if (x1 > (int)g_scr.info.width) {
        x1 = (int)g_scr.info.width;
    }
    if (y1 > (int)g_scr.info.height) {
        y1 = (int)g_scr.info.height;
    }

    if (x0 < x1 && y0 < y1) {
        unsigned long pitch = (unsigned long)g_scr.pitch_px;
        unsigned long limit = pitch * (unsigned long)g_scr.info.height;
        unsigned long last = (unsigned long)(y1 - 1) * pitch +
                             (unsigned long)x1;

        if ((unsigned long)y0 >= (unsigned long)g_scr.info.height ||
            last > limit || x0 >= (int)g_scr.info.width) {
            return;
        }
    }
    for (int row = y0; row < y1; row++) {
        unsigned int *dst = g_scr.pixels +
            (unsigned long)row * (unsigned long)g_scr.pitch_px + x0;

        for (int col = x0; col < x1; col++) {
            *dst++ = color;
        }
    }
}

static unsigned int mix(unsigned int a, unsigned int b, int percent)
{
    unsigned int ar = (a >> 16) & 0xFF;
    unsigned int ag = (a >> 8) & 0xFF;
    unsigned int ab = a & 0xFF;
    unsigned int br = (b >> 16) & 0xFF;
    unsigned int bg = (b >> 8) & 0xFF;
    unsigned int bb = b & 0xFF;
    unsigned int r = ar + (int)(br - ar) * percent / 100;
    unsigned int g = ag + (int)(bg - ag) * percent / 100;
    unsigned int bl = ab + (int)(bb - ab) * percent / 100;

    return (r << 16) | (g << 8) | bl;
}

static void load_wallpaper(void)
{
    unsigned char header[12];
    unsigned char *p = header;
    int fd;
    unsigned int left;

    fd = (int)sys_open("/usr/share/wallpapers/default.wall", O_RDONLY);
    if (fd < 0) {
        return;
    }
    left = sizeof(header);
    while (left > 0) {
        long n = sys_read(fd, p, left);

        if (n <= 0) {
            sys_close(fd);
            return;
        }
        p += n;
        left -= (unsigned int)n;
    }
    if (memcmp(header, "ZWAL", 4) != 0 || header[4] != 1 || header[5] != 0) {
        sys_close(fd);
        return;
    }
    g_wall_w = (int)header[6] | ((int)header[7] << 8);
    g_wall_h = (int)header[8] | ((int)header[9] << 8);
    if (g_wall_w <= 0 || g_wall_h <= 0) {
        sys_close(fd);
        return;
    }

    {
        unsigned long bytes = (unsigned long)g_wall_w *
                              (unsigned long)g_wall_h * 3ul;
        unsigned char *image = (unsigned char *)sys_mmap(
            0, bytes, PROT_READ | PROT_WRITE,
            MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

        if (image == MAP_FAILED) {
            sys_close(fd);
            return;
        }
        p = image;
        left = (unsigned int)bytes;
        while (left > 0) {
            long n = sys_read(fd, p, left);

            if (n <= 0) {
                sys_close(fd);
                return;
            }
            p += n;
            left -= (unsigned int)n;
        }
        g_wall = image;
        g_wall_bytes = bytes;
        g_wall_ready = true;
    }
    sys_close(fd);

    /* Build the scale maps once; the compositor blits the same wallpaper
     * repeatedly while dragging a window. */
    if (g_wall_ready) {
        int width = (int)g_scr.info.width;
        int height = (int)g_scr.info.height;

        g_wall_sx = (int *)sys_mmap(0, (unsigned long)width * sizeof(int),
                                    PROT_READ | PROT_WRITE,
                                    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        g_wall_sy = (int *)sys_mmap(0, (unsigned long)height * sizeof(int),
                                    PROT_READ | PROT_WRITE,
                                    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (g_wall_sx == MAP_FAILED || g_wall_sy == MAP_FAILED) {
            g_wall_sx = 0;
            g_wall_sy = 0;
            return;
        }
        for (int x = 0; x < width; x++) {
            g_wall_sx[x] = x * g_wall_w / width;
        }
        for (int y = 0; y < height; y++) {
            g_wall_sy[y] = y * g_wall_h / height;
        }
    }
}

static void load_icons(void)
{
    unsigned char header[14];
    unsigned char *p = header;
    int fd;
    unsigned int left;

    fd = (int)sys_open("/usr/share/icons/zenku.icons", O_RDONLY);
    if (fd < 0) {
        return;
    }
    left = sizeof(header);
    while (left > 0) {
        long n = sys_read(fd, p, left);

        if (n <= 0) {
            sys_close(fd);
            return;
        }
        p += n;
        left -= (unsigned int)n;
    }
    if (memcmp(header, "ZICO", 4) != 0 || header[4] != 1 || header[5] != 0) {
        sys_close(fd);
        return;
    }
    g_icon_count = (int)header[6] | ((int)header[7] << 8);
    g_icon_w = (int)header[8] | ((int)header[9] << 8);
    g_icon_h = (int)header[10] | ((int)header[11] << 8);
    if (g_icon_count <= 0 || g_icon_w <= 0 || g_icon_h <= 0) {
        sys_close(fd);
        return;
    }

    {
        unsigned long bytes = (unsigned long)g_icon_count *
                              (unsigned long)g_icon_w *
                              (unsigned long)g_icon_h * 4ul;
        unsigned char *image = (unsigned char *)sys_mmap(
            0, bytes, PROT_READ | PROT_WRITE,
            MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

        if (image == MAP_FAILED) {
            sys_close(fd);
            return;
        }
        p = image;
        left = (unsigned int)bytes;
        while (left > 0) {
            long n = sys_read(fd, p, left);

            if (n <= 0) {
                sys_close(fd);
                return;
            }
            p += n;
            left -= (unsigned int)n;
        }
        g_icons = image;
        g_icons_ready = true;
    }
    sys_close(fd);
}

/*
 * Installed apps. Each /data/apps.d/<name>.app is a text file of key=value
 * lines (name, exec, width, height, icon). `install-browser` writes one so
 * the browser appears in the dock without being part of the read-only image.
 */
static int icon_for_name(const char *name)
{
    if (strcmp(name, "browser") == 0) {
        return 7; /* browser.png in the icon pack */
    }
    if (strcmp(name, "doom") == 0) {
        return 8; /* doom.png in the icon pack */
    }
    return ICON_MENU;
}

static void parse_app_file(const char *path)
{
    int fd = (int)sys_open(path, O_RDONLY);
    char buf[512];
    long n;
    char title[48] = "";
    char exec[256] = "";
    int w = 800;
    int h = 600;
    int icon = ICON_MENU;

    if (fd < 0) {
        return;
    }
    n = sys_read(fd, buf, sizeof(buf) - 1);
    sys_close(fd);
    if (n <= 0) {
        return;
    }
    buf[n] = '\0';

    for (char *line = buf; line && *line; ) {
        char *nl = strchr(line, '\n');
        char *eq;

        if (nl) {
            *nl = '\0';
        }
        eq = strchr(line, '=');
        if (eq) {
            *eq = '\0';
            {
                const char *k = line;
                const char *v = eq + 1;

                if (strcmp(k, "name") == 0) {
                    snprintf(title, sizeof(title), "%s", v);
                } else if (strcmp(k, "exec") == 0) {
                    snprintf(exec, sizeof(exec), "%s", v);
                } else if (strcmp(k, "width") == 0) {
                    w = atoi(v);
                } else if (strcmp(k, "height") == 0) {
                    h = atoi(v);
                } else if (strcmp(k, "icon") == 0) {
                    icon = icon_for_name(v);
                }
            }
        }
        line = nl ? nl + 1 : NULL;
    }

    if (title[0] && exec[0]) {
        app_add(title, exec, w, h, icon);
        printf("wm: installed app '%s' -> %s\n", title, exec);
    }
}

static void load_apps_dir(const char *dir)
{
    struct zenku_dirent de;

    for (unsigned i = 0;; i++) {
        char path[300];
        size_t len;

        if (sys_readdir(dir, i, &de) != 0) {
            break;
        }
        if (de.name_len == 0 || strcmp(de.name, ".") == 0 ||
            strcmp(de.name, "..") == 0) {
            continue;
        }
        len = strlen(de.name);
        if (len < 4 || strcmp(de.name + len - 4, ".app") != 0) {
            continue;
        }
        snprintf(path, sizeof(path), "%s/%s", dir, de.name);
        parse_app_file(path);
    }
}

static void load_installed_apps(void)
{
    /* /data persists when a data disk is present; /etc is the writable RAM
     * root filesystem, used when /data is unavailable or read-only. */
    load_apps_dir("/data/apps.d");
    load_apps_dir("/etc/apps.d");
}

static void apps_init(void)
{
    g_app_count = 0;
    app_add("Terminal", "/bin/term", 760, 460, 0);
    app_add("Files", "/bin/files", 660, 470, 1);
    app_add("Text Editor", "/bin/edit", 720, 500, 2);
    app_add("Calculator", "/bin/calc", 340, 440, 3);
    app_add("Settings", "/bin/settings", 560, 440, 4);
    app_add("About Zenku", "/bin/about", 520, 360, 5);
    load_installed_apps();
}

/* Blend RGBA icon `index` onto the framebuffer at (x, y). */
static void draw_icon(int index, int x, int y)
{
    const unsigned char *src;

    if (!g_icons_ready || index < 0 || index >= g_icon_count) {
        return;
    }
    mark_dirty(x, y, g_icon_w, g_icon_h);
    src = g_icons +
          (unsigned long)index * (unsigned long)g_icon_w *
          (unsigned long)g_icon_h * 4ul;

    for (int row = 0; row < g_icon_h; row++) {
        int py = y + row;

        if (py < g_clip_y0 || py >= g_clip_y1) {
            continue;
        }
        for (int col = 0; col < g_icon_w; col++) {
            int px = x + col;
            const unsigned char *p;
            unsigned int a;
            unsigned int *dst;

            if (px < g_clip_x0 || px >= g_clip_x1) {
                continue;
            }
            p = src + ((unsigned long)row * (unsigned long)g_icon_w +
                       (unsigned long)col) * 4ul;
            a = p[3];
            if (a == 0) {
                continue;
            }
            dst = &g_scr.pixels[(unsigned long)py *
                                (unsigned long)g_scr.pitch_px + px];
            if (a == 255) {
                *dst = pack((p[0] << 16) | (p[1] << 8) | p[2]);
            } else {
                unsigned int d = *dst;
                unsigned int dr = (d >> 16) & 0xFF;
                unsigned int dg = (d >> 8) & 0xFF;
                unsigned int db = d & 0xFF;
                unsigned int r = (p[0] * a + dr * (255 - a)) / 255;
                unsigned int g = (p[1] * a + dg * (255 - a)) / 255;
                unsigned int b = (p[2] * a + db * (255 - a)) / 255;

                *dst = pack((r << 16) | (g << 8) | b);
            }
        }
    }
}

static void wallpaper(int x, int y, int w, int h)
{
    int height = (int)g_scr.info.height;
    int width = (int)g_scr.info.width;
    const struct theme *t = theme();

    mark_dirty(x, y, w, h);
    if (g_wall_ready) {
        int x0 = x < g_clip_x0 ? g_clip_x0 : x;
        int y0 = y < g_clip_y0 ? g_clip_y0 : y;
        int x1 = x + w > g_clip_x1 ? g_clip_x1 : x + w;
        int y1 = y + h > g_clip_y1 ? g_clip_y1 : y + h;

        if (x0 < 0) {
            x0 = 0;
        }
        if (y0 < 0) {
            y0 = 0;
        }
        if (x1 > width) {
            x1 = width;
        }
        if (y1 > height) {
            y1 = height;
        }
        {
            unsigned long limit = (unsigned long)g_scr.info.size / 4;

            if (x0 < 0 || x1 < x0 || y0 < 0 || y1 > height ||
                g_scr.pitch_px <= 0 ||
                (unsigned long)y1 * (unsigned long)g_scr.pitch_px > limit) {
                g_running = 0;
                return;
            }
        }
        for (int row = y0; row < y1; row++) {
            int sy = g_wall_sy ? g_wall_sy[row]
                               : row * g_wall_h / height;
            const unsigned char *src = g_wall +
                (unsigned long)sy * (unsigned long)g_wall_w * 3;
            unsigned int *dst = g_scr.pixels +
                (unsigned long)row * (unsigned long)g_scr.pitch_px + x0;

            for (int col = x0; col < x1; col++) {
                int sx = g_wall_sx ? g_wall_sx[col]
                                   : col * g_wall_w / width;
                const unsigned char *p = src + (unsigned long)sx * 3;
                unsigned long off = (unsigned long)(p - g_wall);
                unsigned int rgb;

                if (off + 3 > g_wall_bytes) {
                    continue;
                }
                rgb = ((unsigned int)p[0] << 16) |
                      ((unsigned int)p[1] << 8) |
                      (unsigned int)p[2];

                dst[col - x0] = g_scr.standard ? rgb : pack(rgb);
            }
        }
        return;
    }

    for (int row = y; row < y + h; row++) {
        unsigned int color;

        if (row < 0 || row >= height) {
            continue;
        }
        color = mix(t->wall_top, t->wall_bottom, row * 100 / height);
        fill(x, row, w, 1, color);
    }
}

static void text(int x, int y, const char *s, unsigned int rgb)
{
    unsigned int color = pack(rgb);
    int x0 = x;
    int y0 = y;

    mark_dirty(x, y, (int)strlen(s) * 8, 16);
    while (*s) {
        const unsigned char *bitmap =
            zenku_font8x16 + (unsigned char)*s * 16;

        for (int row = 0; row < 16; row++) {
            unsigned char bits = bitmap[row];
            int py = y0 + row;

            if (!bits || py < g_clip_y0 || py >= g_clip_y1) {
                continue;
            }
            for (int col = 0; col < 8; col++) {
                int px = x0 + col;

                if ((bits & (0x80u >> col)) && px >= g_clip_x0 &&
                    px < g_clip_x1) {
                    g_scr.pixels[(unsigned long)py *
                                 (unsigned long)g_scr.pitch_px + px] = color;
                }
            }
        }
        x0 += 8;
        s++;
    }
}

static void text_n(int x, int y, const char *s, int max, unsigned int rgb)
{
    char buf[64];
    int n = 0;

    while (n < max && n < (int)sizeof(buf) - 1 && s[n]) {
        buf[n] = s[n];
        n++;
    }
    buf[n] = '\0';
    text(x, y, buf, rgb);
}

static int window_frame_x(const struct wm_window *w)
{
    return w->x - WM_BORDER;
}

static int window_frame_y(const struct wm_window *w)
{
    return w->y - WM_TITLE_H;
}

static int window_frame_w(const struct wm_window *w)
{
    return w->w + WM_BORDER * 2;
}

static int window_frame_h(const struct wm_window *w)
{
    return w->h + WM_TITLE_H + WM_BORDER;
}

/* Title-bar control x for index: 0 = minimize, 1 = maximize, 2 = close. */
static int window_control_x(const struct wm_window *w, int index)
{
    int fx = window_frame_x(w);
    int fw = window_frame_w(w);
    int close_x = fx + fw - WM_CLOSE_SIZE - 7;

    return close_x - (2 - index) * (WM_CLOSE_SIZE + 4);
}

static void draw_client(struct wm_window *w)
{
    int dx = w->x;
    int dy = w->y;
    int sx0 = dx < g_clip_x0 ? g_clip_x0 : dx;
    int sy0 = dy < g_clip_y0 ? g_clip_y0 : dy;
    int sx1 = dx + w->w > g_clip_x1 ? g_clip_x1 : dx + w->w;
    int sy1 = dy + w->h > g_clip_y1 ? g_clip_y1 : dy + w->h;

    if ((unsigned long)w->pixels < 0x600000000000UL) {
        return;
    }
    mark_dirty(dx, dy, w->w, w->h);

    if (sx0 < dx) {
        sx0 = dx;
    }
    if (sy0 < dy) {
        sy0 = dy;
    }
    if (sx1 > dx + w->w) {
        sx1 = dx + w->w;
    }
    if (sy1 > dy + w->h) {
        sy1 = dy + w->h;
    }
    if (sx0 >= sx1 || sy0 >= sy1) {
        return;
    }

    for (int row = sy0; row < sy1; row++) {
        const unsigned int *src = w->pixels +
            (unsigned long)(row - dy) * (unsigned long)w->stride +
            (unsigned long)(sx0 - dx);
        unsigned int *dst = g_scr.pixels +
            (unsigned long)row * (unsigned long)g_scr.pitch_px + sx0;
        int count = sx1 - sx0;

        if (g_scr.standard) {
            memcpy(dst, src, (size_t)count * sizeof(unsigned int));
        } else {
            for (int i = 0; i < count; i++) {
                dst[i] = pack(src[i]);
            }
        }
    }
}

static void draw_window(struct wm_window *w)
{
    const struct theme *t = theme();
    int fx;
    int fy;
    int fw;
    int fh;
    int title_color;

    if (!w->used || !w->created) {
        return;
    }
    fx = window_frame_x(w);
    fy = window_frame_y(w);
    fw = window_frame_w(w);
    fh = window_frame_h(w);

    /* soft drop shadow */
    fill(fx + 5, fy + 7, fw, fh, t->shadow);
    fill(fx, fy, fw, fh, t->edge);
    fill(fx + 1, fy + 1, w->w, WM_TITLE_H - 1,
         w->focused ? t->title_active : t->title_idle);
    fill(fx + 1, fy + 1, w->w, 2, w->focused ? t->accent_soft : t->edge);
    fill(fx + 1, fy + WM_TITLE_H, w->w, w->h, t->window_bg);

    title_color = w->focused ? t->text : t->dim;
    text_n(fx + 12, fy + 7, w->title,
           (w->w - 46) / 8 > 0 ? (w->w - 46) / 8 : 0, title_color);

    /* window controls: minimize, maximize, close */
    {
        int cy = fy + 8;
        int cs = WM_CLOSE_SIZE;
        int min_x = window_control_x(w, 0);
        int max_x = window_control_x(w, 1);
        int close_x = window_control_x(w, 2);

        fill(min_x, cy, cs, cs, t->title_active);
        fill(min_x + 3, cy + cs - 5, cs - 6, 2, t->dim);

        fill(max_x, cy, cs, cs, t->title_active);
        fill(max_x + 3, cy + 3, cs - 6, cs - 6, t->dim);
        fill(max_x + 4, cy + 4, cs - 8, cs - 8, t->title_active);

        fill(close_x, cy, cs, cs, t->title_active);
        text(close_x + 3, cy - 1, "x", t->danger);
    }

    draw_client(w);

    /* resize grip */
    if (!w->fixed) {
        for (int i = 0; i < 3; i++) {
            int gy = w->y + w->h - 5 - i * 4;
            int gx = w->x + w->w - 5 - i * 4;

            fill(gx - 6, gy, 7, 1, t->dim);
        }
    }
}

static int window_order[WM_MAX_WINDOWS];
static int window_order_count;

static void sort_windows(void)
{
    window_order_count = 0;
    for (int i = 0; i < WM_MAX_WINDOWS; i++) {
        if (!g_windows[i].used || !g_windows[i].created ||
            g_windows[i].minimized) {
            continue;
        }
        int pos = window_order_count++;

        while (pos > 0 &&
               g_windows[window_order[pos - 1]].z > g_windows[i].z) {
            window_order[pos] = window_order[pos - 1];
            pos--;
        }
        window_order[pos] = i;
    }
}

static void draw_windows(void)
{
    sort_windows();
    for (int i = 0; i < window_order_count; i++) {
        draw_window(&g_windows[window_order[i]]);
    }
}

static struct wm_window *top_window_at(int x, int y)
{
    struct wm_window *best = 0;

    for (int i = 0; i < WM_MAX_WINDOWS; i++) {
        struct wm_window *w = &g_windows[i];
        int fx;
        int fy;

        if (!w->used || !w->created) {
            continue;
        }
        fx = window_frame_x(w);
        fy = window_frame_y(w);
        if (x < fx || y < fy || x >= fx + window_frame_w(w) ||
            y >= fy + window_frame_h(w)) {
            continue;
        }
        if (!best || w->z > best->z) {
            best = w;
        }
    }
    return best;
}

static int slot_of(struct wm_window *w)
{
    if (!w || w < &g_windows[0] || w >= &g_windows[WM_MAX_WINDOWS]) {
        return -1;
    }
    return (int)(w - &g_windows[0]);
}

static void panel_clock(char *out)
{
    struct zenku_timespec ts;

    if (sys_clock_gettime(ZENKU_CLOCK_REALTIME, &ts) == 0) {
        long day = ts.tv_sec % 86400;

        if (day < 0) {
            day += 86400;
        }
        out[0] = (char)('0' + (day / 3600) / 10 % 10);
        out[1] = (char)('0' + (day / 3600) % 10);
        out[2] = ':';
        out[3] = (char)('0' + (day % 3600) / 60 / 10 % 10);
        out[4] = (char)('0' + (day % 3600) / 60 % 10);
        out[5] = '\0';
    } else {
        unsigned long uptime = sys_getticks() / 100;

        out[0] = (char)('0' + (uptime / 60) / 10 % 10);
        out[1] = (char)('0' + (uptime / 60) % 10);
        out[2] = ':';
        out[3] = (char)('0' + uptime % 60 / 10);
        out[4] = (char)('0' + uptime % 60 % 10);
        out[5] = '\0';
    }
}

/* Slot of the topmost window for app `index` (including minimized), or -1. */
static int app_slot(int index)
{
    int best = -1;
    int best_z = -1;

    for (int i = 0; i < WM_MAX_WINDOWS; i++) {
        struct wm_window *w = &g_windows[i];

        if (w->used && w->created && w->app == index && w->z > best_z) {
            best = i;
            best_z = w->z;
        }
    }
    return best;
}

#define DOCK_SLOT 36

static void draw_panel(void)
{
    const struct theme *t = theme();
    int sw = (int)g_scr.info.width;
    int sh = (int)g_scr.info.height;
    int py = sh - WM_PANEL_H;
    char clock_text[8];
    int x;

    fill(0, py, sw, WM_PANEL_H, t->panel);
    fill(0, py, sw, 1, t->panel_line);
    fill(0, py + WM_PANEL_H - 1, sw, 1, t->panel_line);

    /* launcher button */
    x = 10;
    fill(x, py + 8, DOCK_SLOT - 4, 28, g_menu_open ? t->panel_alt : t->panel);
    if (g_icons_ready && MENU_ICON < g_icon_count) {
        draw_icon(MENU_ICON, x + 4, py + 10);
    } else {
        fill(x + 8, py + 14, 14, 14, t->accent);
    }

    /* pinned apps: launch or focus, highlighted while open */
    x = 10 + DOCK_SLOT;
    for (int i = 0; i < g_app_count; i++) {
        int slot = app_slot(i);
        int open = slot >= 0;
        int focused = open && g_windows[slot].focused;

        fill(x, py + 8, DOCK_SLOT - 4, 28,
             focused ? t->title_active : (open ? t->panel_alt : t->panel));
        if (g_icons_ready && g_apps[i].icon < g_icon_count) {
            draw_icon(g_apps[i].icon, x + 4, py + 10);
        } else {
            fill(x + 8, py + 14, 14, 14, t->accent_soft);
        }
        if (open) {
            fill(x + 8, py + 34, DOCK_SLOT - 20, 2,
                 focused ? t->accent : t->dim);
        }
        x += DOCK_SLOT;
    }

    /* clock */
    panel_clock(clock_text);
    fill(sw - 78, py + 8, 68, 28, t->panel_alt);
    text(sw - 70, py + 14, clock_text, t->text);
    fill(sw - 20, py + 18, 8, 8, t->accent);
}

#define MENU_HEADER 26

/* Case-insensitive substring match for the launcher filter. */
static int title_has(const char *title, const char *q)
{
    if (!q[0]) {
        return 1;
    }
    for (int i = 0; title[i]; i++) {
        int j = 0;

        while (q[j] && title[i + j]) {
            char a = title[i + j];
            char b = q[j];

            if (a >= 'A' && a <= 'Z') {
                a = (char)(a - 'A' + 'a');
            }
            if (b >= 'A' && b <= 'Z') {
                b = (char)(b - 'A' + 'a');
            }
            if (a != b) {
                break;
            }
            j++;
        }
        if (!q[j]) {
            return 1;
        }
    }
    return 0;
}

static int menu_build(int *out)
{
    int n = 0;

    for (int i = 0; i < g_app_count; i++) {
        if (title_has(g_apps[i].title, g_menu_query)) {
            out[n++] = i;
        }
    }
    return n;
}

static void menu_geometry(int count, int *mx, int *my, int *mw, int *mh)
{
    int sh = (int)g_scr.info.height;
    int cells = count + 1;   /* apps plus the theme toggle */
    int rows = (cells + MENU_COLS - 1) / MENU_COLS;

    *mx = 10;
    *mw = MENU_COLS * MENU_CELL + MENU_PAD * 2;
    *mh = MENU_HEADER + rows * MENU_CELL + MENU_PAD * 2;
    *my = sh - WM_PANEL_H - *mh - 6;
}

static void draw_menu(void)
{
    const struct theme *t = theme();
    int items[WM_MAX_APPS];
    int count;
    int mx;
    int my;
    int mw;
    int mh;

    if (!g_menu_open) {
        return;
    }
    count = menu_build(items);
    menu_geometry(count, &mx, &my, &mw, &mh);

    fill(mx + 3, my + 4, mw, mh, t->shadow);
    fill(mx, my, mw, mh, t->panel_alt);
    fill(mx, my, mw, 2, t->accent);
    fill(mx, my + mh - 1, mw, 1, t->edge);
    fill(mx + mw - 1, my, 1, mh, t->edge);

    /* search header */
    fill(mx + 1, my + 2, mw - 2, MENU_HEADER - 2, t->panel);
    fill(mx + 1, my + MENU_HEADER, mw - 2, 1, t->edge);
    if (g_menu_qlen) {
        text(mx + MENU_PAD, my + 5, g_menu_query, t->text);
        fill(mx + MENU_PAD + g_menu_qlen * 8 + 1, my + 5, 1, 14, t->accent);
    } else {
        text(mx + MENU_PAD, my + 5, "Search", t->dim);
    }

    for (int i = 0; i <= count; i++) {
        int col = i % MENU_COLS;
        int row = i / MENU_COLS;
        int cx = mx + MENU_PAD + col * MENU_CELL;
        int cy = my + MENU_HEADER + MENU_PAD + row * MENU_CELL;

        if (i < count) {
            if (g_icons_ready && g_apps[items[i]].icon < g_icon_count) {
                draw_icon(g_apps[items[i]].icon, cx + (MENU_CELL - 24) / 2,
                          cy + (MENU_CELL - 24) / 2);
            } else {
                fill(cx + 16, cy + 16, 14, 14, t->accent_soft);
            }
        } else {
            /* Theme toggle: a half-filled disc, light on the right. */
            int cxr = cx + MENU_CELL / 2;
            int cyr = cy + MENU_CELL / 2;
            int r = 11;

            mark_dirty(cxr - r, cyr - r, r * 2 + 1, r * 2 + 1);
            for (int yy = -r; yy <= r; yy++) {
                for (int xx = -r; xx <= r; xx++) {
                    if (xx * xx + yy * yy <= r * r) {
                        unsigned int c = xx >= 0 ? t->text : t->dim;

                        g_scr.pixels[(unsigned long)(cyr + yy) *
                                     (unsigned long)g_scr.pitch_px +
                                     (cxr + xx)] = pack(c);
                    }
                }
            }
        }
    }
}

static void draw_notify(void)
{
    const struct theme *t = theme();
    int sw = (int)g_scr.info.width;
    int w = 300;
    int h = 42;
    int x = sw - w - 16;
    int y = 14;

    if (!g_notify_active) {
        return;
    }
    fill(x + 4, y + 5, w, h, t->shadow);
    fill(x, y, w, h, t->panel_alt);
    fill(x, y, 4, h, t->accent_soft);
    fill(x, y, w, 1, t->accent);
    text(x + 16, y + 6, "Notification", t->dim);
    text_n(x + 16, y + 22, g_notify, (w - 32) / 8, t->text);
}

static void draw_cursor(void)
{
    if (!g_cursor_visible) {
        return;
    }
    mark_dirty(g_cursor_x, g_cursor_y, CURSOR_W, CURSOR_H);
    for (int row = 0; row < CURSOR_H; row++) {
        for (int col = 0; col < CURSOR_W; col++) {
            int x = g_cursor_x + col;
            int y = g_cursor_y + row;
            char pixel = cursor_sprite[row][col];

            if (x < 0 || y < 0 || x >= (int)g_scr.info.width ||
                y >= (int)g_scr.info.height) {
                continue;
            }
            g_saved[row * CURSOR_W + col] =
                g_scr.pixels[(unsigned long)y *
                             (unsigned long)g_scr.pitch_px + x];
            if (pixel == 'X') {
                g_scr.pixels[(unsigned long)y *
                             (unsigned long)g_scr.pitch_px + x] =
                    pack(0x000000);
            } else if (pixel == '.') {
                g_scr.pixels[(unsigned long)y *
                             (unsigned long)g_scr.pitch_px + x] =
                    pack(0xFFFFFF);
            }
        }
    }
}

static void cursor_hide(void)
{
    if (!g_cursor_visible) {
        return;
    }
    mark_dirty(g_cursor_x, g_cursor_y, CURSOR_W, CURSOR_H);
    for (int row = 0; row < CURSOR_H; row++) {
        for (int col = 0; col < CURSOR_W; col++) {
            int x = g_cursor_x + col;
            int y = g_cursor_y + row;

            if (x < 0 || y < 0 || x >= (int)g_scr.info.width ||
                y >= (int)g_scr.info.height) {
                continue;
            }
            g_scr.pixels[(unsigned long)y *
                         (unsigned long)g_scr.pitch_px + x] =
                g_saved[row * CURSOR_W + col];
        }
    }
    g_cursor_visible = 0;
}

static void cursor_show(void)
{
    if (g_cursor_visible) {
        return;
    }
    g_cursor_visible = 1;
    draw_cursor();
}

static void clamp_cursor(void)
{
    if (g_cursor_x < 0) {
        g_cursor_x = 0;
    }
    if (g_cursor_y < 0) {
        g_cursor_y = 0;
    }
    if (g_cursor_x > (int)g_scr.info.width - 1) {
        g_cursor_x = (int)g_scr.info.width - 1;
    }
    if (g_cursor_y > (int)g_scr.info.height - 1) {
        g_cursor_y = (int)g_scr.info.height - 1;
    }
}

static void repaint(void)
{
    if ((unsigned long)g_scr.pixels < 0x600000000000UL) {
        g_running = 0;
        return;
    }
    /* A full repaint invalidates any save-under background. */
    drag_save_free();
    cursor_hide();
    clip_reset();
    wallpaper(0, 0, (int)g_scr.info.width,
              (int)g_scr.info.height - WM_PANEL_H);
    draw_windows();
    draw_panel();
    draw_menu();
    draw_notify();
    cursor_show();
}

/* Redraw the region without touching the cursor; callers that are already
 * inside a cursor_hide()/cursor_show() pair use this directly. */
static void repair_region(int x, int y, int w, int h)
{
    int sh = (int)g_scr.info.height;

    clip_reset();
    clip_set(x, y, w, h);
    wallpaper(x, y, w, h);
    draw_windows();
    if (y + h > sh - WM_PANEL_H) {
        draw_panel();
    }
    draw_menu();
    draw_notify();
    clip_reset();
}

static void repair(int x, int y, int w, int h)
{
    cursor_hide();
    repair_region(x, y, w, h);
    cursor_show();
}

static void notify(const char *message)
{
    int n = 0;

    while (message[n] && n < (int)sizeof(g_notify) - 1) {
        g_notify[n] = message[n];
        n++;
    }
    g_notify[n] = '\0';
    g_notify_until = now_ms() + 3000;
    g_notify_active = 1;
    repair((int)g_scr.info.width - 320, 8, 320, 56);
}

static void send_event(struct wm_window *w, unsigned int type, int x, int y,
                       unsigned int code, int value)
{
    struct zenku_win_event ev;

    if (!w || !w->used || !w->created || w->evt_fd < 0) {
        return;
    }
    ev.type = type;
    ev.id = w->id;
    ev.x = x;
    ev.y = y;
    ev.code = code;
    ev.value = value;
    sys_write(w->evt_fd, &ev, sizeof(ev));
}

static void close_window(int slot)
{
    struct wm_window *w;

    if (slot < 0 || slot >= WM_MAX_WINDOWS) {
        return;
    }
    w = &g_windows[slot];
    if (!w->used) {
        return;
    }
    if (w->req_fd >= 0) {
        sys_close(w->req_fd);
    }
    if (w->evt_fd >= 0) {
        sys_close(w->evt_fd);
    }
    if (w->shm_fd >= 0) {
        sys_close(w->shm_fd);
    }
    if (w->pid > 0) {
        sys_kill(w->pid, 15);
        sys_wait4(w->pid, 0, 0);
    }
    if (w->pixels) {
        sys_munmap(w->pixels,
                   (size_t)w->buf_w * (size_t)w->buf_h *
                   sizeof(unsigned int));
    }
    if (w->focused) {
        w->focused = false;
    }
    if (g_drag_slot == slot) {
        g_drag_slot = -1;
    }
    if (g_resize_slot == slot) {
        g_resize_slot = -1;
    }
    if (g_btn_slot == slot) {
        g_btn_slot = -1;
    }
    memset(w, 0, sizeof(*w));
    w->req_fd = -1;
    w->evt_fd = -1;
    w->shm_fd = -1;
    repaint();
}

static void focus_slot(int slot, bool raise)
{
    bool changed = false;

    for (int i = 0; i < WM_MAX_WINDOWS; i++) {
        struct wm_window *w = &g_windows[i];
        bool want = (i == slot && w->used && w->created);

        if (w->focused != want) {
            w->focused = want;
            changed = true;
            if (w->used && w->created) {
                send_event(w, ZENKU_WIN_EV_FOCUS, 0, 0, 0, want ? 1 : 0);
            }
        }
    }
    if (slot >= 0 && g_windows[slot].used && raise) {
        g_windows[slot].z = ++g_top_z;
    }
    if (changed) {
        repaint();
    }
}

/* Focus a freshly created window without a full repaint: repaint only the
 * title bars that lost focus, then draw the new window on top. */
static void focus_new_window(struct wm_window *w)
{
    cursor_hide();
    for (int i = 0; i < WM_MAX_WINDOWS; i++) {
        struct wm_window *o = &g_windows[i];

        if (o == w || !o->used || !o->created || !o->focused) {
            continue;
        }
        o->focused = false;
        send_event(o, ZENKU_WIN_EV_FOCUS, 0, 0, 0, 0);
        {
            int fx = window_frame_x(o);
            int fy = window_frame_y(o);
            int fw = window_frame_w(o);

            clip_reset();
            clip_set(fx, fy, fw, WM_TITLE_H + WM_BORDER);
            wallpaper(fx, fy, fw, WM_TITLE_H + WM_BORDER);
            draw_windows();
            clip_reset();
        }
    }
    w->focused = true;
    send_event(w, ZENKU_WIN_EV_FOCUS, 0, 0, 0, 1);
    w->z = ++g_top_z;
    clip_reset();
    draw_window(w);
    clip_reset();
    cursor_show();
}

static void minimize_window(int slot)
{
    struct wm_window *w = &g_windows[slot];
    struct wm_window *next = 0;

    if (!w->used || !w->created) {
        return;
    }
    w->minimized = true;
    w->focused = false;
    for (int i = 0; i < WM_MAX_WINDOWS; i++) {
        struct wm_window *o = &g_windows[i];

        if (o != w && o->used && o->created && !o->minimized &&
            (!next || o->z > next->z)) {
            next = o;
        }
    }
    if (next) {
        focus_slot(slot_of(next), true);
    } else {
        repaint();
    }
}

static void toggle_maximize(struct wm_window *w)
{
    struct zenku_win_event ev;

    if (!w->maximized) {
        int sw = (int)g_scr.info.width;
        int sh = (int)g_scr.info.height;
        int nw = sw - WM_BORDER * 2;
        int nh = sh - WM_PANEL_H - WM_TITLE_H - WM_BORDER;

        if (nw > w->buf_w) {
            nw = w->buf_w;
        }
        if (nh > w->buf_h) {
            nh = w->buf_h;
        }
        /* A client whose buffer is already its window size cannot grow; do
         * not pretend to maximize by moving it to the corner. */
        if (nw <= w->w && nh <= w->h) {
            return;
        }
        w->rx = w->x;
        w->ry = w->y;
        w->rw = w->w;
        w->rh = w->h;
        w->x = WM_BORDER;
        w->y = WM_TITLE_H;
        w->w = nw;
        w->h = nh;
        w->maximized = true;
    } else {
        w->x = w->rx;
        w->y = w->ry;
        w->w = w->rw;
        w->h = w->rh;
        w->maximized = false;
    }
    clamp_window(w);
    ev.type = ZENKU_WIN_EV_CONFIGURE;
    ev.id = w->id;
    ev.x = w->x;
    ev.y = w->y;
    ev.code = (unsigned int)w->w;
    ev.value = w->h;
    sys_write(w->evt_fd, &ev, sizeof(ev));
    repaint();
}

/* Alt+Tab: raise the bottom-most window to cycle through the stack. */
static void cycle_focus(void)
{
    int first;

    sort_windows();
    if (window_order_count < 2) {
        return;
    }
    first = window_order[0];
    focus_slot(first, true);
}

static void clamp_window(struct wm_window *w)
{
    int sh = (int)g_scr.info.height;
    int max_x = (int)g_scr.info.width - window_frame_w(w) - 1;
    int max_y = sh - WM_PANEL_H - w->h - WM_BORDER - 1;
    int min_x = WM_BORDER;
    int min_y = WM_TITLE_H;

    if (max_x < min_x) {
        max_x = min_x;
    }
    if (max_y < min_y) {
        max_y = min_y;
    }
    if (w->x < min_x) {
        w->x = min_x;
    }
    if (w->x > max_x) {
        w->x = max_x;
    }
    if (w->y < min_y) {
        w->y = min_y;
    }
    if (w->y > max_y) {
        w->y = max_y;
    }
}

static void handle_create(struct wm_window *w, const struct zenku_win_req *req)
{
    size_t bytes;

    if (w->created || req->w <= 0 || req->h <= 0 ||
        req->buf_w < req->w || req->buf_h < req->h ||
        req->buf_w > 2048 || req->buf_h > 1536 || !req->shm[0]) {
        return;
    }

    w->shm_fd = (int)sys_shm_open(req->shm, (long)strlen(req->shm));
    if (w->shm_fd < 0) {
        print("wm: window buffer missing\n");
        return;
    }
    bytes = (size_t)req->buf_w * (size_t)req->buf_h * sizeof(unsigned int);
    w->pixels = sys_mmap(0, bytes, PROT_READ | PROT_WRITE, MAP_SHARED,
                         w->shm_fd, 0);
    if (w->pixels == MAP_FAILED) {
        w->pixels = 0;
        sys_close(w->shm_fd);
        w->shm_fd = -1;
        print("wm: window buffer map failed\n");
        return;
    }

    w->stride = req->buf_w;
    w->buf_w = req->buf_w;
    w->buf_h = req->buf_h;
    w->w = req->w;
    w->h = req->h;
    w->fixed = (req->flags & ZENKU_WIN_FIXED) != 0;
    w->id = g_next_id++;
    w->created = true;
    w->z = ++g_top_z;
    memcpy(w->title, req->title, sizeof(w->title) - 1);
    w->title[sizeof(w->title) - 1] = '\0';
    clamp_window(w);

    send_event(w, ZENKU_WIN_EV_CONFIGURE, w->x, w->y,
               (unsigned int)w->w, w->h);
    send_event(w, ZENKU_WIN_EV_THEME, 0, 0, 0, g_theme);
    send_event(w, ZENKU_WIN_EV_FOCUS, 0, 0, 0, 1);
    focus_new_window(w);
}

static void handle_request(int slot, const struct zenku_win_req *req)
{
    struct wm_window *w = &g_windows[slot];

    switch (req->type) {
    case ZENKU_WIN_CREATE:
        handle_create(w, req);
        break;
    case ZENKU_WIN_COMMIT: {
        /* Only the client surface changed, so redraw the windows over the
         * client rect (respecting z-order) without touching the wallpaper. */
        if (w->created && w->pixels) {
            cursor_hide();
            clip_reset();
            clip_set(w->x, w->y, w->w, w->h);
            draw_windows();
            clip_reset();
            cursor_show();
        }
        break;
    }
    case ZENKU_WIN_DESTROY:
        close_window(slot);
        break;
    case ZENKU_WIN_SET_TITLE:
        memcpy(w->title, req->title, sizeof(w->title) - 1);
        w->title[sizeof(w->title) - 1] = '\0';
        repaint();
        break;
    case ZENKU_WIN_SET_THEME:
        apply_theme(req->x);
        repaint();
        break;
    case ZENKU_WIN_LAUNCH: {
        char line[ZENKU_WIN_TITLE];
        char *arg = 0;
        const char *base;
        const char *title = "Window";
        int ww = 720;
        int wh = 480;

        memcpy(line, req->title, sizeof(line) - 1);
        line[sizeof(line) - 1] = '\0';
        for (int i = 0; line[i]; i++) {
            if (line[i] == ' ') {
                line[i] = '\0';
                arg = line + i + 1;
                break;
            }
        }
        if (strncmp(line, "/bin/", 5) != 0) {
            break;
        }
        base = line + 5;
        if (strcmp(base, "edit") == 0) {
            title = "Text Editor";
            ww = 720;
            wh = 500;
        } else if (strcmp(base, "files") == 0) {
            title = "Files";
            ww = 660;
            wh = 470;
        } else if (strcmp(base, "calc") == 0) {
            title = "Calculator";
            ww = 340;
            wh = 440;
        } else if (strcmp(base, "settings") == 0) {
            title = "Settings";
            ww = 560;
            wh = 440;
        } else if (strcmp(base, "term") == 0) {
            title = "Terminal";
            ww = 760;
            wh = 460;
        } else if (strcmp(base, "about") == 0) {
            title = "About Zenku";
            ww = 520;
            wh = 360;
        }
        spawn_client(line, arg, title, ww, wh, -1);
        repaint();
        break;
    }
    default:
        break;
    }
}

static void pump_requests(int slot)
{
    struct wm_window *w = &g_windows[slot];

    if (!w->used) {
        return;
    }
    for (;;) {
        unsigned char tmp[128];
        long n = sys_read(w->req_fd, tmp, sizeof(tmp));

        if (n == 0) {
            close_window(slot);
            return;
        }
        if (n < 0) {
            return;
        }
        if (w->reqlen + (int)n > WM_REQ_MAX) {
            w->reqlen = 0;
        }
        memcpy(w->reqbuf + w->reqlen, tmp, (size_t)n);
        w->reqlen += (int)n;

        while (w->reqlen >= (int)sizeof(struct zenku_win_req)) {
            struct zenku_win_req req;

            memcpy(&req, w->reqbuf, sizeof(req));
            memmove(w->reqbuf, w->reqbuf + sizeof(req),
                    (size_t)(w->reqlen - (int)sizeof(req)));
            w->reqlen -= (int)sizeof(req);
            handle_request(slot, &req);
            if (!w->used) {
                return;
            }
        }
    }
}

static int spawn_client(const char *path, const char *arg, const char *title,
                        int w, int h, int app)
{
    int slot = -1;
    int req_pipe[2];
    int evt_pipe[2];
    long pid;

    for (int i = 0; i < WM_MAX_WINDOWS; i++) {
        if (!g_windows[i].used) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        notify("Too many windows");
        return -1;
    }
    if (sys_pipe(req_pipe) != 0 || sys_pipe(evt_pipe) != 0) {
        notify("Cannot create window pipes");
        return -1;
    }

    pid = sys_fork();
    if (pid == 0) {
        sys_dup2(req_pipe[1], ZENKU_WIN_REQ_FD);
        sys_dup2(evt_pipe[0], ZENKU_WIN_EVT_FD);
        for (int fd = 5; fd < 32; fd++) {
            sys_close(fd);
        }
        {
            char *argv[3];

            argv[0] = (char *)path;
            argv[1] = (char *)arg;
            argv[2] = 0;
            sys_execve(path, argv, 0);
        }
        sys_exit(127);
    }
    sys_close(req_pipe[1]);
    sys_close(evt_pipe[0]);

    if (pid < 0) {
        sys_close(req_pipe[0]);
        sys_close(evt_pipe[1]);
        notify("Cannot start application");
        return -1;
    }

    memset(&g_windows[slot], 0, sizeof(g_windows[slot]));
    g_windows[slot].used = true;
    g_windows[slot].pid = (int)pid;
    g_windows[slot].req_fd = req_pipe[0];
    g_windows[slot].evt_fd = evt_pipe[1];
    g_windows[slot].shm_fd = -1;
    g_windows[slot].w = w;
    g_windows[slot].h = h;
    g_windows[slot].x = 70 + (slot * 48) % 260;
    g_windows[slot].y = 70 + (slot * 36) % 180;
    g_windows[slot].app = app;
    strncpy(g_windows[slot].title, title, sizeof(g_windows[slot].title) - 1);
    clamp_window(&g_windows[slot]);
    notify(title);
    return slot;
}

/* Theme choice persists on the writable data volume when one is present. */
#define THEME_FILE "/data/.zenku-theme"

static void load_theme(void)
{
    char c;
    int fd = (int)sys_open(THEME_FILE, O_RDONLY);

    if (fd < 0) {
        return;
    }
    if (sys_read(fd, &c, 1) == 1) {
        g_theme = (c == '1') ? 1 : 0;
    }
    sys_close(fd);
}

static void save_theme(void)
{
    char c = g_theme ? '1' : '0';
    int fd = (int)sys_open(THEME_FILE, O_WRONLY | O_CREAT | O_TRUNC);

    if (fd < 0) {
        return;
    }
    sys_write(fd, &c, 1);
    sys_close(fd);
}

static void apply_theme(int theme)
{
    theme &= 1;
    if (theme == g_theme) {
        return;
    }
    g_theme = theme;
    for (int i = 0; i < WM_MAX_WINDOWS; i++) {
        if (g_windows[i].used && g_windows[i].created) {
            send_event(&g_windows[i], ZENKU_WIN_EV_THEME, 0, 0, 0, g_theme);
        }
    }
    save_theme();
    notify(g_theme ? "Light theme" : "Dark theme");
}

static void menu_click(int mx, int my)
{
    int items[WM_MAX_APPS];
    int count = menu_build(items);
    int mx0;
    int my0;
    int mw;
    int mh;
    int col;
    int row;
    int item;

    menu_geometry(count, &mx0, &my0, &mw, &mh);
    if (mx < mx0 || mx >= mx0 + mw || my < my0 || my >= my0 + mh) {
        g_menu_open = false;
        repaint();
        return;
    }
    if (my < my0 + MENU_HEADER) {
        return;   /* header row holds no item */
    }
    col = (mx - mx0 - MENU_PAD) / MENU_CELL;
    row = (my - my0 - MENU_HEADER - MENU_PAD) / MENU_CELL;
    item = row * MENU_COLS + col;
    if (col < 0 || col >= MENU_COLS || row < 0 || item < 0 || item > count) {
        return;
    }
    g_menu_open = false;
    if (item < count) {
        int a = items[item];

        spawn_client(g_apps[a].path, 0, g_apps[a].title,
                     g_apps[a].w, g_apps[a].h, a);
    } else {
        apply_theme(g_theme ^ 1);
    }
    repaint();
}

static void panel_click(int mx, int my)
{
    int sh = (int)g_scr.info.height;
    int py = sh - WM_PANEL_H;

    if (my < py) {
        return;
    }
    /* launcher button */
    if (mx >= 10 && mx < 10 + DOCK_SLOT) {
        g_menu_open = !g_menu_open;
        if (g_menu_open) {
            g_menu_qlen = 0;
            g_menu_query[0] = '\0';
            /* Re-scan installed apps so an app installed since startup shows
             * up without restarting the desktop. */
            apps_init();
        }
        repaint();
        return;
    }
    /* pinned apps */
    {
        int x = 10 + DOCK_SLOT;

        for (int i = 0; i < g_app_count; i++) {
            if (mx >= x && mx < x + DOCK_SLOT - 4) {
                int slot = app_slot(i);

                if (slot >= 0) {
                    g_windows[slot].minimized = false;
                    focus_slot(slot, true);
                    repaint();
                } else {
                    spawn_client(g_apps[i].path, 0, g_apps[i].title,
                                 g_apps[i].w, g_apps[i].h, i);
                    repaint();
                }
                return;
            }
            x += DOCK_SLOT;
        }
    }
}

static void window_button(struct wm_window *w, int slot, int mx, int my,
                          int button, int down)
{
    int fy = window_frame_y(w);

    if (button == ZENKU_BTN_LEFT && down) {
        int cy = fy + 8;
        int min_x = window_control_x(w, 0);
        int max_x = window_control_x(w, 1);
        int close_x = window_control_x(w, 2);

        if (my >= cy && my < cy + WM_CLOSE_SIZE) {
            if (mx >= close_x && mx < close_x + WM_CLOSE_SIZE) {
                send_event(w, ZENKU_WIN_EV_CLOSE, 0, 0, 0, 0);
                close_window(slot);
                return;
            }
            if (mx >= max_x && mx < max_x + WM_CLOSE_SIZE) {
                toggle_maximize(w);
                return;
            }
            if (mx >= min_x && mx < min_x + WM_CLOSE_SIZE) {
                minimize_window(slot);
                return;
            }
        }
        if (my < w->y) {
            focus_slot(slot, true);
            g_drag_slot = slot;
            g_grab_dx = mx - w->x;
            g_grab_dy = my - w->y;
            drag_save_begin(w);
            return;
        }
        if (!w->fixed && mx >= w->x + w->w - WM_GRIP_SIZE &&
            my >= w->y + w->h - WM_GRIP_SIZE) {
            focus_slot(slot, true);
            g_resize_slot = slot;
            g_resize_w = w->w;
            g_resize_h = w->h;
            g_resize_mx = mx;
            g_resize_my = my;
            return;
        }
        focus_slot(slot, true);
        g_btn_slot = slot;
    }

    if (button != ZENKU_BTN_LEFT && down) {
        focus_slot(slot, true);
    }
    if (mx >= w->x && my >= w->y && mx < w->x + w->w &&
        my < w->y + w->h) {
        send_event(w, ZENKU_WIN_EV_BUTTON, mx - w->x, my - w->y, button,
                   down);
        if (button == ZENKU_BTN_LEFT && !down) {
            g_btn_slot = -1;
        }
    }
}

static void mouse_button(int button, int down)
{
    int mx = g_cursor_x;
    int my = g_cursor_y;
    int sh = (int)g_scr.info.height;

    if (button == ZENKU_BTN_LEFT) {
        if (down) {
            g_buttons |= 1u << ZENKU_BTN_LEFT;
        } else {
            g_buttons &= ~(1u << ZENKU_BTN_LEFT);
        }
    } else if (button == ZENKU_BTN_RIGHT) {
        if (down) {
            g_buttons |= 1u << ZENKU_BTN_RIGHT;
        } else {
            g_buttons &= ~(1u << ZENKU_BTN_RIGHT);
        }
    } else {
        if (down) {
            g_buttons |= 1u << ZENKU_BTN_MIDDLE;
        } else {
            g_buttons &= ~(1u << ZENKU_BTN_MIDDLE);
        }
    }

    if (button == ZENKU_BTN_LEFT && down) {
        if (g_menu_open) {
            if (my >= sh - WM_PANEL_H) {
                if (mx >= 10 && mx < 122) {
                    g_menu_open = false;
                    repaint();
                    return;
                }
                g_menu_open = false;
                panel_click(mx, my);
                repaint();
                return;
            }
            menu_click(mx, my);
            return;
        }
        if (my >= sh - WM_PANEL_H) {
            panel_click(mx, my);
            return;
        }
        {
            struct wm_window *w = top_window_at(mx, my);

            if (w) {
                window_button(w, slot_of(w), mx, my, button, down);
                return;
            }
        }
        g_menu_open = false;
        focus_slot(-1, false);
        repaint();
        return;
    }

    if (button == ZENKU_BTN_LEFT && !down) {
        if (g_drag_slot >= 0) {
            g_drag_slot = -1;
            drag_save_free();
            return;
        }
        if (g_resize_slot >= 0) {
            g_resize_slot = -1;
            return;
        }
        if (g_btn_slot >= 0 && g_windows[g_btn_slot].used) {
            struct wm_window *w = &g_windows[g_btn_slot];

            if (mx >= w->x && my >= w->y && mx < w->x + w->w &&
                my < w->y + w->h) {
                send_event(w, ZENKU_WIN_EV_BUTTON, mx - w->x, my - w->y,
                           button, down);
            }
            g_btn_slot = -1;
        }
        return;
    }

    {
        struct wm_window *w = top_window_at(mx, my);

        if (w && mx >= w->x && my >= w->y && mx < w->x + w->w &&
            my < w->y + w->h) {
            send_event(w, ZENKU_WIN_EV_BUTTON, mx - w->x, my - w->y,
                       button, down);
        }
    }
}

/* Rect covered by a window frame plus its drop shadow. The size is fixed by
 * the window, not its position, so the save-under buffer stays consistent;
 * the blits clip to the screen instead. */
static void window_drag_rect(const struct wm_window *w, int *rx, int *ry,
                             int *rw, int *rh)
{
    *rx = window_frame_x(w);
    *ry = window_frame_y(w);
    *rw = window_frame_w(w) + 6;
    *rh = window_frame_h(w) + 8;
}

static void drag_save_free(void)
{
    if (g_drag_save) {
        sys_munmap(g_drag_save,
                   (size_t)g_drag_save_w * (size_t)g_drag_save_h * 4ul);
        g_drag_save = 0;
    }
}

static void drag_save_capture(struct wm_window *w)
{
    int rx;
    int ry;
    int rw;
    int rh;
    int width = (int)g_scr.info.width;
    int height = (int)g_scr.info.height;

    if (!g_drag_save) {
        return;
    }
    window_drag_rect(w, &rx, &ry, &rw, &rh);
    if (rw != g_drag_save_w || rh != g_drag_save_h) {
        return;
    }
    for (int row = 0; row < rh; row++) {
        int sy = ry + row;
        unsigned int *d = g_drag_save + (unsigned long)row * (unsigned long)rw;

        if (sy < 0 || sy >= height) {
            continue;
        }
        for (int col = 0; col < rw; col++) {
            int sx = rx + col;

            if (sx < 0 || sx >= width) {
                continue;
            }
            d[col] = g_scr.pixels[(unsigned long)sy *
                                  (unsigned long)g_scr.pitch_px + sx];
        }
    }
    g_drag_save_x = rx;
    g_drag_save_y = ry;
}

static void drag_save_begin(struct wm_window *w)
{
    int rx;
    int ry;
    int rw;
    int rh;
    size_t bytes;

    drag_save_free();
    window_drag_rect(w, &rx, &ry, &rw, &rh);
    if (rw <= 0 || rh <= 0) {
        return;
    }
    bytes = (size_t)rw * (size_t)rh * sizeof(unsigned int);
    g_drag_save = (unsigned int *)sys_mmap(0, bytes,
                                           PROT_READ | PROT_WRITE,
                                           MAP_PRIVATE | MAP_ANONYMOUS,
                                           -1, 0);
    if (g_drag_save == MAP_FAILED) {
        g_drag_save = 0;
        return;
    }
    g_drag_save_w = rw;
    g_drag_save_h = rh;

    /* Capture the background under the window: rebuild the wallpaper and the
     * other windows in its rect (so the dragged window's own pixels are not
     * saved), grab that, then draw the window back on top. */
    cursor_hide();
    clip_reset();
    clip_set(rx, ry, rw, rh);
    wallpaper(rx, ry, rw, rh);
    sort_windows();
    for (int i = 0; i < window_order_count; i++) {
        struct wm_window *o = &g_windows[window_order[i]];

        if (o != w) {
            draw_window(o);
        }
    }
    drag_save_capture(w);
    draw_window(w);
    clip_reset();
    cursor_show();
}

static void drag_save_restore(void)
{
    int width = (int)g_scr.info.width;
    int height = (int)g_scr.info.height;

    if (!g_drag_save) {
        return;
    }
    mark_dirty(g_drag_save_x, g_drag_save_y, g_drag_save_w, g_drag_save_h);
    for (int row = 0; row < g_drag_save_h; row++) {
        int sy = g_drag_save_y + row;
        const unsigned int *s = g_drag_save +
            (unsigned long)row * (unsigned long)g_drag_save_w;

        if (sy < 0 || sy >= height) {
            continue;
        }
        for (int col = 0; col < g_drag_save_w; col++) {
            int sx = g_drag_save_x + col;

            if (sx < 0 || sx >= width) {
                continue;
            }
            g_scr.pixels[(unsigned long)sy * (unsigned long)g_scr.pitch_px +
                         sx] = s[col];
        }
    }
}

static void mouse_motion(void)
{
    struct wm_window *w;

    if (g_drag_slot >= 0 && g_windows[g_drag_slot].used) {
        w = &g_windows[g_drag_slot];
        {
            int old_x = w->x;
            int old_y = w->y;

            w->x = g_cursor_x - g_grab_dx;
            w->y = g_cursor_y - g_grab_dy;
            clamp_window(w);
            if (old_x != w->x || old_y != w->y) {
                if (g_drag_save) {
                    /* Restore what was under the window, capture the new
                     * background, then redraw just the window. No wallpaper
                     * blit, so the window never blinks out. The cursor is
                     * hidden for the whole move by move_cursor(). */
                    drag_save_restore();
                    drag_save_capture(w);
                    draw_window(w);
                } else {
                    int fw = window_frame_w(w);
                    int fh = window_frame_h(w);
                    int ox = old_x - WM_BORDER;
                    int oy = old_y - WM_TITLE_H;
                    int nx = w->x - WM_BORDER;
                    int ny = w->y - WM_TITLE_H;
                    int x0 = ox < nx ? ox : nx;
                    int y0 = oy < ny ? oy : ny;
                    int x1 = (ox + fw) > (nx + fw) ? ox + fw : nx + fw;
                    int y1 = (oy + fh) > (ny + fh) ? oy + fh : ny + fh;

                    repair_region(x0, y0, x1 - x0, y1 - y0);
                }
            }
        }
        return;
    }

    if (g_resize_slot >= 0 && g_windows[g_resize_slot].used) {
        struct zenku_win_event ev;
        int new_w;
        int new_h;

        w = &g_windows[g_resize_slot];
        new_w = g_resize_w + (g_cursor_x - g_resize_mx);
        new_h = g_resize_h + (g_cursor_y - g_resize_my);
        if (new_w < WM_MIN_W) {
            new_w = WM_MIN_W;
        }
        if (new_h < WM_MIN_H) {
            new_h = WM_MIN_H;
        }
        if (new_w > w->buf_w) {
            new_w = w->buf_w;
        }
        if (new_h > w->buf_h) {
            new_h = w->buf_h;
        }
        if (new_w != w->w || new_h != w->h) {
            int ofx = window_frame_x(w);
            int ofy = window_frame_y(w);
            int ofw = window_frame_w(w);
            int ofh = window_frame_h(w);

            w->w = new_w;
            w->h = new_h;
            clamp_window(w);
            ev.type = ZENKU_WIN_EV_CONFIGURE;
            ev.id = w->id;
            ev.x = w->x;
            ev.y = w->y;
            ev.code = (unsigned int)w->w;
            ev.value = w->h;
            sys_write(w->evt_fd, &ev, sizeof(ev));
            {
                int nfx = window_frame_x(w);
                int nfy = window_frame_y(w);
                int nfw = window_frame_w(w);
                int nfh = window_frame_h(w);
                int x0 = ofx < nfx ? ofx : nfx;
                int y0 = ofy < nfy ? ofy : nfy;
                int x1 = (ofx + ofw) > (nfx + nfw) ? ofx + ofw : nfx + nfw;
                int y1 = (ofy + ofh) > (nfy + nfh) ? ofy + ofh : nfy + nfh;

                repair_region(x0, y0, x1 - x0, y1 - y0);
            }
        }
        return;
    }

    {
        struct wm_window *hit = top_window_at(g_cursor_x, g_cursor_y);

        if (hit && g_cursor_x >= hit->x && g_cursor_y >= hit->y &&
            g_cursor_x < hit->x + hit->w &&
            g_cursor_y < hit->y + hit->h) {
            send_event(hit, ZENKU_WIN_EV_POINTER, g_cursor_x - hit->x,
                       g_cursor_y - hit->y, g_buttons, 0);
        }
    }
}

static const char g_map_base[128] = {
    [0x01] = 27,  [0x02] = '1', [0x03] = '2', [0x04] = '3',
    [0x05] = '4', [0x06] = '5', [0x07] = '6', [0x08] = '7',
    [0x09] = '8', [0x0A] = '9', [0x0B] = '0', [0x0C] = '-',
    [0x0D] = '=', [0x0E] = '\b', [0x0F] = '\t',
    [0x10] = 'q', [0x11] = 'w', [0x12] = 'e', [0x13] = 'r',
    [0x14] = 't', [0x15] = 'y', [0x16] = 'u', [0x17] = 'i',
    [0x18] = 'o', [0x19] = 'p', [0x1A] = '[', [0x1B] = ']',
    [0x1C] = '\n', [0x1E] = 'a', [0x1F] = 's', [0x20] = 'd',
    [0x21] = 'f', [0x22] = 'g', [0x23] = 'h', [0x24] = 'j',
    [0x25] = 'k', [0x26] = 'l', [0x27] = ';', [0x28] = '\'',
    [0x29] = '`', [0x2B] = '\\', [0x2C] = 'z', [0x2D] = 'x',
    [0x2E] = 'c', [0x2F] = 'v', [0x30] = 'b', [0x31] = 'n',
    [0x32] = 'm', [0x33] = ',', [0x34] = '.', [0x35] = '/',
    [0x37] = '*', [0x39] = ' ',
};

static const char g_map_shift[128] = {
    [0x01] = 27,  [0x02] = '!', [0x03] = '@', [0x04] = '#',
    [0x05] = '$', [0x06] = '%', [0x07] = '^', [0x08] = '&',
    [0x09] = '*', [0x0A] = '(', [0x0B] = ')', [0x0C] = '_',
    [0x0D] = '+', [0x0E] = '\b', [0x0F] = '\t',
    [0x10] = 'Q', [0x11] = 'W', [0x12] = 'E', [0x13] = 'R',
    [0x14] = 'T', [0x15] = 'Y', [0x16] = 'U', [0x17] = 'I',
    [0x18] = 'O', [0x19] = 'P', [0x1A] = '{', [0x1B] = '}',
    [0x1C] = '\n', [0x1E] = 'A', [0x1F] = 'S', [0x20] = 'D',
    [0x21] = 'F', [0x22] = 'G', [0x23] = 'H', [0x24] = 'J',
    [0x25] = 'K', [0x26] = 'L', [0x27] = ':', [0x28] = '"',
    [0x29] = '~', [0x2B] = '|', [0x2C] = 'Z', [0x2D] = 'X',
    [0x2E] = 'C', [0x2F] = 'V', [0x30] = 'B', [0x31] = 'N',
    [0x32] = 'M', [0x33] = '<', [0x34] = '>', [0x35] = '?',
    [0x37] = '*', [0x39] = ' ',
};

static struct wm_window *focused_window(void)
{
    for (int i = 0; i < WM_MAX_WINDOWS; i++) {
        if (g_windows[i].used && g_windows[i].focused) {
            return &g_windows[i];
        }
    }
    return 0;
}

static void send_focus_key(unsigned int code)
{
    struct wm_window *w = focused_window();

    if (w) {
        send_event(w, ZENKU_WIN_EV_KEY, 0, 0, code, 1);
    }
}

static void key_event(unsigned int scancode)
{
    unsigned int code = scancode & 0x7F;
    bool released = (scancode & 0x80) != 0;
    char ch = 0;
    struct wm_window *target = 0;

    if (code == 0xE0) {
        g_extended = 1;
        return;
    }
    if (g_extended) {
        g_extended = 0;
        if (!released) {
            switch (code) {
            case 0x48:
                send_focus_key(ZENKU_KEY_UP);
                break;
            case 0x50:
                send_focus_key(ZENKU_KEY_DOWN);
                break;
            case 0x4B:
                send_focus_key(ZENKU_KEY_LEFT);
                break;
            case 0x4D:
                send_focus_key(ZENKU_KEY_RIGHT);
                break;
            case 0x1D:
                send_focus_key(ZENKU_KEY_CTRL);
                break;
            default:
                break;
            }
        }
        return;
    }
    if (code == 0x2A || code == 0x36) {
        g_shift = !released;
        return;
    }
    if (code == 0x1D) {
        g_ctrl = !released;
        if (!released) {
            send_focus_key(ZENKU_KEY_CTRL);
        }
        return;
    }
    if (code == 0x38) {
        g_alt = !released;
        return;
    }
    if (code == 0x3A) {
        if (!released) {
            g_caps = !g_caps;
        }
        return;
    }
    if (released) {
        return;
    }

    (void)g_alt;
    switch (code) {
    case 0x48:
        send_focus_key(ZENKU_KEY_UP);
        return;
    case 0x50:
        send_focus_key(ZENKU_KEY_DOWN);
        return;
    case 0x4B:
        send_focus_key(ZENKU_KEY_LEFT);
        return;
    case 0x4D:
        send_focus_key(ZENKU_KEY_RIGHT);
        return;
    default:
        break;
    }
    ch = g_shift ? g_map_shift[code] : g_map_base[code];
    if (!ch) {
        return;
    }
    if (g_caps && ch >= 'a' && ch <= 'z') {
        ch = (char)(ch - 'a' + 'A');
    }
    if (g_ctrl && ch >= 'a' && ch <= 'z') {
        ch = (char)(ch - 'a' + 1);
    }
    if (g_alt && ch == '\t') {
        cycle_focus();
        return;
    }
    if (g_menu_open) {
        if (ch == 27) {
            g_menu_open = false;
        } else if (ch == '\b') {
            if (g_menu_qlen > 0) {
                g_menu_query[--g_menu_qlen] = '\0';
            }
        } else if (ch == '\n') {
            int items[WM_MAX_APPS];
            int count = menu_build(items);

            g_menu_open = false;
            if (count > 0) {
                int a = items[0];

                spawn_client(g_apps[a].path, 0, g_apps[a].title,
                             g_apps[a].w, g_apps[a].h, a);
            }
        } else if (ch >= 32 && ch <= 126 &&
                   g_menu_qlen < (int)sizeof(g_menu_query) - 1) {
            g_menu_query[g_menu_qlen++] = ch;
            g_menu_query[g_menu_qlen] = '\0';
        }
        repaint();
        return;
    }

    for (int i = 0; i < WM_MAX_WINDOWS; i++) {
        if (g_windows[i].used && g_windows[i].focused) {
            target = &g_windows[i];
            break;
        }
    }
    if (target) {
        send_event(target, ZENKU_WIN_EV_KEY, 0, 0, (unsigned char)ch, 1);
        return;
    }
    if ((unsigned char)ch == 27) {
        g_running = 0;
    }
}

static void handle_key_input(long key_fd)
{
    struct zenku_input_event ev;

    while (sys_read((int)key_fd, &ev, sizeof(ev)) == (long)sizeof(ev)) {
        if (ev.type == ZENKU_EV_KEY) {
            key_event(ev.code);
        }
    }
}

static void move_cursor(int dx, int dy)
{
    /* Keep the cursor hidden across the whole move so the window redraw and
     * the sprite never interleave (which made it blink). */
    cursor_hide();
    g_cursor_x += dx;
    g_cursor_y += dy;
    clamp_cursor();
    mouse_motion();
    cursor_show();
}

static void handle_mouse_input(long mouse_fd)
{
    struct zenku_input_event ev;
    int dx = 0;
    int dy = 0;

    while (sys_read((int)mouse_fd, &ev, sizeof(ev)) == (long)sizeof(ev)) {
        if (ev.type == ZENKU_EV_REL) {
            if (ev.code == ZENKU_REL_X) {
                dx += ev.value;
            } else if (ev.code == ZENKU_REL_Y) {
                dy += ev.value;
            }
        } else if (ev.type == ZENKU_EV_BTN) {
            /* Flush pending motion before a click so the hit test uses the
             * pointer's real position, then coalesce the rest of the burst. */
            if (dx || dy) {
                move_cursor(dx, dy);
                dx = 0;
                dy = 0;
            }
            mouse_button((int)ev.code, ev.value);
        }
    }
    if (dx || dy) {
        move_cursor(dx, dy);
    }
}

int main(long argc, char **argv)
{
    long fb_fd;
    long key_fd;
    long mouse_fd;
    struct zenku_pollfd fds[WM_MAX_WINDOWS + 2];
    int poll_slots[WM_MAX_WINDOWS];
    bool clock_dirty = true;
    char last_clock[8] = {0, 0, 0, 0, 0, 0, 0, 0};

    (void)argc;
    (void)argv;

    fb_fd = sys_open("/dev/fb0", O_RDWR);
    if (fb_fd < 0) {
        print("wm: cannot open /dev/fb0\n");
        return 1;
    }
    if (sys_ioctl((int)fb_fd, ZENKU_FBIO_GET_INFO, &g_scr.info) != 0 ||
        g_scr.info.width == 0 || g_scr.info.height == 0) {
        print("wm: framebuffer info unavailable\n");
        return 1;
    }
    g_scr.pitch_px = (int)(g_scr.info.pitch / 4);
    g_scr.standard = g_scr.info.red_pos == 16 && g_scr.info.red_size == 8 &&
                     g_scr.info.green_pos == 8 && g_scr.info.green_size == 8 &&
                     g_scr.info.blue_pos == 0 && g_scr.info.blue_size == 8;
    g_front = sys_mmap(0, g_scr.info.size, PROT_READ | PROT_WRITE,
                       MAP_SHARED, (int)fb_fd, 0);
    if (g_front == MAP_FAILED) {
        print("wm: framebuffer mmap failed\n");
        return 1;
    }
    /* Render into an off-screen buffer and present dirty rects in one pass, so
     * a partial redraw is never visible tearing on the scanned-out screen. */
    g_scr.pixels = sys_mmap(0, g_scr.info.size, PROT_READ | PROT_WRITE,
                            MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (g_scr.pixels == MAP_FAILED) {
        print("wm: back buffer mmap failed\n");
        return 1;
    }
    g_dirty_x0 = (int)g_scr.info.width;
    g_dirty_y0 = (int)g_scr.info.height;
    g_dirty_x1 = 0;
    g_dirty_y1 = 0;

    key_fd = sys_open("/dev/input/event0", O_RDONLY);
    mouse_fd = sys_open("/dev/input/mouse0", O_RDONLY);
    if (key_fd < 0 || mouse_fd < 0) {
        print("wm: input devices unavailable\n");
        return 1;
    }
    for (int i = 0; i < WM_MAX_WINDOWS; i++) {
        g_windows[i].req_fd = -1;
        g_windows[i].evt_fd = -1;
        g_windows[i].shm_fd = -1;
    }

    g_cursor_x = (int)g_scr.info.width / 2;
    g_cursor_y = (int)g_scr.info.height / 2;
    load_wallpaper();
    load_icons();
    apps_init();
    load_theme();
    repaint();
    present();
    print("wm: desktop running\n");

    while (g_running) {
        int count = 0;
        int slot_count = 0;
        long ready;
        unsigned long now;
        char clock_text[8];

        fds[count].fd = (int)key_fd;
        fds[count].events = ZENKU_POLLIN;
        fds[count].revents = 0;
        count++;
        fds[count].fd = (int)mouse_fd;
        fds[count].events = ZENKU_POLLIN;
        fds[count].revents = 0;
        count++;

        for (int i = 0; i < WM_MAX_WINDOWS; i++) {
            if (!g_windows[i].used) {
                continue;
            }
            fds[count].fd = g_windows[i].req_fd;
            fds[count].events = ZENKU_POLLIN;
            fds[count].revents = 0;
            poll_slots[slot_count++] = i;
            count++;
        }

        ready = sys_poll(fds, (unsigned long)count, 100);
        if (ready < 0) {
            print("wm: poll failed\n");
            break;
        }

        if (fds[0].revents & ZENKU_POLLIN) {
            handle_key_input(key_fd);
        }
        if (fds[1].revents & ZENKU_POLLIN) {
            handle_mouse_input(mouse_fd);
        }
        for (int i = 0; i < slot_count; i++) {
            if (fds[i + 2].revents) {
                pump_requests(poll_slots[i]);
            }
        }

        now = now_ms();
        if (g_notify_active && now >= g_notify_until) {
            g_notify_active = 0;
            repair((int)g_scr.info.width - 320, 8, 320, 56);
        }
        panel_clock(clock_text);
        if (clock_dirty || memcmp(clock_text, last_clock, 6) != 0) {
            memcpy(last_clock, clock_text, 6);
            clock_dirty = false;
            repair((int)g_scr.info.width - 90,
                   (int)g_scr.info.height - WM_PANEL_H,
                   90, WM_PANEL_H);
        }

        /* Blit everything drawn this iteration in one pass. */
        present();
    }

    cursor_hide();
    print("wm: exiting\n");
    return 0;
}
