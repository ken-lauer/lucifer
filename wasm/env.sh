# Common settings for the WebAssembly build scripts. Source this file.
#
# The build takes its compiler and every library below Lucifer from a WebAssembly build of
# Bmad (branch wasm-tao of bmad-ecosystem, wasm/README.md there):
#
# LUCIFER_WASM_TC   The toolchain directory Bmad's wasm/build_toolchain.sh and
#                   wasm/build_deps.sh fill: build/bin/flang, wasm/lib (the Fortran
#                   runtime) and prefix/ (HDF5, FFTW, LAPACK, GSL, xraylib).
# BMAD_WASM_BUILD   Bmad's wasm/build directory: lib/libbmad.a, libforest.a,
#                   libsim_utils.a and mod/.

export LUCIFER_WASM_TC=${LUCIFER_WASM_TC:-${BMAD_WASM_TOOLCHAIN:-$HOME/.cache/bmad-wasm-toolchain}}
export BMAD_WASM_BUILD=${BMAD_WASM_BUILD:-$HOME/Repos/bmad/.claude/worktrees/wasm-tao/wasm/build}
export TOMLF_TAG=${TOMLF_TAG:-v0.5.2}

WASM_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR=${LUCIFER_WASM_BUILD:-$WASM_DIR/build}
FLANG=$LUCIFER_WASM_TC/build/bin/flang

# Compiler settings of the environment (an activated conda environment) are for native builds.
unset CC CXX FC F77 F90 AR LD RANLIB NM STRIP CFLAGS CXXFLAGS CPPFLAGS FFLAGS FCFLAGS LDFLAGS
unset SDKROOT MACOSX_DEPLOYMENT_TARGET CMAKE_ARGS CMAKE_PREFIX_PATH CONDA_BUILD_SYSROOT

for tool in emcc emar ninja node git; do
  if ! command -v $tool >/dev/null; then
    echo "ERROR: $tool not found. Install emscripten, ninja and node." >&2
    return 1 2>/dev/null || exit 1
  fi
done
for path in "$FLANG" "$LUCIFER_WASM_TC/wasm/lib/libflang_rt.runtime.a" \
            "$LUCIFER_WASM_TC/prefix/lib/libhdf5_fortran.a" "$BMAD_WASM_BUILD/lib/libbmad.a"; do
  if [ ! -e "$path" ]; then
    echo "ERROR: $path not found. See wasm/README.md." >&2
    return 1 2>/dev/null || exit 1
  fi
done
