# Lucifer as WebAssembly

Lucifer and Bmad compiled to WebAssembly, with a web page that runs an input file in the
browser, and a WebGPU implementation of the device seam. Experimental.

`.github/workflows/lucifer-wasm.yml` builds the page on a push to the branch `wasm` and
publishes it to the branch `gh-pages`, which a fork serves as its Pages site. It takes
the compiler, the libraries and Bmad from the SDK a Bmad fork's `wasm-pages` workflow
uploads to its release `wasm-sdk`, runs five examples under node, and builds the WebGPU
module without running it, a hosted runner having no GPU.

## Build

The compiler and every library below Lucifer come from a WebAssembly build of Bmad
(branch `wasm-tao` of bmad-ecosystem, `wasm/README.md` there): the patched flang, its
runtime, HDF5, FFTW, LAPACK, GSL and xraylib in one toolchain directory, and
`libbmad.a`, `libforest.a` and `libsim_utils.a` with their modules in Bmad's
`wasm/build`. The Bmad release must be the one `BMAD_RELEASE` names.

Needs Emscripten (`emcc`), ninja, node and python3 on the path.

```
wasm/build.sh                  # toml-f and Lucifer -> wasm/build/lucifer*.{js,mjs,wasm}. About a minute.
python3 wasm/build_web.py      # The page -> wasm/build/web
(cd wasm/build/web && python3 -m http.server 8000 --bind 127.0.0.1)
```

`LUCIFER_WASM_TC` and `BMAD_WASM_BUILD` name the two Bmad directories when they are not
at the defaults in `wasm/env.sh`. The archives and modules of the SDK that CI uses serve as
well as a local Bmad build: unpack `bmad-wasm-sdk-linux-x86_64.tar.zst` from the release
`wasm-sdk`, point `BMAD_WASM_BUILD` at its `bmad/`, and give `LUCIFER_WASM_TC` a directory
holding its `toolchain/wasm` and `toolchain/prefix` beside a `build/` with a flang built
for this machine, the SDK's own compiler being a Linux binary.

Three programs are linked:

| file | what |
|---|---|
| `lucifer-node.js` | The command line program for node, on the host's files: `node wasm/build/lucifer-node.js lucifer.toml`. |
| `lucifer.mjs` | An ES module for a browser worker or node, on an in-memory file system. |
| `lucifer-gpu.mjs` | The same with the WebGPU backend in place of the stub. `callMain` returns a promise. |

## How it differs from a native build

- **One thread.** No `-fopenmp`, so the `!$omp` lines are comments. Results do not depend
  on the thread count, so nothing else changes.
