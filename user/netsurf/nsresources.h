#ifndef ZENKU_NETSURF_RESOURCES_H
#define ZENKU_NETSURF_RESOURCES_H

#include <stddef.h>
#include <stdint.h>

#include "utils/errors.h"

struct ns_resource {
    const char *path;
    const char *data;
    size_t len;
};

extern const struct ns_resource ns_resources[];

nserror ns_resource_lookup(const char *path, const uint8_t **data,
                           size_t *data_len);
nserror ns_resource_release(const uint8_t *data);

#endif /* ZENKU_NETSURF_RESOURCES_H */
