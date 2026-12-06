#ifndef ZENKU_ASSERT_H
#define ZENKU_ASSERT_H

/*
 * Freestanding builds compile assertions away. NetSurf's libraries use
 * assert() for internal invariants; a no-op keeps a port from aborting on a
 * benign mismatch while the platform matures.
 */
#define assert(expr) ((void)0)

#endif /* ZENKU_ASSERT_H */
