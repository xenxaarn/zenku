#include <acpi.h>
#include <arch/x86_64/cpu.h>
#include <arch/x86_64/gdt.h>
#include <arch/x86_64/idt.h>
#include <console.h>
#include <errno.h>
#include <kio.h>
#include <dns.h>
#include <mm/usercopy.h>
#include <mm/vmm.h>
#include <net.h>
#include <pit.h>
#include <random.h>
#include <process.h>
#include <rtc.h>
#include <shm.h>
#include <string.h>
#include <syscall.h>
#include <types.h>
#include <vfs.h>
#include <zenku_abi.h>

#define MAX_USER_PATH 256

extern void syscall_entry(void);

void syscall_init(void)
{
    uint64_t star = ((uint64_t)GDT_SYSRET_BASE << 48) |
                    ((uint64_t)GDT_KERNEL_CODE << 32);
    uint64_t efer;

    cpu_write_msr(MSR_STAR, star);
    cpu_write_msr(MSR_LSTAR, (uint64_t)(uintptr_t)syscall_entry);
    /* Clear TF, IF, DF, and AC on entry. */
    cpu_write_msr(MSR_SFMASK, (1ull << 8) | (1ull << 9) | (1ull << 10) |
                                  (1ull << 18));

    efer = cpu_read_msr(MSR_EFER);
    efer |= EFER_SCE;
    cpu_write_msr(MSR_EFER, efer);

    percpu_init();
    kprintf("syscall: SYSCALL/SYSRET enabled (star 0x%llx lstar %p)\n",
            (uint64_t)star, (void *)(uintptr_t)syscall_entry);
}

static int64_t sys_read(int fd, uint64_t buf, uint64_t len)
{
    int64_t rc;

    if (!user_range_ok(buf, len, true)) {
        return -EFAULT;
    }
    usercopy_begin();
    rc = fd_read(fd, (void *)(uintptr_t)buf, (size_t)len);
    usercopy_end();
    return rc;
}

static int64_t sys_write(int fd, uint64_t buf, uint64_t len)
{
    int64_t rc;

    if (!user_range_ok(buf, len, false)) {
        return -EFAULT;
    }
    usercopy_begin();
    rc = fd_write(fd, (const void *)(uintptr_t)buf, (size_t)len);
    usercopy_end();
    return rc;
}

static int64_t sys_open(uint64_t path_ptr, int flags)
{
    char path[MAX_USER_PATH];
    int rc;

    rc = copy_user_string(path, path_ptr, sizeof(path));
    if (rc < 0) {
        return rc;
    }
    return vfs_open(path, flags);
}

static int64_t sys_shm_create(uint64_t size, uint64_t name_ptr,
                              uint64_t name_len)
{
    char name[SHM_NAME_MAX];
    int rc;

    if (name_len == 0 || name_len >= sizeof(name)) {
        return -EINVAL;
    }
    rc = copy_user_string(name, name_ptr, sizeof(name));
    if (rc < 0) {
        return rc;
    }
    if (strlen(name) != name_len) {
        return -EINVAL;
    }
    return vfs_shm_create(name, name_len, (size_t)size);
}

static int64_t sys_shm_open(uint64_t name_ptr, uint64_t name_len)
{
    char name[SHM_NAME_MAX];
    int rc;

    if (name_len == 0 || name_len >= sizeof(name)) {
        return -EINVAL;
    }
    rc = copy_user_string(name, name_ptr, sizeof(name));
    if (rc < 0) {
        return rc;
    }
    if (strlen(name) != name_len) {
        return -EINVAL;
    }
    return vfs_shm_open(name, name_len);
}

static int64_t sys_openpty(uint64_t fds_ptr)
{
    int fds[2];
    int rc;

    if (!user_range_ok(fds_ptr, sizeof(fds), true)) {
        return -EFAULT;
    }
    rc = vfs_pty_pair(fds);
    if (rc < 0) {
        return rc;
    }
    if (copy_to_user(fds_ptr, fds, sizeof(fds)) != 0) {
        fd_close(fds[0]);
        fd_close(fds[1]);
        return -EFAULT;
    }
    return 0;
}

static int64_t sys_close(int fd)
{
    return fd_close(fd);
}

static int64_t sys_lseek(int fd, int64_t offset, int whence)
{
    return fd_lseek(fd, offset, whence);
}

static int64_t sys_fstat(int fd, uint64_t stat_ptr)
{
    struct vfs_stat st;
    int rc;

    if (!user_range_ok(stat_ptr, sizeof(st), true)) {
        return -EFAULT;
    }
    rc = fd_fstat(fd, &st);
    if (rc < 0) {
        return rc;
    }
    return copy_to_user(stat_ptr, &st, sizeof(st));
}

