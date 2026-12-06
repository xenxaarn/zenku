#ifndef ZENKU_LIBNSFB_LOG_H
#define ZENKU_LIBNSFB_LOG_H
/* libnsfb only logs in the 1bpp plotter; the port builds without logging. */
#define NSLOG(cat, level, fmt, ...) ((void)0)
enum { NSLOG_LEVEL_DEEPDEBUG = 0, NSLOG_LEVEL_DEBUG, NSLOG_LEVEL_VERBOSE,
       NSLOG_LEVEL_INFO, NSLOG_LEVEL_WARNING, NSLOG_LEVEL_ERROR,
       NSLOG_LEVEL_CRITICAL };
#endif
