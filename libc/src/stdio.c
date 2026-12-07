#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct out_buffer {
    char *buf;
    size_t cap;
    size_t len;
};

static void out_char(struct out_buffer *out, char c)
{
    if (out->len + 1 < out->cap) {
        out->buf[out->len] = c;
    }
    out->len++;
}

static void out_repeat(struct out_buffer *out, char c, size_t count)
{
    while (count--) {
        out_char(out, c);
    }
}

static size_t format_unsigned(char *digits, unsigned long long value,
                              unsigned int base, int upper)
{
    const char *table = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    size_t count = 0;

    if (value == 0) {
        digits[count++] = '0';
        return count;
    }
    while (value) {
        digits[count++] = table[value % base];
        value /= base;
    }
    return count;
}

int vsnprintf(char *buf, size_t cap, const char *fmt, va_list ap)
{
    struct out_buffer out = { buf, cap, 0 };

    if (cap) {
        buf[0] = '\0';
    }

    while (*fmt) {
        int left = 0;
        int zero = 0;
        int plus = 0;
        int space = 0;
        int alternate = 0;
        int width = 0;
        int precision = -1;
        int length = 0;
        char conversion;

        if (*fmt != '%') {
            out_char(&out, *fmt++);
            continue;
        }
        fmt++;

        for (;;) {
            if (*fmt == '-') {
                left = 1;
            } else if (*fmt == '0') {
                zero = 1;
            } else if (*fmt == '+') {
                plus = 1;
            } else if (*fmt == ' ') {
                space = 1;
            } else if (*fmt == '#') {
                alternate = 1;
            } else {
                break;
            }
            fmt++;
        }
        if (*fmt == '*') {
            width = va_arg(ap, int);
            fmt++;
            if (width < 0) {
                left = 1;
                width = -width;
            }
        } else {
            while (*fmt >= '0' && *fmt <= '9') {
                width = width * 10 + (*fmt++ - '0');
            }
        }
        if (*fmt == '.') {
            fmt++;
            if (*fmt == '*') {
                precision = va_arg(ap, int);
                fmt++;
            } else {
                precision = 0;
                while (*fmt >= '0' && *fmt <= '9') {
                    precision = precision * 10 + (*fmt++ - '0');
                }
            }
        }
        if (*fmt == 'l') {
            fmt++;
            length = 1;
            if (*fmt == 'l') {
                fmt++;
                length = 2;
            }
        } else if (*fmt == 'z') {
            fmt++;
            length = 3;
        } else if (*fmt == 'h') {
            fmt++;
            length = -1;
            if (*fmt == 'h') {
                fmt++;
                length = -2;
            }
        }

        conversion = *fmt;
        if (!conversion) {
            break;
        }
        fmt++;

        if (conversion == '%') {
            out_char(&out, '%');
            continue;
        }
        if (conversion == 'c') {
            char c = (char)va_arg(ap, int);
            int pad = width > 1 ? width - 1 : 0;

            if (!left) {
                out_repeat(&out, ' ', (size_t)pad);
            }
            out_char(&out, c);
            if (left) {
                out_repeat(&out, ' ', (size_t)pad);
            }
            continue;
        }
        if (conversion == 's') {
            const char *s = va_arg(ap, const char *);
            size_t len;
            int pad;

            if (!s) {
                s = "(null)";
            }
            len = precision >= 0 ? strnlen(s, (size_t)precision) : strlen(s);
            pad = width > (int)len ? width - (int)len : 0;
            if (!left) {
                out_repeat(&out, ' ', (size_t)pad);
            }
            for (size_t i = 0; i < len; i++) {
                out_char(&out, s[i]);
            }
            if (left) {
                out_repeat(&out, ' ', (size_t)pad);
            }
            continue;
        }

        if (conversion == 'd' || conversion == 'i') {
            long long value;
            unsigned long long magnitude;
            char digits[32];
            size_t count;
            size_t zeros;
            size_t prefix = 0;
            char sign = 0;
            size_t total;

            if (length == 2) {
                value = va_arg(ap, long long);
            } else if (length == 1 || length == 3) {
                value = va_arg(ap, long);
            } else {
                value = va_arg(ap, int);
            }
            if (value < 0) {
                sign = '-';
                magnitude = (unsigned long long)(-(value + 1)) + 1;
            } else {
                magnitude = (unsigned long long)value;
                if (plus) {
                    sign = '+';
                } else if (space) {
                    sign = ' ';
                }
            }
            count = format_unsigned(digits, magnitude, 10, 0);
            zeros = precision > (int)count ? (size_t)(precision - (int)count) : 0;
            if (precision == 0 && magnitude == 0) {
                count = 0;
            }
            prefix = sign ? 1 : 0;
            total = prefix + (zeros > count ? zeros : count);
            if (!left && !zero && width > (int)total) {
                out_repeat(&out, ' ', (size_t)(width - (int)total));
            }
            if (sign) {
                out_char(&out, sign);
            }
            if (zero && precision < 0 && !left && width > (int)total) {
                out_repeat(&out, '0', (size_t)(width - (int)total));
            }
            out_repeat(&out, '0', zeros);
            while (count) {
                out_char(&out, digits[--count]);
            }
            if (left && width > (int)total) {
                out_repeat(&out, ' ', (size_t)(width - (int)total));
            }
            continue;
        }

        if (conversion == 'u' || conversion == 'x' || conversion == 'X' ||
            conversion == 'o' || conversion == 'p') {
            unsigned long long value;
            unsigned int base = 10;
            int upper = 0;
            const char *prefix = "";
            char digits[32];
            size_t count;
            size_t zeros;
            size_t total;

            if (conversion == 'p') {
                value = (unsigned long long)(uintptr_t)va_arg(ap, void *);
                base = 16;
                prefix = "0x";
                if (width == 0) {
                    width = 16;
                    zero = 1;
                }
            } else {
                if (length == 2) {
                    value = va_arg(ap, unsigned long long);
                } else if (length == 1 || length == 3) {
                    value = va_arg(ap, unsigned long);
                } else {
                    value = va_arg(ap, unsigned int);
                }
                if (conversion == 'x' || conversion == 'X') {
                    base = 16;
                    upper = conversion == 'X';
                    if (alternate && value) {
                        prefix = upper ? "0X" : "0x";
                    }
                } else if (conversion == 'o') {
                    base = 8;
                }
            }
            count = format_unsigned(digits, value, base, upper);
            zeros = precision > (int)count ? (size_t)(precision - (int)count) : 0;
            if (precision == 0 && value == 0) {
                count = 0;
            }
            total = strlen(prefix) + (zeros > count ? zeros : count);
            if (!left && !zero && width > (int)total) {
                out_repeat(&out, ' ', (size_t)(width - (int)total));
            }
            for (const char *p = prefix; *p; p++) {
                out_char(&out, *p);
            }
            if (zero && precision < 0 && !left && width > (int)total) {
                out_repeat(&out, '0', (size_t)(width - (int)total));
            }
            out_repeat(&out, '0', zeros);
            while (count) {
                out_char(&out, digits[--count]);
            }
            if (left && width > (int)total) {
                out_repeat(&out, ' ', (size_t)(width - (int)total));
            }
            continue;
        }

        out_char(&out, '%');
        out_char(&out, conversion);
    }

    if (cap) {
        size_t end = out.len < cap - 1 ? out.len : cap - 1;

        buf[end] = '\0';
    }
    return (int)out.len;
}

