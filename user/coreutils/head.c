#include <zenku.h>

#define DEFAULT_LINES 10

static size_t text_len(const char *s)
{
    size_t n = 0;

    while (s[n]) {
        n++;
    }
    return n;
}

static void print(const char *s)
{
    sys_write(1, s, text_len(s));
}

static int parse_count(const char *s, long *out)
{
    long value = 0;
    int digits = 0;

    while (*s >= '0' && *s <= '9') {
        value = value * 10 + (*s - '0');
        s++;
        digits++;
    }
    if (!digits || *s || value <= 0) {
        return -1;
    }
    *out = value;
    return 0;
}

int main(long argc, char **argv)
{
    long limit = DEFAULT_LINES;
    const char *file = 0;
    int fd = 0;

    for (long i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] == 'n') {
            if (argv[i][2]) {
                if (parse_count(argv[i] + 2, &limit) < 0) {
                    print("usage: head [-n LINES] [FILE]\n");
                    return 1;
                }
            } else if (i + 1 >= argc || parse_count(argv[++i], &limit) < 0) {
                print("usage: head [-n LINES] [FILE]\n");
                return 1;
            }
        } else if (argv[i][0] == '-') {
            print("usage: head [-n LINES] [FILE]\n");
            return 1;
        } else {
            file = argv[i];
        }
    }

    if (file) {
        fd = (int)sys_open(file, O_RDONLY);
        if (fd < 0) {
            print("head: cannot open ");
            print(file);
            print("\n");
            return 1;
        }
    }

    {
        long lines = 0;

        while (lines < limit) {
            char c;
            long rc = sys_read(fd, &c, 1);

            if (rc == -11) {
                sys_yield();
                continue;
            }
            if (rc <= 0) {
                break;
            }
            sys_write(1, &c, 1);
            if (c == '\n') {
                lines++;
            }
        }
    }

    if (file) {
        sys_close(fd);
    }
    return 0;
}
