#include <stdio.h>
#include <zenku.h>

static unsigned int parse_ip(const char *s)
{
    unsigned int parts[4] = {0, 0, 0, 0};
    int idx = 0;

    while (*s && idx < 4) {
        if (*s >= '0' && *s <= '9') {
            parts[idx] = parts[idx] * 10 + (unsigned int)(*s - '0');
            s++;
        } else if (*s == '.') {
            idx++;
            s++;
        } else {
            break;
        }
    }
    return (parts[0] & 0xFF) | ((parts[1] & 0xFF) << 8) |
           ((parts[2] & 0xFF) << 16) | ((parts[3] & 0xFF) << 24);
}

int main(long argc, char **argv)
{
    const char *target = argc > 1 ? argv[1] : "10.0.2.2";
    unsigned int ip = parse_ip(target);
    int replies = 0;

    printf("PING %s\n", target);
    for (int i = 0; i < 4; i++) {
        unsigned int rtt = 0;
        long rc = sys_net_ping(ip, 2000, &rtt);

        if (rc == 0) {
            printf("64 bytes from %s: time=%u ms\n", target, rtt);
            replies++;
        } else {
            printf("no reply from %s (%ld)\n", target, rc);
        }
    }
    printf("4 packets transmitted, %d received\n", replies);
    return replies > 0 ? 0 : 1;
}
