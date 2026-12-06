#!/usr/bin/env bash
# Regenerate user/net/trust_anchors.c from a CA bundle.
#
#   scripts/mktrustanchors.sh [ca-bundle]
#
# The output is a C translation unit holding the BearSSL trust anchors used to
# validate TLS server certificates. It is generated with BearSSL's "brssl ta"
# tool, which must be built from the vendored sources first:
#
#   git -C /tmp clone ... (or use the release tarball)
#   make -C bearssl-0.6
#   BRSL=/path/to/bearssl-0.6/build/brssl scripts/mktrustanchors.sh
#
# Set BRSL to an existing brssl binary; otherwise the script looks for one on
# PATH. The default bundle is the host's ca-certificates file.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUNDLE=${1:-/etc/ssl/certs/ca-certificates.crt}
OUT=$ROOT/user/net/trust_anchors.c
BRSL=${BRSL:-$(command -v brssl || true)}

[ -f "$BUNDLE" ] || { echo "mktrustanchors: missing bundle: $BUNDLE" >&2; exit 1; }
[ -n "$BRSL" ] && [ -x "$BRSL" ] || {
    echo "mktrustanchors: set BRSL to a built brssl binary" >&2
    exit 1
}

tmp=$(mktemp)
trap 'rm -f "$tmp"' EXIT
"$BRSL" ta "$BUNDLE" > "$tmp"

{
    cat <<'EOF'
/*
 * Zenku trust anchors for TLS server authentication.
 *
 * Generated from the system CA bundle (ca-certificates) with BearSSL's
 * "brssl ta" tool. Regenerate with scripts/mktrustanchors.sh.
 *
 * The anchors are CA public keys plus their subject DNs; BearSSL's minimal
 * X.509 validator uses them to terminate certificate chains.
 */

#include <bearssl.h>

#include "trust_anchors.h"

EOF
    cat "$tmp"
    cat <<'EOF'

const br_x509_trust_anchor *zenku_trust_anchors(void)
{
	return TAs;
}

unsigned long zenku_trust_anchor_count(void)
{
	return (unsigned long)TAs_NUM;
}
EOF
} > "$OUT"

echo "mktrustanchors: wrote $OUT"
