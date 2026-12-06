/* Minimal getopt/getopt_long for the NetSurf frontends. */

#include <string.h>
#include <stdio.h>

#include <getopt.h>

char *optarg;
int optind = 1;
int opterr = 1;
int optopt;

int getopt(int argc, char *const argv[], const char *optstring)
{
    const char *arg;
    const char *pos;
    int c;

    if (optind >= argc) {
        return -1;
    }
    arg = argv[optind];
    if (!arg || arg[0] != '-' || arg[1] == '\0') {
        return -1;
    }
    if (arg[1] == '-' && arg[2] == '\0') {
        optind++;
        return -1;
    }
    c = (unsigned char)arg[1];
    pos = strchr(optstring, c);
    if (pos == NULL || c == ':') {
        optopt = c;
        optind++;
        return '?';
    }
    if (pos[1] == ':') {
        if (arg[2] != '\0') {
            optarg = (char *)arg + 2;
            optind++;
        } else if (optind + 1 < argc) {
            optarg = argv[optind + 1];
            optind += 2;
        } else {
            optopt = c;
            optind++;
            return '?';
        }
    } else {
        optind++;
    }
    return c;
}

int getopt_long(int argc, char *const argv[], const char *optstring,
                const struct option *longopts, int *longindex)
{
    (void)longopts;
    (void)longindex;
    return getopt(argc, argv, optstring);
}
