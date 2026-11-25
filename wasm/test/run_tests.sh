#!/bin/bash
#
# Run the small examples with the WebAssembly build and compare each stats file with a
# native run of the same input file.
#
# Usage: wasm/test/run_tests.sh [--exe <native lucifer>] [--python <python with h5py>]
#                               [example ...]
#
# Without --exe the examples are run and nothing is compared.

set -u
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../.." && pwd)"
exe="$root/build-release/bin/lucifer"
python=python3
examples=()
while [[ $# -gt 0 ]]; do
  case "$1" in
    --exe)    exe="$2";    shift 2 ;;
    --python) python="$2"; shift 2 ;;
    *)        examples+=("$1"); shift ;;
  esac
done
[ ${#examples[@]} -gt 0 ] || examples=(steady_state frames chicane harmonics)

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/native"
cp "$root"/examples/*.bmad "$work/native/"

failed=0
for example in "${examples[@]}"; do
  node "$here/run_example.mjs" "$example" --out "$work/wasm/$example" || failed=1
  [ -x "$exe" ] || continue
  cp -r "$root/examples/$example" "$work/native/"
  # The plan is the one the WebAssembly build takes, so the transforms round alike.
  (cd "$work/native/$example" && OMP_NUM_THREADS=1 LUCIFER_FFT_WISDOM_FILE= \
     "$exe" lucifer.toml run.fft_plan=estimate > native.log 2>&1) || { echo "native $example failed"; failed=1; continue; }
  "$python" "$here/compare_native.py" "$work/native/$example/$example.stats.h5" \
    "$work/wasm/$example/$example.stats.h5" --show 1 || failed=1
done
[ -x "$exe" ] || echo "No native lucifer at $exe, so nothing was compared."
exit $failed
