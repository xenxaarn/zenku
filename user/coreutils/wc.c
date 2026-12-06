#include <zenku.h>

#define BUF_SIZE 256

static int is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' ||
           c == '\f';
}

static size_t slen(const char *s)
{
    size_t n = 0;

    while (s[n]) {
        n++;
    }
    return n;
}

static void print_num(unsigned long value)
{
    char buf[24];
    int n = 0;

    do {
        buf[n++] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    while (n) {
        sys_write(1, &buf[--n], 1);
    }
}

static int count_fd(int fd, unsigned long *lines, unsigned long *words,
                    unsigned long *bytes)
{
    char buf[BUF_SIZE];
    int in_word = 0;

    for (;;) {
        long n = sys_read(fd, buf, sizeof(buf));

        if (n == -11) { /* EAGAIN: empty pipe or terminal */
            sys_yield();
            continue;
        }
        if (n < 0) {
            return -1;
        }
        if (n == 0) {
            break;
        }
        for (long i = 0; i < n; i++) {
            char c = buf[i];

            (*bytes)++;
            if (c == '\n') {
                (*lines)++;
            }
            if (is_space(c)) {
                in_word = 0;
            } else if (!in_word) {
                in_word = 1;
                (*words)++;
            }
        }
    }
    return 0;
}

static void report(unsigned long lines, unsigned long words, unsigned long bytes,
                   const char *name)
{
    print_num(lines);
    sys_write(1, " ", 1);
    print_num(words);
    sys_write(1, " ", 1);
    print_num(bytes);
    if (name) {
        sys_write(1, " ", 1);
        sys_write(1, name, slen(name));
    }
    sys_write(1, "\n", 1);
}

int main(long argc, char **argv)
{
    if (argc < 2) {
        unsigned long lines = 0;
        unsigned long words = 0;
        unsigned long bytes = 0;

        count_fd(0, &lines, &words, &bytes);
        report(lines, words, bytes, 0);
        return 0;
    }

    {
        unsigned long total_lines = 0;
        unsigned long total_words = 0;
        unsigned long total_bytes = 0;
        int rc = 0;

        for (long i = 1; i < argc; i++) {
            int fd = (int)sys_open(argv[i], O_RDONLY);
            unsigned long lines = 0;
            unsigned long words = 0;
            unsigned long bytes = 0;

            if (fd < 0) {
                sys_write(1, "wc: cannot open ", 16);
                sys_write(1, argv[i], slen(argv[i]));
                sys_write(1, "\n", 1);
                rc = 1;
                continue;
            }
            count_fd(fd, &lines, &words, &bytes);
            sys_close(fd);
            report(lines, words, bytes, argv[i]);
            total_lines += lines;
            total_words += words;
            total_bytes += bytes;
        }
        if (argc > 2) {
            report(total_lines, total_words, total_bytes, "total");
        }
        return rc;
    }
}
