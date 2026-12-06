#ifndef ZENKU_COMPAT_NSU_TIME_H
#define ZENKU_COMPAT_NSU_TIME_H
#include <stdint.h>
#include <nsutils/errors.h>
nsuerror nsu_getmonotonic_ms(uint64_t *ms);
#endif
