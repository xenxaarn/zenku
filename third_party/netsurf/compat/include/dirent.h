#ifndef ZENKU_COMPAT_DIRENT_H
#define ZENKU_COMPAT_DIRENT_H
#include <zenku.h>
typedef struct zenku_dir DIR;
struct dirent {
    unsigned int d_ino;
    unsigned char d_type;
    unsigned char d_name[ZENKU_NAME_MAX];
};
DIR *opendir(const char *name);
struct dirent *readdir(DIR *dirp);
int closedir(DIR *dirp);
#endif
