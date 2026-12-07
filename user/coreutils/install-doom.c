#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <zenku.h>

#include "fetch.h"

/*
 * install-doom: make Doom available in the dock.
 *
 *   install-doom [wad-url]
 *
 * The game binary is bundled in the ISO at /pkg/doom; it is copied to
 * /data/pkg/doom/doom and an app manifest is written. The Freedoom WAD is
 * too large to ship in the image, so it is downloaded from wad-url (a raw
 * .wad over http/https) or expected at /data/pkg/doom/freedoom1.wad.
 */

#define DOOM_SRC      "/pkg/doom"
#define DOOM_DIR      "/data/pkg/doom"
#define DOOM_DST      "/data/pkg/doom/doom"
#define DOOM_WAD      "/data/pkg/doom/freedoom1.wad"
#define MANIFEST_DATA "/data/apps.d/doom.app"
#define MANIFEST_ETC  "/etc/apps.d/doom.app"

/* The ISO keeps the WAD out of the image, so a bare `install-doom` fetches it
 * from the matching release asset. */
#define DEFAULT_WAD_URL \
    "https://codeberg.org/xenxaarn/zenku/releases/download/v0.7.0/freedoom1.wad"

static int write_all(int fd, const char *buf, long len)
{
    long off = 0;
    int stalls = 0;

    while (off < len) {
        long w = sys_write(fd, buf + off, (size_t)(len - off));

        if (w > 0) {
            off += w;
            stalls = 0;
            continue;
        }
        if (w == 0 || w == -EAGAIN) {
            if (++stalls > 64) {
                return -EIO;
            }
            sys_yield();
            continue;
        }
        return (int)w;
    }
    return 0;
}

static int write_manifest_at(const char *path, const char *text, int length)
{
    int fd = (int)sys_open(path, O_WRONLY | O_CREAT | O_TRUNC);

    if (fd < 0) {
        return fd;
    }
    if (write_all(fd, text, length) != 0) {
        sys_close(fd);
        sys_unlink(path);
        return -EIO;
    }
    sys_close(fd);
    return 0;
}

static int write_manifest(const char *exec)
{
    char text[128];
    int length;
    int rc;

    length = snprintf(text, sizeof(text),
                      "name=Doom\n"
                      "exec=%s\n"
                      "width=640\n"
                      "height=400\n"
                      "icon=doom\n", exec);
    if (length < 0 || length >= (int)sizeof(text)) {
        return -1;
    }
    sys_mkdir("/data/apps.d", 0755);
    rc = write_manifest_at(MANIFEST_DATA, text, length);
    if (rc == 0) {
        return 0;
    }
    sys_mkdir("/etc/apps.d", 0755);
    return write_manifest_at(MANIFEST_ETC, text, length) == 0 ? 0 : -1;
}

static int copy_file(const char *src_path, const char *dst_path)
{
    char buf[4096];
    long total = 0;
    long n;
    int src;
    int fd;
    int rc = 0;

    src = (int)sys_open(src_path, O_RDONLY);
    if (src < 0) {
        printf("install-doom: no bundled binary (%s)\n", src_path);
        return 2;
    }
    sys_unlink(dst_path);
    fd = (int)sys_open(dst_path, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) {
        sys_close(src);
        return fd;
    }
    while ((n = sys_read(src, buf, sizeof(buf))) > 0) {
        int w = write_all(fd, buf, n);

        if (w != 0) {
            rc = w;
            break;
        }
        total += n;
    }
    if (n < 0 && rc == 0) {
        rc = (int)n;
    }
    sys_close(src);
    sys_close(fd);
    if (rc != 0) {
        sys_unlink(dst_path);
        return rc;
    }
    printf("install-doom: installed %s (%ld bytes)\n", dst_path, total);
    return 0;
}

static int download_wad(const char *url)
{
    struct fetch *f = NULL;
    static char buf[32768];
    long total = 0;
    long n;
    int fd;
    int attempt;

    fd = (int)sys_open(DOOM_WAD, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) {
        printf("install-doom: %s is not writable (%d)\n", DOOM_WAD, fd);
        return 1;
    }
    for (attempt = 0; attempt < 2; attempt++) {
        f = fetch_open(url);
        if (f) {
            break;
        }
        if (attempt == 0) {
            printf("install-doom: network error (%s); retrying\n",
                   fetch_strerror(fetch_last_error()));
        }
    }
    if (!f) {
        int err = fetch_last_error();

        printf("install-doom: cannot open %s (%s, %d)\n", url,
               fetch_strerror(err), err);
        sys_close(fd);
        return 1;
    }
    printf("install-doom: %s [HTTP %d]\n", fetch_url(f), fetch_status(f));
    while ((n = fetch_read(f, buf, sizeof(buf))) > 0) {
        int w = write_all(fd, buf, n);

        if (w != 0) {
            printf("install-doom: write failed (%d) at %ld bytes\n", w, total);
            sys_close(fd);
            fetch_close(f);
            sys_unlink(DOOM_WAD);
            return 1;
        }
        total += n;
    }
    if (n < 0) {
        printf("install-doom: download failed (%s, %d) at %ld bytes\n",
               fetch_strerror(fetch_last_error()), fetch_last_error(), total);
        sys_close(fd);
        fetch_close(f);
        sys_unlink(DOOM_WAD);
        return 1;
    }
    sys_close(fd);
    fetch_close(f);
    printf("install-doom: wrote %ld bytes to %s\n", total, DOOM_WAD);
    return 0;
}

static int wad_present(void)
{
    int fd = (int)sys_open(DOOM_WAD, O_RDONLY);

    if (fd >= 0) {
        sys_close(fd);
        return 1;
    }
    fd = (int)sys_open("/data/freedoom1.wad", O_RDONLY);
    if (fd >= 0) {
        sys_close(fd);
        return 1;
    }
    return 0;
}

int main(long argc, char **argv)
{
    const char *exec = DOOM_DST;
    int rc;

    sys_mkdir("/data/pkg", 0755);
    sys_mkdir(DOOM_DIR, 0755);

    rc = copy_file(DOOM_SRC, DOOM_DST);
    if (rc != 0) {
        printf("install-doom: cannot install to %s; using %s in place\n",
               DOOM_DST, DOOM_SRC);
        exec = DOOM_SRC;
    }

    if (argc > 1) {
        if (download_wad(argv[1]) != 0) {
            printf("install-doom: WAD download failed; Doom cannot start\n");
            return 1;
        }
    } else if (!wad_present()) {
        printf("install-doom: fetching Freedoom WAD...\n");
        if (download_wad(DEFAULT_WAD_URL) != 0) {
            printf("install-doom: no WAD. Place freedoom1.wad in %s\n",
                   DOOM_DIR);
            printf("              or run: install-doom <wad-url>\n");
        }
    }

    if (write_manifest(exec) != 0) {
        printf("install-doom: cannot write the dock manifest\n");
        return 1;
    }
    if (!wad_present()) {
        return 1;
    }
    printf("install-doom: done; open the launcher to start Doom\n");
    return 0;
}
