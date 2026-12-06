#include <stdio.h>
#include <zenku.h>

#include "fetch.h"

/*
 * Fetch a URL and write the response body to standard output. Handles both
 * http:// and https://; the TLS details live in user/net/.
 */

int main(long argc, char **argv)
{
    const char *url = argc > 1 ? argv[1] : "http://10.0.2.2:8080/";
    struct fetch *f;
    char buf[2048];
    long n;
    int status;

    f = fetch_open(url);
    if (!f) {
        printf("wget: cannot open %s\n", url);
        return 1;
    }
    status = fetch_status(f);
    printf("wget: %s [HTTP %d]\n", fetch_url(f), status);
    if (status < 200 || status >= 300) {
        printf("wget: the server returned HTTP %d\n", status);
        fetch_close(f);
        return 1;
    }

    while ((n = fetch_read(f, buf, sizeof(buf))) > 0) {
        sys_write(1, buf, (size_t)n);
    }
    if (n < 0) {
        printf("\nwget: read error\n");
        fetch_close(f);
        return 1;
    }
    fetch_close(f);
    return 0;
}
