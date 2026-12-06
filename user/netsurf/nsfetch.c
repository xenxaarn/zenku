/*
 * Zenku NetSurf frontend: the front-end fetch table (file types and the
 * built-in resource: files). The http/https fetcher lives in nshttp.c.
 */

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "utils/errors.h"
#include "netsurf/fetch.h"
#include "ns.h"
#include "nsresources.h"

/* ---- gui fetch table --------------------------------------------------- */

static const char *ns_filetype(const char *path)
{
    const char *dot = strrchr(path, '.');

    if (dot) {
        if (strcasecmp(dot, ".html") == 0 || strcasecmp(dot, ".htm") == 0) {
            return "text/html";
        }
        if (strcasecmp(dot, ".txt") == 0) {
            return "text/plain";
        }
        if (strcasecmp(dot, ".css") == 0) {
            return "text/css";
        }
        if (strcasecmp(dot, ".png") == 0) {
            return "image/png";
        }
        if (strcasecmp(dot, ".gif") == 0) {
            return "image/gif";
        }
        if (strcasecmp(dot, ".jpg") == 0 || strcasecmp(dot, ".jpeg") == 0) {
            return "image/jpeg";
        }
    }
    return "text/plain";
}

static struct gui_fetch_table fetch_table = {
    .filetype = ns_filetype,
    .get_resource_data = ns_resource_lookup,
    .release_resource_data = ns_resource_release,
};

struct gui_fetch_table *ns_fetch_table = &fetch_table;
