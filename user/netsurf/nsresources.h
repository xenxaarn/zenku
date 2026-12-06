#ifndef ZENKU_NETSURF_RESOURCES_H
#define ZENKU_NETSURF_RESOURCES_H

#include <stddef.h>

struct ns_resource {
    const char *path;
    const char *data;
    size_t len;
};

extern const struct ns_resource ns_resources[];

#endif /* ZENKU_NETSURF_RESOURCES_H */
