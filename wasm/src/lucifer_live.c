/* The live record of the WebAssembly build: take_stats_record (src/fel_track_line_mod.f90)
 * calls lucifer_live_row after each stats record, and the row goes to Module.onLuciferRow
 * when the page set one. The run blocks its worker until it ends, so this is how a page
 * draws while the run goes on, and how it knows where the time went in a run it cancels:
 * the phase timers (fel_timer_mod) ride along, seconds by phase name, the walk's own
 * entry aside since it closes only at the walk's end. Without the callback nothing is
 * copied. */

#include <emscripten.h>

EM_JS(void, lucifer_live_row, (int irec, int nrec, double z, double power, double energy,
                               double bunching, int nslice, const double *slice_power,
                               const double *slice_bunching, double run_seconds, int nphase,
                               const double *phase_seconds, const char *phase_names,
                               int name_len), {
  if (!Module.onLuciferRow) return;
  const phases = {};
  for (let i = 1; i < nphase; i++) {
    const seconds = HEAPF64[(phase_seconds >> 3) + i];
    if (seconds >= 1e-3) {
      const at = phase_names + i * name_len;
      phases[String.fromCharCode(...HEAPU8.subarray(at, at + name_len)).trim()] = seconds;
    }
  }
  Module.onLuciferRow({
    irec, nrec, z, power, energy, bunching, runSeconds: run_seconds, phases,
    slicePower: HEAPF64.slice(slice_power >> 3, (slice_power >> 3) + nslice),
    sliceBunching: HEAPF64.slice(slice_bunching >> 3, (slice_bunching >> 3) + nslice),
  });
});

/* The slice whose particles the page wants with this record, 0-based, or -1 for none:
 * Module.luciferBunchSlice, no oftener than the page can draw, and always at the last
 * record so that the plot a finished run leaves is its final state. */
EM_JS(int, lucifer_live_bunch_slice, (int nslice, int irec, int nrec), {
  if (!Module.onLuciferBunch) return -1;
  const now = performance.now();
  if (irec < nrec && now - (Module.luciferBunchTime || 0) < 100) return -1;
  Module.luciferBunchTime = now;
  return Math.min(Math.max(Module.luciferBunchSlice | 0, 0), nslice - 1);
});

/* One slice's particles, thinned to a few thousand and narrowed to single precision,
 * which is plenty for a scatter plot: the ponderomotive phase phi0 + ks z folded into one
 * period, the relative momentum offset, and the transverse position. */
EM_JS(void, lucifer_live_bunch, (int is, int n, const double *x, const double *y,
                                 const double *z, const double *pz, double phi0,
                                 double wavelength), {
  const stride = Math.max(1, Math.ceil(n / 4096));
  const count = Math.floor((n + stride - 1) / stride);
  const theta = new Float32Array(count);
  const delta = new Float32Array(count);
  const px = new Float32Array(count);
  const py = new Float32Array(count);
  const ks = 2 * Math.PI / wavelength;
  const twoPi = 2 * Math.PI;
  for (let i = 0, j = 0; j < count; i += stride, j++) {
    const t = (phi0 + ks * HEAPF64[(z >> 3) + i]) % twoPi;
    theta[j] = t < 0 ? t + twoPi : t;
    delta[j] = HEAPF64[(pz >> 3) + i];
    px[j] = HEAPF64[(x >> 3) + i];
    py[j] = HEAPF64[(y >> 3) + i];
  }
  Module.onLuciferBunch({ slice: is, n, theta, delta, x: px, y: py });
});
