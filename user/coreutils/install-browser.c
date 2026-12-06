#include <stdio.h>
#include <string.h>
#include <zenku.h>

#include "fetch.h"

/*
 * install-browser: download the browser package into writable /data and pin
 * it to the dock.
 *
 *   install-browser <url>
 *
 * The browser is deliberately not part of the read-only ISO. This fetches it
 * over HTTP/HTTPS, writes it to /data/pkg/browser, and drops an app manifest
 * in /data/apps.d/ so the compositor shows it in the dock after a restart.
 */

#define BROWSER_PATH "/data/pkg/browser"
#define MANIFEST_PATH "/data/apps.d/browser.app"

static const char manifest[] =
    "name=Browser\n"
    "exec=" BROWSER_PATH "\n"
    "width=820\n"
    "height=600\n"
    "icon=browser\n";

static int write_all(int fd, const char *buf, long len)
{
    long off = 0;

    while (off < len) {
        long w = sys_write(fd, buf + off, (size_t)(len - off));

        if (w <= 0) {
            return -1;
        }
        off += w;
    }
    return 0;
}

int main(long argc, char **argv)
{
    const char *url = argc > 1 ? argv[1] : NULL;
    struct fetch *f;
    char buf[4096];
    long n;
    int fd;

    if (!url) {
        printf("usage: install-browser <url>\n");
        printf("   eg: install-browser http://host/browser\n");
        return 2;
    }

    sys_mkdir("/data/pkg", 0755);
    sys_mkdir("/data/apps.d", 0755);

    fd = (int)sys_open(BROWSER_PATH, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) {
        printf("install-browser: %s is not writable (%d)\n", BROWSER_PATH, fd);
        printf("install-browser: /data needs a writable disk\n");
        return 1;
    }

    f = fetch_open(url);
    if (!f) {
        printf("install-browser: cannot open %s\n", url);
        sys_close(fd);
        return 1;
    }

    printf("install-browser: %s [HTTP %d]\n", fetch_url(f), fetch_status(f));

    {
        long total = 0;

        while ((n = fetch_read(f, buf, sizeof(buf))) > 0) {
            if (write_all(fd, buf, n) != 0) {
                printf("install-browser: write failed\n");
                sys_close(fd);
                fetch_close(f);
                return 1;
            }
            total += n;
        }
        if (n < 0) {
            printf("install-browser: download failed\n");
            sys_close(fd);
            fetch_close(f);
            return 1;
        }
        sys_close(fd);
        fetch_close(f);
        printf("install-browser: wrote %ld bytes to %s\n", total, BROWSER_PATH);
    }

    {
        int mf = (int)sys_open(MANIFEST_PATH, O_WRONLY | O_CREAT | O_TRUNC);

        if (mf < 0) {
            printf("install-browser: cannot write the dock manifest\n");
            return 1;
        }
        write_all(mf, manifest, (long)strlen(manifest));
        sys_close(mf);
    }

    printf("install-browser: done; run 'stop' then 'wm' to see it in the dock\n");
    return 0;
}
