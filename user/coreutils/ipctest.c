#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <zenku.h>

#define TEST_SHM_SIZE 8192
#define TEST_BUF      32768

static char g_output[TEST_BUF];
static size_t g_output_len;

static long wait_for(pid_t pid)
{
    int status = 0;

    if (waitpid(pid, &status, 0) != pid) {
        return -1;
    }
    return status;
}

static int append_output(const char *data, size_t len)
{
    if (g_output_len + len >= sizeof(g_output)) {
        len = sizeof(g_output) - g_output_len - 1;
    }
    memcpy(g_output + g_output_len, data, len);
    g_output_len += len;
    g_output[g_output_len] = '\0';
    return (int)len;
}

static int count_text(const char *needle)
{
    int count = 0;
    size_t len = strlen(needle);

    for (size_t i = 0; i + len <= g_output_len; i++) {
        if (memcmp(g_output + i, needle, len) == 0) {
            count++;
        }
    }
    return count;
}

static int read_master(int fd)
{
    struct zenku_pollfd pfd;
    char buf[512];

    pfd.fd = fd;
    pfd.events = ZENKU_POLLIN;
    pfd.revents = 0;

    while (sys_poll(&pfd, 1, 500) > 0) {
        long n = read(fd, buf, sizeof(buf));

        if (n < 0) {
            break;
        }
        if (n == 0) {
            break;
        }
        append_output(buf, (size_t)n);
        pfd.revents = 0;
    }
    return 0;
}

static void name_with_pid(char *out, const char *prefix)
{
    const char *p = prefix;
    unsigned long value = (unsigned long)getpid();

    while (*p) {
        *out++ = *p++;
    }
    *out++ = '-';
    {
        char digits[21];
        int n = 0;

        if (value == 0) {
            digits[n++] = '0';
        }
        while (value) {
            digits[n++] = (char)('0' + value % 10);
            value /= 10;
        }
        while (n > 0) {
            *out++ = digits[--n];
        }
    }
    *out = '\0';
}

static int test_shm(void)
{
    char name[32];
    unsigned int *map;
    size_t len;
    long fd;
    pid_t pid;
    int status;

    name_with_pid(name, "ztest-shm");
    len = strlen(name);
    fd = sys_shm_create(TEST_SHM_SIZE, name, (long)len);
    if (fd < 0) {
        printf("ipctest: shm_create failed (%ld)\n", fd);
        return -1;
    }
    map = sys_mmap(0, TEST_SHM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED,
                   (int)fd, 0);
    if (map == MAP_FAILED) {
        printf("ipctest: shm mmap failed\n");
        close((int)fd);
        return -1;
    }
    map[0] = 0x5A454E4Bu; /* "ZENK" */
    map[1] = 0;

    pid = fork();
    if (pid == 0) {
        long cfd = sys_shm_open(name, (long)len);
        unsigned int *child;

        if (cfd < 0) {
            _exit(10);
        }
        child = sys_mmap(0, TEST_SHM_SIZE, PROT_READ | PROT_WRITE,
                         MAP_SHARED, (int)cfd, 0);
        if (child == MAP_FAILED) {
            _exit(11);
        }
        if (child[0] != 0x5A454E4Bu) {
            _exit(12);
        }
        child[1] = 0xC01DC0DE;
        sys_munmap(child, TEST_SHM_SIZE);
        close((int)cfd);
        _exit(0);
    }
    if (pid < 0) {
        printf("ipctest: fork failed\n");
        close((int)fd);
        return -1;
    }
    status = (int)wait_for(pid);
    if (status != 0) {
        printf("ipctest: shm child failed (%d)\n", status);
        close((int)fd);
        return -1;
    }
    if (map[1] != 0xC01DC0DE) {
        printf("ipctest: shared write not visible\n");
        close((int)fd);
        return -1;
    }
    sys_munmap(map, TEST_SHM_SIZE);
    close((int)fd);

    /* The object must disappear once the last descriptor is gone. */
    fd = sys_shm_open(name, (long)len);
    if (fd >= 0) {
        printf("ipctest: stale shm object survived\n");
        close((int)fd);
        return -1;
    }
    fd = sys_shm_create(TEST_SHM_SIZE, name, (long)len);
    if (fd < 0) {
        printf("ipctest: shm recreate failed (%ld)\n", fd);
        return -1;
    }
    close((int)fd);
    printf("ipctest: shared memory ok\n");
    return 0;
}

static int test_pty_echo(void)
{
    int fds[2];
    pid_t pid;
    int status;
    char *argv[3];

    if (sys_openpty(fds) != 0) {
        printf("ipctest: openpty failed\n");
        return -1;
    }
    pid = fork();
    if (pid == 0) {
        dup2(fds[1], 0);
        dup2(fds[1], 1);
        dup2(fds[1], 2);
        close(fds[0]);
        close(fds[1]);
        argv[0] = "echo";
        argv[1] = "pty-echo-ok";
        argv[2] = 0;
        execve("/bin/echo", argv, 0);
        _exit(20);
    }
    close(fds[1]);
    status = (int)wait_for(pid);
    if (status != 0) {
        printf("ipctest: pty child failed (%d)\n", status);
        close(fds[0]);
        return -1;
    }
    read_master(fds[0]);
    close(fds[0]);
    if (count_text("pty-echo-ok") == 0) {
        printf("ipctest: pty output missing\n");
        return -1;
    }
    printf("ipctest: pty output ok\n");
    return 0;
}

static int test_pty_shell(void)
{
    int fds[2];
    pid_t pid;
    int status;
    char *argv[2];

    g_output_len = 0;
    g_output[0] = '\0';

    if (sys_openpty(fds) != 0) {
        printf("ipctest: openpty (shell) failed\n");
        return -1;
    }
    pid = fork();
    if (pid == 0) {
        dup2(fds[1], 0);
        dup2(fds[1], 1);
        dup2(fds[1], 2);
        close(fds[0]);
        close(fds[1]);
        argv[0] = "sh";
        argv[1] = 0;
        execve("/bin/sh", argv, 0);
        _exit(30);
    }
    close(fds[1]);

    write(fds[0], "echo pty-line-ok\n", 17);
    write(fds[0], "exit\n", 5);
    read_master(fds[0]);
    status = (int)wait_for(pid);
    close(fds[0]);

    if (count_text("pty-line-ok") < 2) {
        printf("ipctest: pty line discipline missing (%d)\n",
               count_text("pty-line-ok"));
        return -1;
    }
    if (status != 0) {
        printf("ipctest: pty shell status %d\n", status);
        return -1;
    }
    printf("ipctest: pty line discipline ok\n");
    return 0;
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    if (test_shm() != 0) {
        return 1;
    }
    if (test_pty_echo() != 0) {
        return 1;
    }
    if (test_pty_shell() != 0) {
        return 1;
    }
    printf("ipctest: all tests passed\n");
    return 0;
}
