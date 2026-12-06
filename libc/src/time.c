#include <time.h>

time_t time(time_t *t)
{
    struct zenku_timespec ts;

    if (sys_clock_gettime(ZENKU_CLOCK_REALTIME, &ts) != 0) {
        return (time_t)-1;
    }
    if (t) {
        *t = (time_t)ts.tv_sec;
    }
    return (time_t)ts.tv_sec;
}
