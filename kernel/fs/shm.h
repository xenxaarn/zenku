#ifndef ZENKU_SHM_H
#define ZENKU_SHM_H

#include <types.h>

/*
 * Named shared-memory objects. A userland process creates an object, maps it
 * with mmap(MAP_SHARED), and passes the name to a peer, which attaches to the
 * same physical pages. Objects live until the last file descriptor closes.
 */

#define SHM_NAME_MAX    32
#define SHM_MAX_OBJECTS 16
#define SHM_MAX_BYTES   (8ull * 1024 * 1024)

struct shm_object;

/* Create a named object. Returns NULL and sets nothing on failure. */
struct shm_object *shm_create(const char *name, size_t name_len, size_t size);

/* Find an existing object by name. The caller takes a reference on success. */
struct shm_object *shm_lookup(const char *name, size_t name_len);

void shm_ref(struct shm_object *obj);
void shm_unref(struct shm_object *obj);

size_t shm_size(const struct shm_object *obj);
uint64_t shm_page(const struct shm_object *obj, uint64_t index);

#endif /* ZENKU_SHM_H */
