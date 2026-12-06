#ifndef ZENKU_COMPAT_GETOPT_H
#define ZENKU_COMPAT_GETOPT_H

/* Minimal getopt: the NetSurf frontends use it only to parse a handful of
 * command-line switches. This implementation handles the short-option subset
 * (with a required argument) and reports long options as unknown. */

extern char *optarg;
extern int optind;
extern int opterr;
extern int optopt;

struct option {
    const char *name;
    int has_arg;
    int *flag;
    int val;
};

#define no_argument 0
#define required_argument 1
#define optional_argument 2

int getopt(int argc, char *const argv[], const char *optstring);
int getopt_long(int argc, char *const argv[], const char *optstring,
                const struct option *longopts, int *longindex);

#endif
