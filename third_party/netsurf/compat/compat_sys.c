/*
 * Zenku port of NetSurf: POSIX-ish system shims (stat, dirent, time, net).
 */

#include <stddef.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/utsname.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <dirent.h>
#include <time.h>
#include <locale.h>
#include <zenku.h>

/* ---- stat -------------------------------------------------------------- */

int fstat(int fd, struct stat *buf)
{
    struct zenku_stat zs;

    if (!buf || sys_fstat(fd, &zs) < 0) {
        return -1;
    }
    memset(buf, 0, sizeof(*buf));
    buf->st_ino = zs.ino;
    buf->st_mode = zs.mode;
    buf->st_nlink = zs.links;
    buf->st_size = zs.size;
    buf->st_blksize = 4096;
    return 0;
}

int stat(const char *path, struct stat *buf)
{
    long fd = sys_open(path, O_RDONLY);
    int r;

    if (fd < 0) {
        errno = ENOENT;
        return -1;
    }
    r = fstat((int)fd, buf);
    sys_close(fd);
    return r;
}

int lstat(const char *path, struct stat *buf)
{
    return stat(path, buf);
}

int access(const char *path, int mode)
{
    long fd = sys_open(path, O_RDONLY);

    (void)mode;
    if (fd < 0) {
        errno = ENOENT;
        return -1;
    }
    sys_close(fd);
    return 0;
}

char *getenv(const char *name)
{
    (void)name;
    return NULL;
}

int remove(const char *path)
{
    return (int)sys_unlink(path);
}

int rename(const char *oldpath, const char *newpath)
{
    (void)oldpath;
    (void)newpath;
    return -1;
}

int truncate(const char *path, off_t length)
{
    return (int)sys_truncate(path, (unsigned long)length);
}

int ftruncate(int fd, off_t length)
{
    (void)fd;
    (void)length;
    return -1;
}

int mkdir(const char *path, mode_t mode)
{
    return (int)sys_mkdir(path, (unsigned int)mode);
}

int rmdir(const char *path)
{
    return (int)sys_rmdir(path);
}

int unlink(const char *path)
{
    return (int)sys_unlink(path);
}

int chmod(const char *path, mode_t mode)
{
    (void)path;
    (void)mode;
    return -1;
}

/* ---- mmap / sockets ---------------------------------------------------- */

void *mmap(void *addr, size_t length, int prot, int flags, int fd, off_t offset)
{
    return sys_mmap(addr, length, prot, flags, fd, offset);
}

int munmap(void *addr, size_t length)
{
    return (int)sys_munmap(addr, length);
}

int msync(void *addr, size_t length, int flags)
{
    (void)addr;
    (void)length;
    (void)flags;
    return 0;
}

int mprotect(void *addr, size_t len, int prot)
{
    (void)addr;
    (void)len;
    (void)prot;
    return 0;
}

int socket(int domain, int type, int protocol)
{
    return (int)sys_socket(domain, type, protocol);
}

/* ---- iconv (unavailable) ---------------------------------------------- */

void *iconv_open(const char *tocode, const char *fromcode)
{
    (void)tocode;
    (void)fromcode;
    return (void *)-1;
}

size_t iconv(void *cd, char **inbuf, size_t *inbytesleft, char **outbuf,
             size_t *outbytesleft)
{
    (void)cd;
    (void)inbuf;
    (void)inbytesleft;
    (void)outbuf;
    (void)outbytesleft;
    return (size_t)-1;
}

int iconv_close(void *cd)
{
    (void)cd;
    return 0;
}

/* ---- about:testament (not built) -------------------------------------- */

struct fetch_about_context;

bool fetch_about_testament_handler(struct fetch_about_context *ctx)
{
    (void)ctx;
    return false;
}

/* ---- dirent ------------------------------------------------------------ */

struct zenku_dir {
    char path[ZENKU_NAME_MAX];
    unsigned int index;
    struct dirent ent;
};

DIR *opendir(const char *name)
{
    DIR *d;

    if (!name) {
        return NULL;
    }
    d = (DIR *)malloc(sizeof(*d));
    if (!d) {
        return NULL;
    }
    strncpy(d->path, name, sizeof(d->path) - 1);
    d->path[sizeof(d->path) - 1] = '\0';
    d->index = 0;
    return d;
}

struct dirent *readdir(DIR *dirp)
{
    struct zenku_dirent zd;

    if (!dirp) {
        return NULL;
    }
    if (sys_readdir(dirp->path, dirp->index, &zd) < 0) {
        return NULL;
    }
    dirp->index++;
    dirp->ent.d_ino = zd.ino;
    dirp->ent.d_type = zd.type;
    strncpy(dirp->ent.d_name, zd.name, sizeof(dirp->ent.d_name) - 1);
    dirp->ent.d_name[sizeof(dirp->ent.d_name) - 1] = '\0';
    return &dirp->ent;
}

int closedir(DIR *dirp)
{
    free(dirp);
    return 0;
}

/* ---- utsname ----------------------------------------------------------- */

