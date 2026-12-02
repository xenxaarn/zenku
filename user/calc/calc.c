#include <font8x16.h>
#include <gui.h>
#include <string.h>
#include <zenku.h>

/*
 * Calculator: integer fixed-point arithmetic (two decimal places) with both
 * mouse and keyboard input.
 */

#define CALC_BUF_W  360
#define CALC_BUF_H  460
#define CALC_WANT_W 340
#define CALC_WANT_H 440

#define PAD      10
#define DISPLAY_H 112
#define GRID_Y   122
#define BTN_H    52
#define BTN_GAP  6
#define STATUS_H 22

struct button {
    const char *label;
    char action;
    int span;
};

static const struct button g_buttons[5][4] = {
    { { "C", 'C', 1 }, { "DEL", 'B', 1 }, { "/", '/', 1 }, { "*", '*', 1 } },
    { { "7", '7', 1 }, { "8", '8', 1 }, { "9", '9', 1 }, { "-", '-', 1 } },
    { { "4", '4', 1 }, { "5", '5', 1 }, { "6", '6', 1 }, { "+", '+', 1 } },
    { { "1", '1', 1 }, { "2", '2', 1 }, { "3", '3', 1 }, { "=", '=', 1 } },
    { { "0", '0', 2 }, { ".", '.', 1 }, { "=", '=', 1 } },
};

static long g_acc;
static char g_op;
static char g_entry[24];
static int g_entry_len;
static int g_error;
static int g_theme;
static int g_pressed_row = -1;
static int g_pressed_col = -1;

static void big_text(struct gui_window *win, int x, int y, const char *s,
                     int scale, unsigned int rgb)
{
    while (*s) {
        const unsigned char *bitmap = zenku_font8x16 + (unsigned char)*s * 16;

        for (int row = 0; row < 16; row++) {
            unsigned char bits = bitmap[row];

            if (!bits) {
                continue;
            }
            for (int col = 0; col < 8; col++) {
                if (bits & (0x80u >> col)) {
                    gui_fill(win, x + col * scale, y + row * scale,
                             scale, scale, rgb);
                }
            }
        }
        x += 8 * scale;
        s++;
    }
}

static void format_value(char *out, long value)
{
    char digits[24];
    int n = 0;
    int pos = 0;
    int neg = value < 0;
    long whole;
    int frac;

    if (neg) {
        value = -value;
    }
    whole = value / 100;
    frac = (int)(value % 100);

    if (whole == 0) {
        digits[n++] = '0';
    }
    while (whole > 0) {
        digits[n++] = (char)('0' + whole % 10);
        whole /= 10;
    }
    if (neg) {
        out[pos++] = '-';
    }
    while (n > 0) {
        out[pos++] = digits[--n];
    }
    if (frac) {
        out[pos++] = '.';
        if (frac >= 10) {
            out[pos++] = (char)('0' + frac / 10);
            if (frac % 10) {
                out[pos++] = (char)('0' + frac % 10);
            }
        } else {
            out[pos++] = (char)('0' + frac);
        }
    }
    out[pos] = '\0';
}

static long parse_entry(void)
{
    long whole = 0;
    int frac = 0;
    int frac_digits = 0;
    int dot = 0;

    for (int i = 0; i < g_entry_len; i++) {
        char c = g_entry[i];

        if (c == '.') {
            dot = 1;
        } else if (c >= '0' && c <= '9') {
            if (!dot) {
                whole = whole * 10 + (c - '0');
            } else if (frac_digits < 2) {
                frac = frac * 10 + (c - '0');
                frac_digits++;
            }
        }
    }
    if (frac_digits == 1) {
        frac *= 10;
    }
    return whole * 100 + frac;
}

static long apply(long a, char op, long b)
{
    switch (op) {
    case '+':
        return a + b;
    case '-':
        return a - b;
    case '*':
        return (a * b) / 100;
    case '/':
        if (b == 0) {
            g_error = 1;
            return 0;
        }
        return (a * 100) / b;
    default:
        return b;
    }
}

static void clear_all(void)
{
    g_acc = 0;
    g_op = 0;
    g_entry_len = 0;
    g_entry[0] = '\0';
    g_error = 0;
}

static void commit_entry(void)
{
    long value = g_entry_len ? parse_entry() : g_acc;

    if (g_op) {
        g_acc = apply(g_acc, g_op, value);
        g_op = 0;
    } else {
        g_acc = value;
    }
    g_entry_len = 0;
    g_entry[0] = '\0';
}

static void press(char action)
{
    if (g_error && action != 'C') {
        clear_all();
    }
    if (action >= '0' && action <= '9') {
        if (g_entry_len < (int)sizeof(g_entry) - 1) {
            g_entry[g_entry_len++] = action;
            g_entry[g_entry_len] = '\0';
        }
        return;
    }
    if (action == '.') {
        if (g_entry_len == 0) {
            g_entry[g_entry_len++] = '0';
            g_entry[g_entry_len] = '\0';
        }
        for (int i = 0; i < g_entry_len; i++) {
            if (g_entry[i] == '.') {
                return;
            }
        }
        if (g_entry_len < (int)sizeof(g_entry) - 1) {
            g_entry[g_entry_len++] = '.';
            g_entry[g_entry_len] = '\0';
        }
        return;
    }
    if (action == 'C') {
        clear_all();
        return;
    }
    if (action == 'B') {
        if (g_entry_len > 0) {
            g_entry[--g_entry_len] = '\0';
        } else {
            g_acc = 0;
        }
        return;
    }
    if (action == '+' || action == '-' || action == '*' || action == '/') {
        long value = g_entry_len ? parse_entry() : g_acc;

        if (g_op) {
            g_acc = apply(g_acc, g_op, value);
        } else {
            g_acc = value;
        }
        g_entry_len = 0;
        g_entry[0] = '\0';
        if (!g_error) {
            g_op = action;
        }
        return;
    }
    if (action == '=') {
        commit_entry();
    }
}