static int64_t sys_dup2(int oldfd, int newfd)
{
    return vfs_dup2(oldfd, newfd);
}

static int64_t sys_readdir(uint64_t path_ptr, uint32_t index, uint64_t out_ptr)
{
    struct vfs_dirent ent;
    char path[MAX_USER_PATH];
    int rc;

    rc = copy_user_string(path, path_ptr, sizeof(path));
    if (rc < 0) {
        return rc;
    }
    if (!user_range_ok(out_ptr, sizeof(ent), true)) {
        return -EFAULT;
    }
    rc = vfs_readdir(path, index, &ent);
    if (rc < 0) {
        return rc;
    }
    return copy_to_user(out_ptr, &ent, sizeof(ent));
}

static int64_t sys_getprocs(uint64_t out_ptr, int max)
{
    struct process_info infos[PROCESS_MAX];
    int count;

    if (max < 0) {
        return -EINVAL;
    }
    if (max > PROCESS_MAX) {
        max = PROCESS_MAX;
    }
    if (max && !user_range_ok(out_ptr, (uint64_t)max * sizeof(infos[0]),
                              true)) {
        return -EFAULT;
    }
    count = process_snapshot(infos, max);
    if (count <= 0) {
        return count;
    }
    if (copy_to_user(out_ptr, infos, (size_t)count * sizeof(infos[0])) != 0) {
        return -EFAULT;
    }
    return count;
}

static int64_t sys_pipe(uint64_t fds_ptr)
{
    int fds[2];
    int rc;

    if (!user_range_ok(fds_ptr, sizeof(fds), true)) {
        return -EFAULT;
    }
    rc = vfs_pipe(fds);
    if (rc < 0) {
        return rc;
    }
    return copy_to_user(fds_ptr, fds, sizeof(fds));
}

static int64_t sys_chdir(uint64_t path_ptr)
{
    char path[MAX_USER_PATH];
    int rc;

    rc = copy_user_string(path, path_ptr, sizeof(path));
    if (rc < 0) {
        return rc;
    }
    return vfs_chdir(path);
}

static int64_t sys_getcwd(uint64_t buf, uint64_t size)
{
    char path[VFS_NAME_MAX];
    int len;

    if (size == 0 || !user_range_ok(buf, size, true)) {
        return -EFAULT;
    }
    len = vfs_getcwd(path, sizeof(path));
    if (len < 0) {
        return len;
    }
    if ((uint64_t)len > size) {
        return -ERANGE;
    }
    if (copy_to_user(buf, path, (size_t)len) != 0) {
        return -EFAULT;
    }
    return len;
}

static int64_t sys_mkdir(uint64_t path_ptr, uint32_t mode)
{
    char path[MAX_USER_PATH];
    int rc;

    rc = copy_user_string(path, path_ptr, sizeof(path));
    if (rc < 0) {
        return rc;
    }
    return vfs_mkdir(path, (uint16_t)mode);
}

static int64_t sys_rmdir(uint64_t path_ptr)
{
    char path[MAX_USER_PATH];
    int rc;

    rc = copy_user_string(path, path_ptr, sizeof(path));
    if (rc < 0) {
        return rc;
    }
    return vfs_rmdir(path);
}

static int64_t sys_unlink(uint64_t path_ptr)
{
    char path[MAX_USER_PATH];
    int rc;

    rc = copy_user_string(path, path_ptr, sizeof(path));
    if (rc < 0) {
        return rc;
    }
    return vfs_unlink(path);
}

static int64_t sys_truncate(uint64_t path_ptr, uint64_t length)
{
    char path[MAX_USER_PATH];
    int rc;

    rc = copy_user_string(path, path_ptr, sizeof(path));
    if (rc < 0) {
        return rc;
    }
    return vfs_truncate(path, length);
}

static int64_t sys_getpid(void)
{
    return process_getpid();
}

static int64_t sys_getppid(void)
{
    return process_getppid();
}

static int64_t sys_execve(struct regs *r, uint64_t path_ptr, uint64_t argv_ptr)
{
    char path[MAX_USER_PATH];
    char args[PROCESS_MAX_ARGS][PROCESS_ARG_MAX];
    char *argv[PROCESS_MAX_ARGS];
    int argc = 0;
    int rc;

    rc = copy_user_string(path, path_ptr, sizeof(path));
    if (rc < 0) {
        return rc;
    }

    if (argv_ptr) {
        for (int i = 0; i < PROCESS_MAX_ARGS; i++) {
            uint64_t slot = argv_ptr + (uint64_t)i * sizeof(uint64_t);
            uint64_t arg_ptr;

            if (copy_from_user(&arg_ptr, slot, sizeof(arg_ptr)) != 0) {
                return -EFAULT;
            }
            if (arg_ptr == 0) {
                break;
            }
            rc = copy_user_string(args[i], arg_ptr, PROCESS_ARG_MAX);
            if (rc < 0) {
                return rc;
            }
            argv[i] = args[i];
            argc++;
        }
    }

    rc = process_exec(r, path, argc, argv);
    return rc;
}

