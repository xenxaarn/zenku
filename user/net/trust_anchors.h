#ifndef ZENKU_TRUST_ANCHORS_H
#define ZENKU_TRUST_ANCHORS_H

#include <bearssl.h>

/* The built-in CA trust anchors used to validate TLS server certificates.
 * Both accessors are backed by generated data in trust_anchors.c. */
const br_x509_trust_anchor *zenku_trust_anchors(void);
unsigned long zenku_trust_anchor_count(void);

#endif /* ZENKU_TRUST_ANCHORS_H */