static void button_rect(int row, int col, int *bx, int *by, int *bw, int *bh)
{
    int gap = BTN_GAP;
    int width = (CALC_WANT_W - PAD * 2 - gap * 3) / 4;
    int span = g_buttons[row][col].span;
    int x = PAD;

    /* Skip past earlier buttons, honoring their spans (row 4's "0" spans
     * two columns, so "." and "=" sit in the last two slots). */
    for (int i = 0; i < col; i++) {
        int s = g_buttons[row][i].span;

        if (s == 0) {
            continue;
        }
        x += width * s + gap * (s - 1) + gap;
    }
    *bx = x;
    *by = GRID_Y + row * (BTN_H + gap);
    *bw = width * span + gap * (span - 1);
    *bh = BTN_H;
}

static void paint(struct gui_window *win)
{
    struct gui_palette p;
    char display[32];

    gui_palette(g_theme, &p);
    gui_clear(win, p.bg);

    gui_fill(win, 0, 0, win->width, DISPLAY_H, p.panel);

    if (g_error) {
        strcpy(display, "Error");
    } else if (g_entry_len) {
        strncpy(display, g_entry, sizeof(display) - 1);
        display[sizeof(display) - 1] = '\0';
    } else {
        format_value(display, g_acc);
    }
    {
        int scale = gui_text_width(display) * 2 + 24 < win->width ? 2 : 1;
        int tw = gui_text_width(display) * scale;

        big_text(win, win->width - PAD - tw, 40, display, scale,
                 g_error ? p.accent_soft : p.text);
    }

    if (g_op) {
        char op[2] = { g_op, '\0' };

        gui_text(win, PAD, 20, op, p.dim);
    }

    for (int row = 0; row < 5; row++) {
        for (int col = 0; col < 4; col++) {
            const struct button *b = &g_buttons[row][col];
            int bx;
            int by;
            int bw;
            int bh;
            int active = row == g_pressed_row && col == g_pressed_col;
            int primary = b->action == '=';

            if (b->span == 0) {
                continue;
            }
            button_rect(row, col, &bx, &by, &bw, &bh);
            if (primary) {
                gui_fill(win, bx, by, bw, bh, active ? p.accent_soft : p.accent);
                gui_text(win, bx + (bw - gui_text_width(b->label)) / 2,
                         by + (bh - 16) / 2, b->label, p.bg);
            } else {
                gui_fill(win, bx, by, bw, bh, active ? p.selection : p.panel_alt);
                gui_frame(win, bx, by, bw, bh, p.edge);
                gui_text(win, bx + (bw - gui_text_width(b->label)) / 2,
                         by + (bh - 16) / 2, b->label,
                         (b->action >= '0' && b->action <= '9') ? p.text : p.dim);
            }
        }
    }

    gui_fill(win, 0, win->height - STATUS_H, win->width, STATUS_H, p.panel);
    gui_text(win, PAD, win->height - STATUS_H + 3, "Enter equals  C clears",
             p.dim);
}

int main(long argc, char **argv)
{
    struct gui_window win;
    struct zenku_win_event ev;
    int running = 1;
    int dirty = 1;

    (void)argc;
    (void)argv;

    if (gui_connect(&win, CALC_BUF_W, CALC_BUF_H, CALC_WANT_W, CALC_WANT_H,
                    ZENKU_WIN_FIXED, "Calculator") != 0) {
        return 1;
    }
    g_theme = win.theme;
    clear_all();

    while (running) {
        if (dirty) {
            paint(&win);
            gui_commit(&win);
            dirty = 0;
        }
        if (gui_wait(&win, &ev, 100) != 0) {
            continue;
        }
        switch (ev.type) {
        case ZENKU_WIN_EV_BUTTON: {
            int hit = -1;

            g_pressed_row = -1;
            g_pressed_col = -1;
            for (int row = 0; row < 5 && hit < 0; row++) {
                for (int col = 0; col < 4; col++) {
                    int bx;
                    int by;
                    int bw;
                    int bh;

                    if (g_buttons[row][col].span == 0) {
                        continue;
                    }
                    button_rect(row, col, &bx, &by, &bw, &bh);
                    if (ev.x >= bx && ev.x < bx + bw && ev.y >= by &&
                        ev.y < by + bh) {
                        g_pressed_row = row;
                        g_pressed_col = col;
                        if (ev.value) {
                            press(g_buttons[row][col].action);
                        }
                        hit = 1;
                        break;
                    }
                }
            }
            dirty = 1;
            break;
        }
        case ZENKU_WIN_EV_KEY:
            if (ev.value == 0) {
                break;
            }
            if (ev.code == 27) {
                running = 0;
            } else if (ev.code == '\n' || ev.code == '=') {
                press('=');
                dirty = 1;
            } else if (ev.code == '\b' || ev.code == 0x7F) {
                press('B');
                dirty = 1;
            } else if (ev.code == 'c' || ev.code == 'C') {
                press('C');
                dirty = 1;
            } else if (ev.code == '+' || ev.code == '-' || ev.code == '*' ||
                       ev.code == '/' || ev.code == '.' ||
                       (ev.code >= '0' && ev.code <= '9')) {
                press((char)ev.code);
                dirty = 1;
            }
            break;
        case ZENKU_WIN_EV_THEME:
            g_theme = ev.value;
            win.theme = ev.value;
            dirty = 1;
            break;
        case ZENKU_WIN_EV_CLOSE:
            running = 0;
            break;
        default:
            break;
        }
    }

    gui_destroy(&win);
    return 0;
}