int snprintf(char *buf, size_t cap, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(buf, cap, fmt, ap);
    va_end(ap);
    return n;
}

int vprintf(const char *fmt, va_list ap)
{
    char buf[1024];
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);

    if (n > 0) {
        size_t len = (size_t)n < sizeof(buf) ? (size_t)n : sizeof(buf) - 1;

        sys_write(1, buf, len);
    }
    return n;
}

int printf(const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vprintf(fmt, ap);
    va_end(ap);
    return n;
}

/* ---- FILE streams ------------------------------------------------------ */

static FILE g_stdin = { 0, 0, 0 };
static FILE g_stdout = { 1, 0, 0 };
static FILE g_stderr = { 2, 0, 0 };

FILE *stdin = &g_stdin;
FILE *stdout = &g_stdout;
FILE *stderr = &g_stderr;

FILE *fopen(const char *path, const char *mode)
{
    int flags;
    int fd;
    FILE *f;

    if (!mode || !*mode) {
        return 0;
    }
    if (mode[0] == 'r') {
        flags = (strchr(mode, '+') ? O_RDWR : O_RDONLY);
    } else if (mode[0] == 'w') {
        flags = O_WRONLY | O_CREAT | O_TRUNC;
        if (strchr(mode, '+')) {
            flags = O_RDWR | O_CREAT | O_TRUNC;
        }
    } else if (mode[0] == 'a') {
        flags = O_WRONLY | O_CREAT | O_APPEND;
        if (strchr(mode, '+')) {
            flags = O_RDWR | O_CREAT | O_APPEND;
        }
    } else {
        return 0;
    }
    fd = (int)sys_open(path, flags);
    if (fd < 0) {
        return 0;
    }
    f = (FILE *)malloc(sizeof(*f));
    if (!f) {
        sys_close(fd);
        return 0;
    }
    f->fd = fd;
    f->eof = 0;
    f->error = 0;
    return f;
}