int uname(struct utsname *buf)
{
    if (!buf) {
        return -1;
    }
    memset(buf, 0, sizeof(*buf));
    strcpy(buf->sysname, "Zenku");
    strcpy(buf->nodename, "zenku");
    strcpy(buf->release, "0.6.0");
    strcpy(buf->version, "Thunder");
    strcpy(buf->machine, "x86_64");
    return 0;
}

/* ---- time -------------------------------------------------------------- */

int gettimeofday(struct timeval *tv, struct timezone *tz)
{
    struct zenku_timespec ts;

    (void)tz;
    if (!tv) {
        return -1;
    }
    if (sys_clock_gettime(0, &ts) < 0) {
        return -1;
    }
    tv->tv_sec = ts.tv_sec;
    tv->tv_usec = ts.tv_nsec / 1000;
    return 0;
}

double difftime(time_t a, time_t b)
{
    return (double)a - (double)b;
}

static struct tm g_tm;

struct tm *gmtime_r(const time_t *timep, struct tm *result)
{
    long long days;
    long long rem;
    int y;
    static const int mdays[12] = { 31, 28, 31, 30, 31, 30,
                                   31, 31, 30, 31, 30, 31 };

    if (!timep || !result) {
        return NULL;
    }
    rem = (long long)*timep;
    days = rem / 86400;
    rem %= 86400;
    if (rem < 0) {
        rem += 86400;
        days--;
    }
    result->tm_hour = (int)(rem / 3600);
    result->tm_min = (int)((rem % 3600) / 60);
    result->tm_sec = (int)(rem % 60);
    result->tm_wday = (int)(((days % 7) + 11) % 7); /* 1970-01-01 = Thu */
    result->tm_isdst = 0;

    y = 1970;
    for (;;) {
        int leap = ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0);
        int ylen = 365 + leap;
        if (days >= ylen) {
            days -= ylen;
            y++;
        } else {
            break;
        }
    }
    result->tm_year = y - 1900;
    result->tm_yday = (int)days;
    {
        int m = 0;
        for (;;) {
            int leap = ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0);
            int d = mdays[m] + (m == 1 ? leap : 0);
            if (days >= d) {
                days -= d;
                m++;
            } else {
                break;
            }
        }
        result->tm_mon = m;
        result->tm_mday = (int)days + 1;
    }
    return result;
}

struct tm *gmtime(const time_t *timep)
{
    return gmtime_r(timep, &g_tm);
}

struct tm *localtime_r(const time_t *timep, struct tm *result)
{
    return gmtime_r(timep, result); /* Zenku runs on UTC */
}

struct tm *localtime(const time_t *timep)
{
    return gmtime_r(timep, &g_tm);
}

time_t mktime(struct tm *tm)
{
    static const int cum[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243,
                                 273, 304, 334 };
    long long days = 0;
    int y;

    if (!tm) {
        return -1;
    }
    for (y = 1970; y < tm->tm_year + 1900; y++) {
        days += 365 + ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0);
    }
    days += cum[tm->tm_mon];
    if (tm->tm_mon > 1 &&
        ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) {
        days++;
    }
    days += tm->tm_mday - 1;
    return (time_t)(days * 86400 + tm->tm_hour * 3600 + tm->tm_min * 60 +
                    tm->tm_sec);
}

size_t strftime(char *s, size_t max, const char *format, const struct tm *tm)
{
    size_t n = 0;
    static const char *const wday[] = { "Sun", "Mon", "Tue", "Wed", "Thu",
                                        "Fri", "Sat" };
    static const char *const mon[] = { "Jan", "Feb", "Mar", "Apr", "May",
                                       "Jun", "Jul", "Aug", "Sep", "Oct",
                                       "Nov", "Dec" };

    if (!s || max == 0 || !format || !tm) {
        return 0;
    }
    for (; *format && n + 1 < max; format++) {
        char tmp[16];
        const char *rep = tmp;

        if (*format != '%') {
            s[n++] = *format;
            continue;
        }
        format++;
        switch (*format) {
        case 'Y':
            snprintf(tmp, sizeof(tmp), "%d", tm->tm_year + 1900);
            break;
        case 'm':
            snprintf(tmp, sizeof(tmp), "%02d", tm->tm_mon + 1);
            break;
        case 'd':
            snprintf(tmp, sizeof(tmp), "%02d", tm->tm_mday);
            break;
        case 'H':
            snprintf(tmp, sizeof(tmp), "%02d", tm->tm_hour);
            break;
        case 'M':
            snprintf(tmp, sizeof(tmp), "%02d", tm->tm_min);
            break;
        case 'S':
            snprintf(tmp, sizeof(tmp), "%02d", tm->tm_sec);
            break;
        case 'a':
            rep = wday[tm->tm_wday % 7];
            break;
        case 'b':
            rep = mon[tm->tm_mon % 12];
            break;
        case '%':
            tmp[0] = '%';
            tmp[1] = '\0';
            break;
        default:
            tmp[0] = '%';
            tmp[1] = *format;
            tmp[2] = '\0';
            break;
        }
        for (; *rep && n + 1 < max; rep++) {
            s[n++] = *rep;
        }
    }
    s[n] = '\0';
    return n;
}

