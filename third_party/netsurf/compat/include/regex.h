#ifndef ZENKU_COMPAT_REGEX_H
#define ZENKU_COMPAT_REGEX_H
#include <stddef.h>
#include <sys/types.h>
#define REG_NOMATCH 1
#define REG_EXTENDED 1
#define REG_ICASE (1 << 1)
#define REG_NEWLINE (1 << 2)
#define REG_NOSUB (1 << 3)
typedef long regoff_t;
typedef struct { size_t re_nsub; } regex_t;
typedef struct { regoff_t rm_so; regoff_t rm_eo; } regmatch_t;
int regcomp(regex_t *preg, const char *regex, int cflags);
size_t regerror(int errorcode, const regex_t *preg, char *errbuf, size_t errbuf_size);
int regexec(const regex_t *preg, const char *string, size_t nmatch,
            regmatch_t pmatch[], int eflags);
void regfree(regex_t *preg);
#endif
