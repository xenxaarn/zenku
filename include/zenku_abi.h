#ifndef ZENKU_ABI_H
#define ZENKU_ABI_H

/*
 * Shared device and IPC ABI between the kernel and userland. This header is
 * intentionally self-contained: it uses only plain C types so both the
 * freestanding kernel and the userland libc can include it.
 */

/* ioctl(2) requests. */
#define ZENKU_FBIO_GET_INFO 0x4600

struct zenku_fb_info {
    unsigned int width;
    unsigned int height;
    unsigned int pitch;  /* bytes per scanline */
    unsigned int bpp;
    unsigned int size;   /* pitch * height */
    unsigned char red_pos;
    unsigned char red_size;
    unsigned char green_pos;
    unsigned char green_size;
    unsigned char blue_pos;
    unsigned char blue_size;
};

/* Network address (AF_INET). Ports and addresses are in network byte order. */
struct zenku_sockaddr_in {
    unsigned short sin_family;
    unsigned short sin_port;
    unsigned int sin_addr;
    unsigned char sin_zero[8];
};

/* Input event types. */
#define ZENKU_EV_SYN 0
#define ZENKU_EV_KEY 1
#define ZENKU_EV_REL 2
#define ZENKU_EV_BTN 3

/* Relative axes. */
#define ZENKU_REL_X     0
#define ZENKU_REL_Y     1
#define ZENKU_REL_WHEEL 8

/* Buttons. */
#define ZENKU_BTN_LEFT   1
#define ZENKU_BTN_RIGHT  2
#define ZENKU_BTN_MIDDLE 3

/*
 * Keyboard events carry raw PS/2 set-1 scancodes in `code`; the release bit
 * (0x80) is preserved and `value` is 1 for press and 0 for release.
 */
struct zenku_input_event {
    unsigned short type;
    unsigned short code;
    int value;
    unsigned int time_ms;
};

/* poll(2). */
#define ZENKU_POLLIN  0x0001
#define ZENKU_POLLOUT 0x0004
#define ZENKU_POLLERR 0x0008
#define ZENKU_POLLHUP 0x0010
#define ZENKU_POLLNVAL 0x0020

struct zenku_pollfd {
    int fd;
    short events;
    short revents;
};

/* clock_gettime(2) clocks. */
#define ZENKU_CLOCK_REALTIME  0
#define ZENKU_CLOCK_MONOTONIC 1

struct zenku_timespec {
    long tv_sec;
    long tv_nsec;
};

/* Shared memory object flags. */
#define ZENKU_SHM_ANON 0

/*
 * Window protocol between the userland compositor and its clients.
 *
 * A client inherits two descriptors on exec: fd 3 is the request pipe (the
 * client writes zenku_win_req records) and fd 4 is the event pipe (the client
 * reads zenku_win_event records). Pixel buffers live in named shared-memory
 * objects; the client creates one before sending CREATE and the compositor
 * attaches to it by name.
 */
#define ZENKU_WIN_REQ_FD 3
#define ZENKU_WIN_EVT_FD 4

#define ZENKU_WIN_SHM_NAME 32
#define ZENKU_WIN_TITLE    48

/* Request types. */
#define ZENKU_WIN_CREATE    1
#define ZENKU_WIN_COMMIT    2
#define ZENKU_WIN_DESTROY   3
#define ZENKU_WIN_SET_TITLE 4
#define ZENKU_WIN_SET_THEME 5  /* req.x: 0 = dark, 1 = light */
#define ZENKU_WIN_LAUNCH    6  /* req.title: "path [arg]" */

/* Event types. */
#define ZENKU_WIN_EV_CONFIGURE 1
#define ZENKU_WIN_EV_DAMAGE    2
#define ZENKU_WIN_EV_FOCUS     3
#define ZENKU_WIN_EV_POINTER   4
#define ZENKU_WIN_EV_BUTTON    5
#define ZENKU_WIN_EV_KEY       6
#define ZENKU_WIN_EV_CLOSE     7
#define ZENKU_WIN_EV_THEME     8

/* Non-printable keys are delivered in ev.code above the ASCII range. */
#define ZENKU_KEY_UP           0xE0
#define ZENKU_KEY_DOWN         0xE1
#define ZENKU_KEY_LEFT         0xE2
#define ZENKU_KEY_RIGHT        0xE3
#define ZENKU_KEY_CTRL         0xE4

/* Window flags (reserved for future use). */
#define ZENKU_WIN_FIXED 0x0001

struct zenku_win_req {
    unsigned int type;
    unsigned int id;   /* ignored for CREATE; assigned by the compositor */
    int x;
    int y;
    int w;      /* visible client area requested by the client */
    int h;
    int buf_w;  /* allocated shared-memory surface (>= w, h) */
    int buf_h;
    unsigned int flags;
    char shm[ZENKU_WIN_SHM_NAME];
    char title[ZENKU_WIN_TITLE];
};

struct zenku_win_event {
    unsigned int type;
    unsigned int id;
    int x;
    int y;
    unsigned int code;
    int value;
};

/* Client pixel buffers are 32-bit 0x00RRGGBB, one word per pixel. */
#define ZENKU_WIN_PIXEL(r, g, b) \
    (((unsigned int)(r) << 16) | ((unsigned int)(g) << 8) | (unsigned int)(b))

#endif /* ZENKU_ABI_H */
