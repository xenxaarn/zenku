#include <stdio.h>
#include <string.h>
#include <zenku.h>

static unsigned short htons16(unsigned short v)
{
    return (unsigned short)(((v & 0xFF) << 8) | ((v >> 8) & 0xFF));
}

int main(long argc, char **argv)
{
    struct zenku_sockaddr_in sa;
    int lfd;
    int afd;
    char buf[64];
    long r;

    (void)argc;
    (void)argv;

    lfd = (int)sys_socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0) {
        printf("tcptest: socket failed (%d)\n", lfd);
        return 1;
    }
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons16(9999);
    sa.sin_addr = 0x0100007F; /* 127.0.0.1 */
    if (sys_bind(lfd, &sa) < 0 || sys_listen(lfd, 4) < 0) {
        printf("tcptest: bind/listen failed\n");
        return 1;
    }
    printf("tcptest: listening on 127.0.0.1:9999\n");

    if (sys_fork() == 0) {
        int fd = (int)sys_socket(AF_INET, SOCK_STREAM, 0);
        long rc;

        rc = sys_connect(fd, &sa);
        if (rc < 0) {
            printf("tcptest: child connect failed (%ld)\n", rc);
            return 1;
        }
        printf("tcptest: child connected\n");
        sys_send(fd, "hello tcp", 9);
        for (int i = 0; i < 200000; i++) {
            r = sys_recv(fd, buf, sizeof(buf));
            if (r != -11) {
                break;
            }
            sys_yield();
        }
        if (r > 0) {
            printf("tcptest: child received %ld bytes: ", r);
            sys_write(1, buf, (size_t)r);
            printf("\n");
        } else {
            printf("tcptest: child recv failed (%ld)\n", r);
        }
        sys_close(fd);
        return 0;
    }

    afd = -1;
    for (int i = 0; i < 20000 && afd < 0; i++) {
        afd = (int)sys_accept(lfd, 0);
        if (afd < 0) {
            sys_yield();
        }
    }
    if (afd < 0) {
        printf("tcptest: accept failed\n");
        return 1;
    }
    printf("tcptest: parent accepted\n");
    r = -11;
    for (int i = 0; i < 200000 && r == -11; i++) {
        r = sys_recv(afd, buf, sizeof(buf));
        if (r == -11) {
            sys_yield();
        }
    }
    if (r > 0) {
        sys_send(afd, buf, (size_t)r);
        printf("tcptest: parent echoed %ld bytes\n", r);
    }
    sys_close(afd);
    sys_close(lfd);
    return 0;
}