FILE *fdopen(int fd, const char *mode)
{
    FILE *f = (FILE *)malloc(sizeof(*f));

    (void)mode;
    if (!f) {
        return 0;
    }
    f->fd = fd;
    f->eof = 0;
    f->error = 0;
    return f;
}

int fclose(FILE *stream)
{
    if (!stream || stream == stdin || stream == stdout || stream == stderr) {
        return -1;
    }
    sys_close(stream->fd);
    free(stream);
    return 0;
}

int fflush(FILE *stream)
{
    (void)stream;
    return 0;
}

void setbuf(FILE *stream, char *buf)
{
    (void)stream;
    (void)buf;
}

size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream)
{
    size_t total = size * nmemb;
    size_t done = 0;

    if (!stream || total == 0) {
        return 0;
    }
    while (done < total) {
        long n = sys_read(stream->fd, (char *)ptr + done, total - done);

        if (n <= 0) {
            if (n == 0) {
                stream->eof = 1;
            } else {
                stream->error = 1;
            }
            break;
        }
        done += (size_t)n;
    }
    return size ? done / size : 0;
}

size_t fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream)
{
    size_t total = size * nmemb;
    size_t done = 0;

    if (!stream || total == 0) {
        return 0;
    }
    while (done < total) {
        long n = sys_write(stream->fd, (const char *)ptr + done, total - done);

        if (n <= 0) {
            stream->error = 1;
            break;
        }
        done += (size_t)n;
    }
    return size ? done / size : 0;
}

int fgetc(FILE *stream)
{
    unsigned char c;

    if (!stream) {
        return EOF;
    }
    if (sys_read(stream->fd, &c, 1) != 1) {
        stream->eof = 1;
        return EOF;
    }
    return c;
}

int getc(FILE *stream)
{
    return fgetc(stream);
}

int fputc(int c, FILE *stream)
{
    unsigned char byte = (unsigned char)c;

    if (!stream) {
        return EOF;
    }
    if (sys_write(stream->fd, &byte, 1) != 1) {
        stream->error = 1;
        return EOF;
    }
    return byte;
}

int putc(int c, FILE *stream)
{
    return fputc(c, stream);
}

char *fgets(char *s, int size, FILE *stream)
{
    int i = 0;

    if (!stream || size <= 0) {
        return 0;
    }
    while (i < size - 1) {
        unsigned char c;

        if (sys_read(stream->fd, &c, 1) != 1) {
            stream->eof = 1;
            break;
        }
        s[i++] = (char)c;
        if (c == '\n') {
            break;
        }
    }
    if (i == 0) {
        return 0;
    }
    s[i] = '\0';
    return s;
}

