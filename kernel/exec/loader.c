#include <elf.h>
#include <errno.h>
#include <mm/pmm.h>
#include <mm/vmm.h>
#include <string.h>
#include <types.h>
#include <loader.h>
#include <vfs.h>

#define PHYS_MAP_BASE 0xFFFF800000000000ull

#define USER_MIN_ADDR  0x10000ull
#define USER_SPACE_END 0x0000800000000000ull

#define MAX_PHNUM    16

static inline void *phys_to_virt(uint64_t phys)
{
    return (void *)(uintptr_t)(PHYS_MAP_BASE + phys);
}

/* Read exactly `len` bytes, tolerating short reads. */
static int read_full(int fd, void *buf, size_t len)
{
    uint8_t *p = (uint8_t *)buf;

    while (len > 0) {
        int64_t n = fd_read(fd, p, len);

        if (n < 0) {
            return (int)n;
        }
        if (n == 0) {
            return -EIO;
        }
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

static int load_segment(int fd, const struct elf64_phdr *ph, uint64_t file_size)
{
    uint64_t vstart;
    uint64_t vend;
    uint64_t map_flags;

    /* Enforce W^X at load time. Text is read-only and executable; data and
     * rodata are non-executable. */
    if ((ph->flags & PF_W) && (ph->flags & PF_X)) {
        return -ENOEXEC;
    }
    map_flags = (ph->flags & PF_W)   ? VMM_USER_RW
                : (ph->flags & PF_X) ? VMM_USER_RX
                                     : VMM_USER_RO;

    if (ph->filesz > ph->memsz || ph->filesz > file_size ||
        ph->offset > file_size - ph->filesz) {
        return -EINVAL;
    }
    if (ph->vaddr + ph->memsz < ph->vaddr) {
        return -EINVAL;
    }

    vstart = ph->vaddr & ~(PAGE_SIZE - 1);
    vend = (ph->vaddr + ph->memsz + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    if (vstart < USER_MIN_ADDR || vend > USER_SPACE_END) {
        return -EINVAL;
    }

    for (uint64_t page = vstart; page < vend; page += PAGE_SIZE) {
        uint64_t copy_start = page > ph->vaddr ? page : ph->vaddr;
        uint64_t copy_end = page + PAGE_SIZE;
        uint64_t segment_end = ph->vaddr + ph->filesz;
        uint8_t *target;
        uint64_t frame;
        int rc;

        if (copy_end > segment_end) {
            copy_end = segment_end;
        }

        frame = pmm_alloc_frame();
        if (frame == 0) {
            return -ENOMEM;
        }
        target = phys_to_virt(frame);
        memset(target, 0, PAGE_SIZE);

        if (copy_end > copy_start) {
            uint64_t src = ph->offset + (copy_start - ph->vaddr);
            uint64_t dst = copy_start - page;

            if (fd_lseek(fd, (int64_t)src, SEEK_SET) < 0) {
                pmm_free_frame(frame);
                return -EIO;
            }
            rc = read_full(fd, target + dst, copy_end - copy_start);
            if (rc < 0) {
                pmm_free_frame(frame);
                return rc;
            }
        }

        if (vmm_map(page, frame, map_flags) != 0) {
            pmm_free_frame(frame);
            return -ENOMEM;
        }
    }

    return 0;
}

int elf_load(const char *path, uint64_t *entry_out)
{
    struct elf64_ehdr eh;
    struct elf64_phdr phdrs[MAX_PHNUM];
    struct vfs_stat st;
    uint64_t file_size;
    int fd;
    int rc;

    if (!path || !entry_out) {
        return -EINVAL;
    }

    fd = vfs_open(path, O_RDONLY);
    if (fd < 0) {
        return fd;
    }
    if (fd_fstat(fd, &st) != 0) {
        fd_close(fd);
        return -EIO;
    }
    file_size = st.size;

    rc = read_full(fd, &eh, sizeof(eh));
    if (rc < 0) {
        fd_close(fd);
        return -ENOEXEC;
    }

    if (memcmp(eh.ident, "\x7f" "ELF", 4) != 0 ||
        eh.ident[4] != ELFCLASS64 || eh.ident[5] != ELFDATA2LSB ||
        eh.type != ET_EXEC || eh.machine != EM_X86_64 ||
        eh.ehsize != sizeof(eh) || eh.phentsize != sizeof(struct elf64_phdr) ||
        eh.phnum == 0 || eh.phnum > MAX_PHNUM ||
        eh.phoff > file_size ||
        eh.phnum * sizeof(struct elf64_phdr) > file_size - eh.phoff) {
        fd_close(fd);
        return -ENOEXEC;
    }

    if (fd_lseek(fd, (int64_t)eh.phoff, SEEK_SET) < 0) {
        fd_close(fd);
        return -ENOEXEC;
    }
    rc = read_full(fd, phdrs, eh.phnum * sizeof(struct elf64_phdr));
    if (rc < 0) {
        fd_close(fd);
        return -ENOEXEC;
    }

    if (eh.entry < USER_MIN_ADDR || eh.entry >= USER_SPACE_END) {
        fd_close(fd);
        return -ENOEXEC;
    }

    for (uint16_t i = 0; i < eh.phnum; i++) {
        if (phdrs[i].type != PT_LOAD || phdrs[i].memsz == 0) {
            continue;
        }
        rc = load_segment(fd, &phdrs[i], file_size);
        if (rc < 0) {
            fd_close(fd);
            return rc;
        }
    }

    fd_close(fd);
    *entry_out = eh.entry;
    return 0;
}
