#ifndef ZENKU_SYSCALL_H
#define ZENKU_SYSCALL_H

#include <arch/x86_64/idt.h>

/* int 0x80 remains the compatibility gate; SYSCALL is the fast path. */
#define SYSCALL_VECTOR 0x80

/* Linux x86_64 syscall numbers for the subset we implement. */
#define SYS_read   0
#define SYS_write  1
#define SYS_open   2
#define SYS_close  3
#define SYS_fstat  5
#define SYS_lseek  8
#define SYS_mmap   9
#define SYS_munmap 11
#define SYS_brk    12
#define SYS_pipe   22
#define SYS_yield  24
#define SYS_dup2   33
#define SYS_getpid 39
#define SYS_fork   57
#define SYS_execve 59
#define SYS_exit   60
#define SYS_wait4  61
#define SYS_kill   62
#define SYS_readdir 78
#define SYS_getprocs 79
#define SYS_sleep  80
#define SYS_getticks 81
#define SYS_clear  82
#define SYS_chdir  83
#define SYS_getcwd 84
#define SYS_getppid 110
#define SYS_poweroff 169

/* Additive Zenku calls. Existing numbers never move. */
#define SYS_mkdir    170
#define SYS_rmdir    171
#define SYS_unlink   172
#define SYS_truncate 173
#define SYS_fsync    174
#define SYS_sync     175
#define SYS_ioctl    176
#define SYS_poll     177
#define SYS_clock_gettime 178
#define SYS_shm_create 179
#define SYS_openpty  180
#define SYS_shm_open 181
#define SYS_socket   41
#define SYS_connect  42
#define SYS_accept   43
#define SYS_sendto   44
#define SYS_recvfrom 45
#define SYS_bind     49
#define SYS_listen   50
#define SYS_net_ping 190
#define SYS_resolve  191
#define SYS_getrandom 192

void syscall_dispatch(struct regs *r);
void syscall_init(void);

#endif /* ZENKU_SYSCALL_H */
