#ifndef ZENKU_LIBC_STDIO_H
#define ZENKU_LIBC_STDIO_H

#include <zenku.h>
#include <stddef.h>
#include <stdarg.h>

/* Minimal unbuffered stdio. A FILE wraps a file descriptor; stdin/stdout/
 * stderr are pre-wired to fds 0/1/2. There is no buffering, so fflush is a
 * no-op and every write goes straight to the kernel. */
typedef struct _FILE FILE;

struct _FILE {
    int fd;
    int eof;
    int error;
};

extern FILE *stdin;
extern FILE *stdout;
extern FILE *stderr;

#define EOF (-1)
#define SEEK_SET_ 0

int printf(const char *fmt, ...);
int fprintf(FILE *stream, const char *fmt, ...);
int vprintf(const char *fmt, va_list ap);
int vfprintf(FILE *stream, const char *fmt, va_list ap);
int snprintf(char *buf, size_t cap, const char *fmt, ...);
int vsnprintf(char *buf, size_t cap, const char *fmt, va_list ap);
int sscanf(const char *str, const char *fmt, ...);
int vsscanf(const char *str, const char *fmt, va_list ap);

FILE *fopen(const char *path, const char *mode);
FILE *fdopen(int fd, const char *mode);
int fclose(FILE *stream);
int fflush(FILE *stream);
void setbuf(FILE *stream, char *buf);

size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream);
size_t fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream);
int fseek(FILE *stream, long offset, int whence);
long ftell(FILE *stream);
void rewind(FILE *stream);
int fscanf(FILE *stream, const char *fmt, ...);
int fgetc(FILE *stream);
int getc(FILE *stream);
int fputc(int c, FILE *stream);
int putc(int c, FILE *stream);
char *fgets(char *s, int size, FILE *stream);
int fputs(const char *s, FILE *stream);
int feof(FILE *stream);
int ferror(FILE *stream);
int fileno(FILE *stream);

int putchar(int c);
int puts(const char *s);

int remove(const char *path);
int rename(const char *oldpath, const char *newpath);

#endif /* ZENKU_LIBC_STDIO_H */
