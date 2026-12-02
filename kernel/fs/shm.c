#include <mm/heap.h>
#include <mm/pmm.h>
#include <shm.h>
#include <string.h>

#define PHYS_MAP_BASE 0xFFFF800000000000ull

struct shm_object {
    bool used;
    unsigned refs;
    size_t size;
    uint64_t pages;
    char name[SHM_NAME_MAX];
    uint64_t *frames;
};

static struct shm_object g_objects[SHM_MAX_OBJECTS];

static bool shm_name_valid(const char *name, size_t len)
{
    if (!name || len == 0 || len >= SHM_NAME_MAX) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        char c = name[i];

        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') {
            continue;
        }
        return false;
    }
    return true;
}

struct shm_object *shm_create(const char *name, size_t name_len, size_t size)
{
    struct shm_object *obj = NULL;
    uint64_t pages;
    uint64_t alloc = 0;

    if (!shm_name_valid(name, name_len) || size == 0 || size > SHM_MAX_BYTES) {
        return NULL;
    }
    pages = ((uint64_t)size + PAGE_SIZE - 1) / PAGE_SIZE;

    for (unsigned i = 0; i < SHM_MAX_OBJECTS; i++) {
        if (!g_objects[i].used) {
            obj = &g_objects[i];
            break;
        }
        if (strlen(g_objects[i].name) == name_len &&
            memcmp(g_objects[i].name, name, name_len) == 0) {
            return NULL; /* duplicate name */
        }
    }
    if (!obj) {
        return NULL;
    }

    obj->frames = kmalloc((size_t)pages * sizeof(uint64_t));
    if (!obj->frames) {
        return NULL;
    }
    for (; alloc < pages; alloc++) {
        uint64_t frame = pmm_alloc_frame();

        if (!frame) {
            break;
        }
        obj->frames[alloc] = frame;
        memset((void *)(uintptr_t)(PHYS_MAP_BASE + frame), 0, PAGE_SIZE);
    }
    if (alloc != pages) {
        while (alloc > 0) {
            pmm_free_frame(obj->frames[--alloc]);
        }
        kfree(obj->frames);
        obj->frames = NULL;
        return NULL;
    }

    memset(obj->name, 0, sizeof(obj->name));
    memcpy(obj->name, name, name_len);
    obj->refs = 1;
    obj->size = (size_t)(pages * PAGE_SIZE);
    obj->pages = pages;
    obj->used = true;
    return obj;
}

struct shm_object *shm_lookup(const char *name, size_t name_len)
{
    if (!shm_name_valid(name, name_len)) {
        return NULL;
    }
    for (unsigned i = 0; i < SHM_MAX_OBJECTS; i++) {
        struct shm_object *obj = &g_objects[i];

        if (!obj->used || strlen(obj->name) != name_len) {
            continue;
        }
        if (memcmp(obj->name, name, name_len) == 0) {
            obj->refs++;
            return obj;
        }
    }
    return NULL;
}

void shm_ref(struct shm_object *obj)
{
    if (obj && obj->used) {
        obj->refs++;
    }
}

void shm_unref(struct shm_object *obj)
{
    if (!obj || !obj->used || obj->refs == 0) {
        return;
    }
    if (--obj->refs > 0) {
        return;
    }
    for (uint64_t i = 0; i < obj->pages; i++) {
        pmm_free_frame(obj->frames[i]);
    }
    kfree(obj->frames);
    memset(obj, 0, sizeof(*obj));
}

size_t shm_size(const struct shm_object *obj)
{
    return obj ? obj->size : 0;
}

uint64_t shm_page(const struct shm_object *obj, uint64_t index)
{
    if (!obj || index >= obj->pages) {
        return 0;
    }
    return obj->frames[index];
}
