#!/bin/bash
#
# Link with em++ and fail on a function signature mismatch: on WebAssembly a call whose
# signature differs from its callee links as a trap. err_exit_ is let through, since the
# mismatch is inside Bmad (old callers without an explicit interface) and such a call
# stops the program either way.
#
# Usage: wasm/link.sh <em++ arguments>

set -uo pipefail
log=$(mktemp)
trap 'rm -f "$log"' EXIT

em++ "$@" 2> "$log"
status=$?
cat "$log" >&2
[ $status -eq 0 ] || exit $status

if grep 'function signature mismatch' "$log" | grep -v ': err_exit_$' >/dev/null; then
  echo "ERROR: function signature mismatch (see above)" >&2
  exit 1
fi
