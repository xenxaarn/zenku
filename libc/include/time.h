#ifndef ZENKU_TIME_H
#define ZENKU_TIME_H

#include <zenku.h>

typedef long time_t;

/* Seconds since the Unix epoch, or -1 on failure. If `t` is non-NULL the
 * value is also stored there. */
time_t time(time_t *t);

#endif /* ZENKU_TIME_H */