- **FFT plan.** The compiled-in wisdom is for another machine, so the plan is `estimate`.
- **No `fp32_check`.** There is no single-precision FFTW in the toolchain.
- **The flang must carry `flang-nint-llround.patch`** (Bmad's `wasm/patches`). Without
  it a 64-bit `nint` compiles to C's `lround`, which returns 32 bits on wasm32, and the
  module fails validation at link time. `fel_device_mod.f90`, `fel_init_mod.f90` and
  toml-f all have one.
- **`err_exit` signature mismatch.** Inside Bmad, and let through by `wasm/link.sh`,
  which fails the link on any other.
- **Live records.** `take_stats_record` hands each stats record to
  `Module.onLuciferRow` under `#ifdef LUCIFER_WASM` (`wasm/src/lucifer_live.c`), since
  the page cannot read the stats file before the run ends. The phase timers go with
  it, so the page's summary of a run it cancelled still says where the time went. A
  cancelled run leaves no files: cancelling ends the worker, and its file system with it.
  The page also asks for particles for its phase-space plots (`Module.onLuciferBunch`),
  as `Module.luciferBunchMode` says: the slice at the centre of the window about ten
  times a second, thinned to 4096 points, or every slice four times a second, binned
  into two histograms as they are read. The choice holds for a run, since the worker
  hears nothing from the page while the program runs.

## Limits

- wasm32: 4 GB of memory at most.
- **Field dumps need a Bmad with the allocatable copy.** Bmad's
  `pmd_write_complex_to_dataset_rank1`, `_rank2` and `_rank3` copied the field into an
  automatic array, which this flang places on the stack, and the stack is 64 MB: a
  96-slice window at grid 256 (100 MB) trapped with `memory access out of bounds` at
  its final dump. Branch `wasm-tao` now makes the copy allocatable
  (`bmad/hdf5/hdf5_openpmd_mod.f90`), and that run writes its 100.7 MB field file. A
  Bmad build without that change still has the limit.

## Tests

```
wasm/test/run_tests.sh --python <python with h5py>   # needs build-release/bin/lucifer
node wasm/test/browser_check.mjs "http://127.0.0.1:8000/?example=steady_state&run" shot.png
```

`run_tests.sh` runs four examples through `lucifer.mjs` and compares every dataset of
each stats file with a native run at `run.fft_plan=estimate`. Measured on 2026-11-25
(Apple M2 Max, node 26, gfortran native build), as the largest difference over the
largest magnitude of the reference:

| example | wasm, 1 thread | native, 1 thread | worst dataset |
|---|---|---|---|
| `steady_state` | 7.5 s | 3.9 s | 1.6e-11 |
| `frames` | 2.7 s | 1.0 s | 7.9e-13 |
| `chicane` | 1.3 s | 0.4 s | 1.3e-5 (bunching phase) |
| `harmonics` | 1.2 s | 0.4 s | 1.7e-8 |

The chicane's level is the bunching phase after the chicane, where a rounding
difference in path length is multiplied by the radiation wavenumber. That reading is an
inference from its size, not something isolated.

## The WebGPU backend

`src/device/lucifer_webgpu.cpp` implements `lucifer_device.h` on the standard
`webgpu.h`. One file builds two ways:

- **Native, on Dawn**: `-DLUCIFER_DAWN_ROOT=<a Dawn release>` builds it in place of the
  Metal backend. The Dawn release needs a current macOS SDK, so with conda compilers
  also pass `-DCMAKE_OSX_SYSROOT=$(xcrun --show-sdk-path)` and a matching
  `-DCMAKE_OSX_DEPLOYMENT_TARGET`.
- **In the browser**: `lucifer-gpu.mjs`, through Emscripten's `emdawnwebgpu` port and
  JSPI. The seam is synchronous and a WebGPU readback is not, so a wait on the device
  suspends the whole WebAssembly stack, Fortran frames included.

An input file asks for it as `run.device = "webgpu"`. A build carries one backend, and
`lucifer --version` names it. Asking a build for the other one is refused by name.

It carries what the Metal backend does except per-pass timing, which it refuses: the
averaged step and the unaveraged mode, the field set (harmonic members, or two
polarization planes), the chamber wake, the source filter, slippage, slice migration
and the spectral propagator.

### What was measured (2026-11-25, Apple M2 Max, Chrome 158)

**It is the same arithmetic as Metal, except the transverse map.** With the device in
the lockstep twin's role on `examples/steady_state` (1068 steps), worst over the run:

| quantity | Metal | WebGPU on Dawn |
|---|---|---|
| pz | 1.92e-7 | 1.92e-7 |
| theta | 7.16e-6 | 7.15e-6 |
| phasor | 6.19e-7 | 3.84e-7 |
| source | 6.08e-5 | 6.25e-5 |
| field | 1.49e-6 | 1.59e-6 |
| x, px, y, py | 1.6e-7 to 2.6e-7 | 3.8e-7 to 4.7e-7 |

The exact-wrap assertion passes on the device. The transverse map's level is about 3 ulp
where Metal's is 1.3. The WGSL translates to the same Metal source line for line, so the
difference is in how Dawn compiles it, which WGSL gives no switch for. The cause was not
isolated further.

**The device checks pass.** `tests/scripts/check_device.py --device webgpu` against the
native build runs to its end and passes 301 of its 302 checks, inside the ceilings
recorded for Metal: the lockstep levels, steady and time dependent, with the transverse
rows at 3.3e-7 to 4.9e-7 under a ceiling of 1.0e-6, the read-only proof, the mutations,
the freerun and production exit power (4.0e-4 against a band of 1.6e-3), the refusals,
the field set, slice migration, two runs agreeing bit for bit, the deposit's quantum, the
unaveraged mode and its ledger, the spectral propagator with its bank, the chamber wake
and the undulator spectrum.

The one failure is `deposit accuracy, charge in few cells`, 8.9e-6 against the float
deposit's recorded 6.89e-6. The Metal backend fails the same check on this machine, at
7.6e-6, and one more that WebGPU passes (`the source row with the quantum 24 bits
coarser`, 1.0013x against 1.001x), on this branch and on `main` at c6e9ded alike, 300 of
302. Those two references were recorded on another machine.

**Free running**, the exit power of `steady_state` against the CPU run: Metal -4.6e-4,
WebGPU +2.9e-3, and worst along the line 3.0e-3 and 5.3e-3. On the two SASE windows
below the exit power and pulse energy agree with Metal's to the four digits printed.

**Speed**, the walk in seconds:

| input file | CPU, 12 threads | CPU, 1 thread | Metal | WebGPU, native | wasm CPU, Chrome | WebGPU, Chrome |
|---|---|---|---|---|---|---|
| `examples/steady_state` (1 slice, 8192) | 4.1 | 3.9 | 1.8 | 2.1 | 6.9 | 2.6 |
| `tests/perf/sase_24x4096.toml` | 0.90 | 4.7 | 0.28 | 0.39 | 9.7 | 0.77 |
| `tests/perf/sase_96x8192.toml` | 3.8 | 25.6 | 0.47 | 0.56 | 47.5 | 1.4 |

The native figures are the best of three and the Chrome figures one run each, which
moves a sub-second walk by a tenth of a second or so between runs.

**What WebGPU needed from the device.** Chrome on this machine offers 32768 bytes of
workgroup storage (the default limit is 16384, and the Metal shape of the column pass at
grid 256 needs all 32768), 10 storage buffers a stage (the push and the deposit use 8,
the default), and 4 GB buffers. The backend asks for the adapter's limits and takes
fewer lines a workgroup when the storage is smaller. WebGPU is available in a worker,
and JSPI is in Chrome 158 and node 26. Other browsers and GPUs were not tried.

### What the port took

- **64-bit integers.** WGSL has none. The phase accumulator and the fixed-point source
  are pairs of 32-bit words with the carries written out, and the buffers hold the same
  bytes as the Metal backend's.
- **No shared memory.** A WebGPU buffer is not host memory, so the host keeps a copy of
  the particles and the field: uploads mark a slice or a plane and are flushed before
  the next step, a sync reads everything back, and a download with no sync before it
  reads its own slice or plane. Without that last part the slippage's one plane a step
  brought the whole record back, and the walk took about twice as long.
- **Eight storage buffers.** WebGPU promises eight a kernel, and Metal's unaveraged kick
  binds eleven and its push nine. A particle's four transverse coordinates are one
  buffer of four floats here, and the wake's decrement a slice rides at the end of the
  rotators' buffer.
- **A submission a substep.** Metal binds a substep's stage factors and carrier rotators
  at an offset into their buffers. Here the kernels take an index from their uniform,
  and a uniform's value changes between submissions, so an unaveraged record step is one
  submission a substep and not one in all. `examples/unaveraged` in Chrome walks in
  0.85 s, against 6.9 s on one WebAssembly thread.
- **No templates.** Metal's pass along tau is a template over the radix and size of each
  stage of a transform planned at init. Here the backend writes each stage as its own
  WGSL function when the run shape is known (`tauStages`).
- **No precise cosine and sine.** The spectral propagator's ramp rotates every mode of
  every slip pass, and a rotator a few ulp off the unit circle shows in the bank's
  ledger as energy: the escaped energy stood 1.7e-6 from the CPU's, against a bound of
  1.2e-6 and Metal's 4.4e-7. One Newton step back to unit length brings it to 6.6e-7.
  The transverse map's 3 ulp is probably the same cause, and was not treated.
- **A browser that answers late.** Firefox delivers the completion of submitted work or
  of a buffer's map from a timer of 100 ms (Mozilla bug 1870699), where Chrome takes
  under a millisecond, and this backend waits at least once a step: `steady_state` took
  100 ms a record in Firefox 161. A submit makes Firefox poll at once. So the backend
  times an idle wait when it opens the device, and where that takes 50 ms or more it
  waits a millisecond at a time with an empty command buffer submitted before each.
  The printout's device line then says the waits are kicked. It is decided by the
  timing and not by the browser's name. `wasm/test/webgpu_roundtrip.html` measures the
  same thing with no Lucifer in it, opened from disk in any browser.
- **Zeroed workgroup storage.** WebGPU has a workgroup's storage zeroed before its
  kernel runs, and Firefox does that from one thread while the rest wait. The transform's
  exchange lives there, 32 KB a workgroup at grid 256 in the Metal backend's blocking,
  and in Firefox the zeroing cost about a hundred times the transform: 0.67 s a step on
  a 96-plane window. With one line a workgroup it is 0.09 s. Chrome is a little faster
  the other way, so the backend times the forward passes in both blockings when it
  starts and keeps the faster, saying so in the printout when that is one line. The
  lines are grouped differently and transformed alike, so the result is the same.
- **JSPI through Fortran.** Tested before the backend existed: a run suspended 1105
  times from inside `take_stats_record` and finished with the same output. It adds
  nothing measurable to the module's size.

### Verdict

Go. The two criteria were a lockstep divergence in Metal's range and a browser step
clearly faster than one WebAssembly thread at grid 256: the first holds for every
quantity but the transverse map, which is within a factor of three, and the second
holds by 13 to 34 times on the SASE windows. The backend has since been carried to the
whole of the device seam but per-pass timing.

What is left: per-pass timing (WebGPU has timestamp queries, as an optional feature), and
a look at the pass along tau on a device with the default 16384 bytes of workgroup
storage, where it carries half the planes along tau that it does here. A run under the
spectral propagator in Chrome was tried once (`examples/sase` with `field.propagator =
"spectral"`, 73 s on WebGPU) and not compared with anything.

Not done: no timing was taken with timestamp queries, so `device step` in the printout
is wall time between a submit and its wait.