static int64_t sys_wait(int pid, uint64_t status_ptr, struct regs *r)
{
    if (status_ptr && !user_range_ok(status_ptr, sizeof(int), true)) {
        return -EFAULT;
    }
    process_wait(r, pid, status_ptr);
    return 0;
}

static int64_t sys_ioctl(int fd, unsigned long request, uint64_t arg)
{
    struct zenku_fb_info info;
    int rc;

    if (!user_range_ok(arg, sizeof(info), true)) {
        return -EFAULT;
    }
    rc = vfs_ioctl(fd, request, &info);
    if (rc < 0) {
        return rc;
    }
    if (request != ZENKU_FBIO_GET_INFO) {
        return rc;
    }
    if (copy_to_user(arg, &info, sizeof(info)) != 0) {
        return -EFAULT;
    }
    return 0;
}

#define SYS_POLL_MAX 16

static int64_t sys_poll(uint64_t fds_ptr, uint64_t nfds, uint64_t timeout_ms,
                        struct regs *r)
{
    struct zenku_pollfd fds[SYS_POLL_MAX];
    struct process *p = process_current();
    uint64_t now;
    int ready = 0;

    if (nfds > SYS_POLL_MAX) {
        return -EINVAL;
    }
    if (nfds &&
        !user_range_ok(fds_ptr, nfds * sizeof(fds[0]), true)) {
        return -EFAULT;
    }
    if (nfds && copy_from_user(fds, fds_ptr,
                               nfds * sizeof(fds[0])) != 0) {
        return -EFAULT;
    }

    now = pit_ticks();
    if (p && p->poll_deadline && now >= p->poll_deadline) {
        p->poll_deadline = 0;
        p->sleep_until = 0;
        for (uint64_t i = 0; i < nfds; i++) {
            fds[i].revents = 0;
        }
        if (nfds) {
            copy_to_user(fds_ptr, fds, nfds * sizeof(fds[0]));
        }
        return 0;
    }

    for (uint64_t i = 0; i < nfds; i++) {
        fds[i].revents = vfs_poll(fds[i].fd, fds[i].events);
        if (fds[i].revents) {
            ready++;
        }
    }

    if (ready || nfds == 0 || timeout_ms == 0) {
        if (p) {
            p->poll_deadline = 0;
            p->sleep_until = 0;
        }
        if (nfds &&
            copy_to_user(fds_ptr, fds, nfds * sizeof(fds[0])) != 0) {
            return -EFAULT;
        }
        return ready;
    }

    process_poll_wait(r, timeout_ms);
    return -EAGAIN;
}

/* Days since 1970-01-01 for a proleptic Gregorian date. */
static long long days_from_civil(int year, unsigned int month,
                                 unsigned int day)
{
    int era;
    unsigned int yoe;
    unsigned int doy;
    unsigned int doe;

    year -= month <= 2;
    era = (year >= 0 ? year : year - 399) / 400;
    yoe = (unsigned int)(year - era * 400);
    doy = (153u * (month > 2 ? month - 3u : month + 9u) + 2u) / 5u +
          day - 1u;
    doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return (long long)era * 146097ll + (long long)doe - 719468ll;
}

static int64_t sys_clock_gettime(int clock_id, uint64_t ts_ptr)
{
    struct zenku_timespec ts;
    uint64_t hz;
    uint64_t ticks;

    if (!user_range_ok(ts_ptr, sizeof(ts), true)) {
        return -EFAULT;
    }
    if (clock_id == ZENKU_CLOCK_REALTIME) {
        struct rtc_time rt;

        if (rtc_read(&rt) != 0) {
            return -EIO;
        }
        ts.tv_sec = (long)(days_from_civil(rt.year, (unsigned int)rt.month,
                                           (unsigned int)rt.day) * 86400ll +
                           (long long)rt.hour * 3600ll +
                           (long long)rt.minute * 60ll + rt.second);
        ts.tv_nsec = 0;
    } else if (clock_id == ZENKU_CLOCK_MONOTONIC) {
        hz = pit_frequency();
        ticks = pit_ticks();
        if (!hz) {
            return -EINVAL;
        }
        ts.tv_sec = (long)(ticks / hz);
        ts.tv_nsec = (long)((ticks % hz) * 1000000000ull / hz);
    } else {
        return -EINVAL;
    }
    if (copy_to_user(ts_ptr, &ts, sizeof(ts)) != 0) {
        return -EFAULT;
    }
    return 0;
}

