#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <zenku.h>

#include "fetch.h"

/*
 * install-browser: make the browser available in the dock.
 *
 *   install-browser [url]
 *
 * With no argument it uses the package bundled in the ISO at /pkg/browser;
 * with a URL it downloads the package. It copies to /data/pkg/browser when
 * /data accepts it, then writes an app manifest. If the copy cannot be
 * written (no data disk, or a full/read-only filesystem) it still registers
 * the bundled package in place, so installing is always one command.
 */

#define BROWSER_DST     "/data/pkg/browser"
#define BROWSER_BUNDLED "/pkg/browser"
#define MANIFEST_DATA   "/data/apps.d/browser.app"
#define MANIFEST_ETC    "/etc/apps.d/browser.app"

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
                      "name=Browser\n"
                      "exec=%s\n"
                      "width=820\n"
                      "height=620\n"
                      "icon=browser\n", exec);
    if (length < 0 || length >= (int)sizeof(text)) {
        return -1;
    }

    /* Prefer the persistent data volume, but always leave a manifest the
     * compositor can find: the RAM root filesystem is a valid fallback. */
    sys_mkdir("/data/apps.d", 0755);
    rc = write_manifest_at(MANIFEST_DATA, text, length);
    if (rc == 0) {
        return 0;
    }
    sys_mkdir("/etc/apps.d", 0755);
    return write_manifest_at(MANIFEST_ETC, text, length) == 0 ? 0 : -1;
}

static int install_bundled(void)
{
    const char *exec = BROWSER_BUNDLED;
    char buf[4096];
    long total = 0;
    long n;
    int src;
    int fd;
    int rc = 0;

    src = (int)sys_open(BROWSER_BUNDLED, O_RDONLY);
    if (src < 0) {
        printf("install-browser: no bundled package (%s)\n", BROWSER_BUNDLED);
        return 2;
    }
    sys_mkdir("/data/pkg", 0755);
    sys_mkdir("/data/apps.d", 0755);

    /* Drop a partial file from an earlier attempt so the copy starts clean. */
    sys_unlink(BROWSER_DST);
    fd = (int)sys_open(BROWSER_DST, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) {
        printf("install-browser: %s is not writable (%d); using %s\n",
               BROWSER_DST, fd, BROWSER_BUNDLED);
        sys_close(src);
        rc = -1;
    } else {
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
            sys_unlink(BROWSER_DST);
            printf("install-browser: copy to %s failed (%d); using %s\n",
                   BROWSER_DST, rc, BROWSER_BUNDLED);
        } else {
            exec = BROWSER_DST;
            printf("install-browser: installed bundled browser (%ld bytes)\n",
                   total);
        }
    }

    if (write_manifest(exec) != 0) {
        printf("install-browser: cannot write the dock manifest\n");
        return 1;
    }
    printf("install-browser: done; open the launcher to start Browser\n");
    return 0;
}

static int install_url(const char *url)
{
    struct fetch *f;
    char buf[4096];
    long total = 0;
    long n;
    int fd;

    sys_mkdir("/data/pkg", 0755);
    sys_mkdir("/data/apps.d", 0755);
    fd = (int)sys_open(BROWSER_DST, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) {
        printf("install-browser: %s is not writable (%d)\n", BROWSER_DST, fd);
        return 1;
    }
    f = fetch_open(url);
    if (!f) {
        printf("install-browser: cannot open %s\n", url);
        sys_close(fd);
        return 1;
    }
    printf("install-browser: %s [HTTP %d]\n", fetch_url(f), fetch_status(f));

    while ((n = fetch_read(f, buf, sizeof(buf))) > 0) {
        int w = write_all(fd, buf, n);

        if (w != 0) {
            printf("install-browser: write failed (%d) at %ld bytes\n", w,
                   total);
            sys_close(fd);
            fetch_close(f);
            sys_unlink(BROWSER_DST);
            return 1;
        }
        total += n;
    }
    if (n < 0) {
        printf("install-browser: download failed\n");
        sys_close(fd);
        fetch_close(f);
        sys_unlink(BROWSER_DST);
        return 1;
    }
    sys_close(fd);
    fetch_close(f);
    printf("install-browser: wrote %ld bytes to %s\n", total, BROWSER_DST);

    if (write_manifest(BROWSER_DST) != 0) {
        printf("install-browser: cannot write the dock manifest\n");
        return 1;
    }
    printf("install-browser: done; open the launcher to start Browser\n");
    return 0;
}

int main(long argc, char **argv)
{
    if (argc > 1) {
        return install_url(argv[1]);
    }
    return install_bundled();
}
