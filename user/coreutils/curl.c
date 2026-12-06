#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <zenku.h>

#include "fetch.h"

/*
 * curl: fetch a URL and print it or save it to a file.
 *
 *   curl [options] URL [URL...]
 *     -s          silent (no progress line)
 *     -o FILE     write the body to FILE ("-" for stdout)
 *     -O          write to the last path segment of the URL
 *     -L          follow redirects (always on; accepted for compatibility)
 *
 * http:// and https:// are both supported. On a read-only root, save into
 * /data (for example: curl -O /data/file.png http://host/file.png).
 */

static const char *base_name(const char *url)
{
    const char *slash = strrchr(url, '/');
    const char *name = slash ? slash + 1 : url;

    if (*name == '\0') {
        return "index.html";
    }
    return name;
}

static int fetch_to(const char *url, const char *out, int silent)
{
    struct fetch *f;
    char buf[4096];
    long n;
    int fd = -1;

    f = fetch_open(url);
    if (!f) {
        printf("curl: cannot open %s\n", url);
        return 1;
    }

    if (out && strcmp(out, "-") != 0) {
        fd = (int)sys_open(out, O_WRONLY | O_CREAT | O_TRUNC);
        if (fd < 0) {
            printf("curl: cannot create %s (%d)\n", out, fd);
            fetch_close(f);
            return 1;
        }
    }

    if (!silent) {
        printf("curl: %s [HTTP %d]\n", fetch_url(f), fetch_status(f));
    }

    while ((n = fetch_read(f, buf, sizeof(buf))) > 0) {
        if (fd >= 0) {
            long off = 0;

            while (off < n) {
                long w = sys_write(fd, buf + off, (size_t)(n - off));

                if (w <= 0) {
                    printf("curl: write failed\n");
                    sys_close(fd);
                    fetch_close(f);
                    return 1;
                }
                off += w;
            }
        } else {
            sys_write(1, buf, (size_t)n);
        }
    }

    if (n < 0) {
        printf("curl: read error\n");
    }
    if (fd >= 0) {
        sys_close(fd);
    }
    fetch_close(f);
    return n < 0 ? 1 : 0;
}

int main(long argc, char **argv)
{
    const char *out = NULL;
    int use_remote_name = 0;
    int silent = 0;
    int first = 1;
    int rc = 0;

    for (long i = 1; i < argc; i++) {
        const char *a = argv[i];

        if (strcmp(a, "-s") == 0) {
            silent = 1;
        } else if (strcmp(a, "-L") == 0) {
            /* redirects are always followed */
        } else if (strcmp(a, "-O") == 0) {
            use_remote_name = 1;
        } else if (strcmp(a, "-o") == 0 && i + 1 < argc) {
            out = argv[++i];
        } else if (a[0] == '-' && a[1] != '\0') {
            printf("curl: unknown option %s\n", a);
            return 2;
        } else {
            first = 0;
            if (use_remote_name) {
                rc |= fetch_to(a, base_name(a), silent);
            } else {
                rc |= fetch_to(a, out, silent);
            }
        }
    }

    if (first) {
        printf("usage: curl [-s] [-O] [-o FILE] URL [URL...]\n");
        return 2;
    }
    return rc;
}