void syscall_dispatch(struct regs *r)
{
    int64_t ret;

    switch (r->rax) {
    case SYS_read:
        ret = sys_read((int)r->rdi, r->rsi, r->rdx);
        if (ret == -EAGAIN && fd_is_console((int)r->rdi)) {
            console_set_user_input(true);
            process_block_io(r);
            return;
        }
        /* The slave side is a blocking terminal for interactive programs.
         * The master side belongs to poll-driven terminal emulators, so an
         * empty read must return EAGAIN instead of sleeping forever. */
        if (ret == -EAGAIN && fd_is_pty((int)r->rdi) &&
            !fd_is_pty_master((int)r->rdi)) {
            process_block_io(r);
            return;
        }
        break;
    case SYS_write:
        ret = sys_write((int)r->rdi, r->rsi, r->rdx);
        break;
    case SYS_open:
        ret = sys_open(r->rdi, (int)r->rsi);
        break;
    case SYS_close:
        ret = sys_close((int)r->rdi);
        break;
    case SYS_fstat:
        ret = sys_fstat((int)r->rdi, r->rsi);
        break;
    case SYS_lseek:
        ret = sys_lseek((int)r->rdi, (int64_t)r->rsi, (int)r->rdx);
        break;
    case SYS_mmap:
        ret = (int64_t)process_mmap(r->rdi, r->rsi, (int)r->rdx,
                                    (int)r->r10, (int)r->r8, r->r9);
        break;
    case SYS_munmap:
        ret = process_munmap(r->rdi, r->rsi);
        break;
    case SYS_brk:
        ret = process_brk(r->rdi);
        break;
    case SYS_pipe:
        ret = sys_pipe(r->rdi);
        break;
    case SYS_dup2:
        ret = sys_dup2((int)r->rdi, (int)r->rsi);
        break;
    case SYS_readdir:
        ret = sys_readdir(r->rdi, (uint32_t)r->rsi, r->rdx);
        break;
    case SYS_getprocs:
        ret = sys_getprocs(r->rdi, (int)r->rsi);
        break;
    case SYS_sleep:
        process_sleep(r, r->rdi);
        return;
    case SYS_kill:
        ret = process_kill(r, (int)r->rdi, (int)r->rsi);
        if (ret == 0) {
            r->rax = 0;
        } else if (ret < 0) {
            r->rax = (uint64_t)ret;
        }
        return;
    case SYS_getticks:
        ret = (int64_t)pit_ticks();
        break;
    case SYS_clear:
        console_clear();
        ret = 0;
        break;
    case SYS_chdir:
        ret = sys_chdir(r->rdi);
        break;
    case SYS_getcwd:
        ret = sys_getcwd(r->rsi, r->rdx);
        break;
    case SYS_mkdir:
        ret = sys_mkdir(r->rdi, (uint32_t)r->rsi);
        break;
    case SYS_rmdir:
        ret = sys_rmdir(r->rdi);
        break;
    case SYS_unlink:
        ret = sys_unlink(r->rdi);
        break;
    case SYS_truncate:
        ret = sys_truncate(r->rdi, r->rsi);
        break;
    case SYS_fsync:
        ret = fd_fsync((int)r->rdi);
        break;
    case SYS_sync:
        ret = vfs_sync();
        break;
    case SYS_ioctl:
        ret = sys_ioctl((int)r->rdi, (unsigned long)r->rsi, r->rdx);
        break;
    case SYS_poll:
        ret = sys_poll(r->rdi, r->rsi, r->rdx, r);
        if (ret == -EAGAIN) {
            /* process_poll_wait() replaced the frame and switched away. The
             * saved frame keeps rax = SYS_poll, so the rewound syscall
             * instruction retries the poll when the process wakes. */
            return;
        }
        break;
    case SYS_clock_gettime:
        ret = sys_clock_gettime((int)r->rdi, r->rsi);
        break;
    case SYS_shm_create:
        ret = sys_shm_create(r->rdi, r->rsi, r->rdx);
        break;
    case SYS_shm_open:
        ret = sys_shm_open(r->rdi, r->rsi);
        break;
    case SYS_openpty:
        ret = sys_openpty(r->rdi);
        break;
    case SYS_net_ping: {
        uint32_t rtt = 0;
        int64_t prc = net_ping((uint32_t)r->rdi, (uint32_t)r->rsi, &rtt);

        if (prc == 0 && r->rdx != 0 &&
            copy_to_user(r->rdx, &rtt, sizeof(rtt)) != 0) {
            prc = -EFAULT;
        }
        ret = prc;
        break;
    }
    case SYS_resolve: {
        char name[256];
        uint32_t ip = 0;
        int rc;

        if (copy_from_user(name, r->rdi, sizeof(name)) != 0) {
            ret = -EFAULT;
            break;
        }
        name[sizeof(name) - 1] = '\0';
        rc = net_dns_resolve(name, &ip);
        if (rc == 0 && copy_to_user(r->rsi, &ip, sizeof(ip)) != 0) {
            rc = -EFAULT;
        }
        ret = rc;
        break;
    }
    case SYS_getrandom: {
        uint8_t buf[256];
        size_t n = (size_t)r->rsi;

        if (n > sizeof(buf)) {
            n = sizeof(buf);
        }
        if (n == 0) {
            ret = 0;
            break;
        }
        random_bytes(buf, n);
        ret = copy_to_user(r->rdi, buf, n) != 0 ? -EFAULT : (long)n;
        break;
    }
    case SYS_socket:
        ret = vfs_socket((int)r->rdi, (int)r->rsi, (int)r->rdx);
        break;
    case SYS_bind: {
        struct zenku_sockaddr_in sa;

        if (copy_from_user(&sa, r->rsi, sizeof(sa)) != 0) {
            ret = -EFAULT;
            break;
        }
        ret = vfs_socket_bind((int)r->rdi, sa.sin_addr, sa.sin_port);
        break;
    }
    case SYS_connect: {
        struct zenku_sockaddr_in sa;

        if (copy_from_user(&sa, r->rsi, sizeof(sa)) != 0) {
            ret = -EFAULT;
            break;
        }
        ret = vfs_socket_connect((int)r->rdi, sa.sin_addr, sa.sin_port);
        break;
    }
    case SYS_listen:
        ret = vfs_socket_listen((int)r->rdi, (int)r->rsi);
        break;
    case SYS_accept: {
        uint32_t ip = 0;
        uint16_t port = 0;
        int nfd = vfs_socket_accept((int)r->rdi, &ip, &port);

        if (nfd >= 0 && r->rsi) {
            struct zenku_sockaddr_in sa;

            memset(&sa, 0, sizeof(sa));
            sa.sin_family = 2; /* AF_INET */
            sa.sin_port = port;
            sa.sin_addr = ip;
            (void)copy_to_user(r->rsi, &sa, sizeof(sa));
        }
        ret = nfd;
        break;
    }
    case SYS_sendto: {
        uint8_t kbuf[4096];
        size_t n = (size_t)r->rdx;

        if (n > sizeof(kbuf)) {
            n = sizeof(kbuf);
        }
        if (copy_from_user(kbuf, r->rsi, n) != 0) {
            ret = -EFAULT;
            break;
        }
        ret = fd_write((int)r->rdi, kbuf, n);
        break;
    }
    case SYS_recvfrom: {
        uint8_t kbuf[4096];
        size_t n = (size_t)r->rdx;
        int64_t rc;

        if (n > sizeof(kbuf)) {
            n = sizeof(kbuf);
        }
        rc = fd_read((int)r->rdi, kbuf, n);
        if (rc > 0 && copy_to_user(r->rsi, kbuf, (size_t)rc) != 0) {
            ret = -EFAULT;
            break;
        }
        ret = rc;
        break;
    }
    case SYS_yield:
        process_yield(r);
        return;
    case SYS_getpid:
        ret = sys_getpid();
        break;
    case SYS_getppid:
        ret = sys_getppid();
        break;
    case SYS_fork:
        ret = process_fork(r);
        break;
    case SYS_execve:
        ret = sys_execve(r, r->rdi, r->rsi);
        if (ret < 0) {
            r->rax = (uint64_t)ret;
        }
        /* On success process_exec() replaced the frame; do not touch it. */
        return;
    case SYS_wait4:
        ret = sys_wait((int)r->rdi, r->rsi, r);
        if (ret < 0) {
            r->rax = (uint64_t)ret;
        }
        /* sys_wait() sets rax when it reaps and switches away otherwise. */
        return;
    case SYS_exit:
        process_exit(r, (int)r->rdi);
        return;
    case SYS_poweroff:
        acpi_poweroff();
        ret = -ENOSYS;
        break;
    default:
        kprintf("syscall: unknown number %llu\n", r->rax);
        ret = -ENOSYS;
        break;
    }

    r->rax = (uint64_t)ret;
}