int fputs(const char *s, FILE *stream)
{
    size_t len;

    if (!stream) {
        return -1;
    }
    len = strlen(s);
    if (fwrite(s, 1, len, stream) != len) {
        return -1;
    }
    return (int)len;
}

int feof(FILE *stream)
{
    return stream ? stream->eof : 1;
}

int ferror(FILE *stream)
{
    return stream ? stream->error : 1;
}

int fileno(FILE *stream)
{
    return stream ? stream->fd : -1;
}

int vfprintf(FILE *stream, const char *fmt, va_list ap)
{
    char buf[2048];
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);

    if (n > 0) {
        size_t len = (size_t)n < sizeof(buf) ? (size_t)n : sizeof(buf) - 1;

        fwrite(buf, 1, len, stream);
    }
    return n;
}

int fprintf(FILE *stream, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vfprintf(stream, fmt, ap);
    va_end(ap);
    return n;
}

int putchar(int c)
{
    return fputc(c, stdout);
}

int puts(const char *s)
{
    if (fputs(s, stdout) < 0 || fputc('\n', stdout) < 0) {
        return -1;
    }
    return 0;
}

/* ---- minimal sscanf ---------------------------------------------------- */

int vsscanf(const char *str, const char *fmt, va_list ap)
{
    const char *s = str;
    int assigned = 0;

    if (!str || !fmt) {
        return 0;
    }
    while (*fmt) {
        int width = 0;
        int suppress = 0;
        int lenmod = 0; /* 1=l, 2=ll, 3=h, 4=hh, 5=z */
        char conv;

        if (*fmt == ' ' || *fmt == '\t' || *fmt == '\n') {
            while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') {
                s++;
            }
            fmt++;
            continue;
        }
        if (*fmt != '%') {
            if (*s != *fmt) {
                break;
            }
            s++;
            fmt++;
            continue;
        }
        fmt++;
        if (*fmt == '%') {
            if (*s != '%') {
                break;
            }
            s++;
            fmt++;
            continue;
        }
        if (*fmt == '*') {
            suppress = 1;
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt - '0');
            fmt++;
        }
        if (*fmt == 'l') {
            fmt++;
            lenmod = 1;
            if (*fmt == 'l') {
                lenmod = 2;
                fmt++;
            }
        } else if (*fmt == 'h') {
            fmt++;
            lenmod = 3;
            if (*fmt == 'h') {
                lenmod = 4;
                fmt++;
            }
        } else if (*fmt == 'z') {
            fmt++;
            lenmod = 5;
        }
        conv = *fmt;
        if (!conv) {
            break;
        }
        fmt++;

        /* Skip leading whitespace for all numeric/string conversions. */
        if (conv != 'c' && conv != '[') {
            while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') {
                s++;
            }
        }
        if (!*s && conv != 'n') {
            break;
        }

        if (conv == 'd' || conv == 'i' || conv == 'u' || conv == 'x' ||
            conv == 'X' || conv == 'o') {
            int base = 10;
            char *end;
            long long v;
            int neg = 0;

            if (conv == 'x' || conv == 'X') {
                base = 16;
            } else if (conv == 'o') {
                base = 8;
            } else if (conv == 'i') {
                base = 0;
            }
            if (conv != 'u') {
                if (*s == '-' || *s == '+') {
                    neg = (*s == '-');
                }
            }
            v = strtoll(s, &end, base);
            if (end == s) {
                break;
            }
            s = end;
            if (!suppress) {
                if (conv == 'u' || neg) {
                    unsigned long long uv = (unsigned long long)v;
                    if (lenmod == 2) {
                        *va_arg(ap, unsigned long long *) = uv;
                    } else if (lenmod == 1 || lenmod == 5) {
                        *va_arg(ap, unsigned long *) = (unsigned long)uv;
                    } else if (lenmod == 3) {
                        *va_arg(ap, unsigned short *) = (unsigned short)uv;
                    } else if (lenmod == 4) {
                        *va_arg(ap, unsigned char *) = (unsigned char)uv;
                    } else {
                        *va_arg(ap, unsigned int *) = (unsigned int)uv;
                    }
                } else {
                    if (lenmod == 2) {
                        *va_arg(ap, long long *) = v;
                    } else if (lenmod == 1 || lenmod == 5) {
                        *va_arg(ap, long *) = (long)v;
                    } else if (lenmod == 3) {
                        *va_arg(ap, short *) = (short)v;
                    } else if (lenmod == 4) {
                        *va_arg(ap, signed char *) = (signed char)v;
                    } else {
                        *va_arg(ap, int *) = (int)v;
                    }
                }
                assigned++;
            }
        } else if (conv == 'f' || conv == 'e' || conv == 'g') {
            char *end;
            double v = strtod(s, &end);

            if (end == s) {
                break;
            }
            s = end;
            if (!suppress) {
                if (lenmod == 1) {
                    *va_arg(ap, double *) = v;
                } else {
                    *va_arg(ap, float *) = (float)v;
                }
                assigned++;
            }
        } else if (conv == 's') {
            const char *start = s;
            int n = 0;

            while (*s && *s != ' ' && *s != '\t' && *s != '\n' &&
                   *s != '\r' && (!width || n < width)) {
                s++;
                n++;
            }
            if (!suppress) {
                char *dst = va_arg(ap, char *);
                memcpy(dst, start, (size_t)n);
                dst[n] = '\0';
                assigned++;
            }
        } else if (conv == 'c') {
            int n = width ? width : 1;
            if (!suppress) {
                char *dst = va_arg(ap, char *);
                for (int i = 0; i < n && *s; i++) {
                    dst[i] = *s++;
                }
                assigned++;
            } else {
                for (int i = 0; i < n && *s; i++) {
                    s++;
                }
            }
        } else if (conv == 'n') {
            if (!suppress) {
                *va_arg(ap, int *) = (int)(s - str);
            }
        } else {
            break;
        }
    }
    return assigned;
}