/* ---- locale ------------------------------------------------------------ */

char *setlocale(int category, const char *locale)
{
    (void)category;
    (void)locale;
    return (char *)"C";
}

/* ---- inet -------------------------------------------------------------- */

static int parse_ipv4(const char *cp, unsigned int *out)
{
    unsigned int parts[4];
    int idx = 0;
    unsigned int val = 0;
    int digits = 0;

    if (!cp) {
        return 0;
    }
    for (;; cp++) {
        if (*cp >= '0' && *cp <= '9') {
            val = val * 10 + (unsigned)(*cp - '0');
            digits++;
            if (val > 255) {
                return 0;
            }
        } else if (*cp == '.' || *cp == '\0') {
            if (digits == 0 || idx > 3) {
                return 0;
            }
            parts[idx++] = val;
            val = 0;
            digits = 0;
            if (*cp == '\0') {
                break;
            }
        } else {
            return 0;
        }
    }
    if (idx != 4) {
        return 0;
    }
    *out = (parts[0] << 24) | (parts[1] << 16) | (parts[2] << 8) | parts[3];
    return 1;
}

int inet_aton(const char *cp, struct in_addr *inp)
{
    unsigned int v;

    if (!parse_ipv4(cp, &v)) {
        return 0;
    }
    if (inp) {
        inp->s_addr = htonl(v);
    }
    return 1;
}

in_addr_t inet_addr(const char *cp)
{
    struct in_addr a;

    if (!inet_aton(cp, &a)) {
        return INADDR_NONE;
    }
    return a.s_addr;
}

in_addr_t inet_network(const char *cp)
{
    unsigned int v;

    if (!parse_ipv4(cp, &v)) {
        return 0xffffffffu;
    }
    return v;
}

int inet_pton(int af, const char *src, void *dst)
{
    if (af != AF_INET || !dst) {
        return 0;
    }
    return inet_aton(src, (struct in_addr *)dst);
}

const char *inet_ntop(int af, const void *src, char *dst, uint32_t size)
{
    const unsigned char *b = (const unsigned char *)src;

    if (af != AF_INET || !dst || size < 16) {
        return NULL;
    }
    snprintf(dst, size, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    return dst;
}

char *inet_ntoa(struct in_addr in)
{
    static char buf[16];
    unsigned int v = ntohl(in.s_addr);

    snprintf(buf, sizeof(buf), "%u.%u.%u.%u", (v >> 24) & 0xff,
             (v >> 16) & 0xff, (v >> 8) & 0xff, v & 0xff);
    return buf;
}

uint16_t htons(uint16_t x)
{
    return (uint16_t)((x << 8) | (x >> 8));
}

uint16_t ntohs(uint16_t x)
{
    return htons(x);
}

uint32_t htonl(uint32_t x)
{
    return ((x & 0xffu) << 24) | ((x & 0xff00u) << 8) |
           ((x & 0xff0000u) >> 8) | ((x & 0xff000000u) >> 24);
}

uint32_t ntohl(uint32_t x)
{
    return htonl(x);
}

/* ---- netdb ------------------------------------------------------------- */

int getaddrinfo(const char *node, const char *service,
                const struct addrinfo *hints, struct addrinfo **res)
{
    struct addrinfo *ai;
    struct sockaddr_in *sin;
    unsigned int ip;
    unsigned int *ip_out;

    (void)hints;
    if (!node || !res) {
        return EAI_NONAME;
    }
    ip_out = &ip;
    if (sys_resolve(node, ip_out) < 0) {
        return EAI_FAIL;
    }
    ai = (struct addrinfo *)calloc(1, sizeof(*ai) + sizeof(*sin));
    if (!ai) {
        return EAI_MEMORY;
    }
    sin = (struct sockaddr_in *)(ai + 1);
    ai->ai_family = AF_INET;
    ai->ai_socktype = SOCK_STREAM;
    ai->ai_protocol = IPPROTO_TCP;
    ai->ai_addrlen = sizeof(*sin);
    ai->ai_addr = (struct sockaddr *)sin;
    sin->sin_family = AF_INET;
    sin->sin_port = htons((uint16_t)atoi(service ? service : "0"));
    sin->sin_addr.s_addr = ip;
    *res = ai;
    return 0;
}

void freeaddrinfo(struct addrinfo *res)
{
    free(res);
}

const char *gai_strerror(int errcode)
{
    (void)errcode;
    return "getaddrinfo error";
}

int getnameinfo(const struct sockaddr *addr, socklen_t addrlen,
                char *host, socklen_t hostlen, char *serv, socklen_t servlen,
                int flags)
{
    const struct sockaddr_in *sin = (const struct sockaddr_in *)addr;

    (void)addrlen;
    (void)flags;
    if (host && hostlen) {
        inet_ntop(AF_INET, &sin->sin_addr, host, hostlen);
    }
    if (serv && servlen) {
        snprintf(serv, servlen, "%u", ntohs(sin->sin_port));
    }
    return 0;
}