int sscanf(const char *str, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsscanf(str, fmt, ap);
    va_end(ap);
    return n;
}

int fseek(FILE *stream, long offset, int whence)
{
    if (!stream) {
        return -1;
    }
    stream->eof = 0;
    return sys_lseek(stream->fd, offset, whence) < 0 ? -1 : 0;
}

long ftell(FILE *stream)
{
    if (!stream) {
        return -1;
    }
    return (long)sys_lseek(stream->fd, 0, SEEK_CUR);
}

void rewind(FILE *stream)
{
    fseek(stream, 0, SEEK_SET);
}

int fscanf(FILE *stream, const char *fmt, ...)
{
    char line[1024];
    va_list ap;
    int n;

    if (!stream || !fgets(line, sizeof(line), stream)) {
        return EOF;
    }
    va_start(ap, fmt);
    n = vsscanf(line, fmt, ap);
    va_end(ap);
    return n;
}

int remove(const char *path)
{
    if (sys_unlink(path) == 0) {
        return 0;
    }
    return sys_rmdir(path) == 0 ? 0 : -1;
}

int rename(const char *old_path, const char *new_path)
{
    char buf[512];
    long in;
    long out;
    long n;

    in = sys_open(old_path, O_RDONLY);
    if (in < 0) {
        return -1;
    }
    out = sys_open(new_path, O_WRONLY | O_CREAT | O_TRUNC);
    if (out < 0) {
        sys_close((int)in);
        return -1;
    }
    while ((n = sys_read((int)in, buf, sizeof(buf))) > 0) {
        if (sys_write((int)out, buf, (size_t)n) != n) {
            n = -1;
            break;
        }
    }
    sys_close((int)in);
    sys_close((int)out);
    if (n < 0) {
        return -1;
    }
    sys_unlink(old_path);
    return 0;
}
