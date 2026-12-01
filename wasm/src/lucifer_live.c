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

/* What particles the page wants with this record: a slice, 0-based, -2 for every slice
 * in turn, or -1 for none. Module.luciferBunchMode is "center" for the slice in the middle
 * of the window and "whole" for all of them. It is asked no oftener than the page can
 * draw, less often for the whole bunch since every particle is then read, and always at
 * the last record so that the plot a finished run leaves is its final state. */
EM_JS(int, lucifer_live_bunch_slice, (int nslice, int irec, int nrec), {
  if (!Module.onLuciferBunch) return -1;
  const whole = Module.luciferBunchMode === "whole";
  const now = performance.now();
  if (irec < nrec && now - (Module.luciferBunchTime || 0) < (whole ? 250 : 100)) return -1;
  Module.luciferBunchTime = now;
  return whole ? -2 : nslice >> 1;
});

/* One slice's particles, narrowed to single precision, which is plenty for a plot: the
 * ponderomotive phase phi0 + ks z, the relative momentum offset, and the transverse
 * position.
 *
 * A slice on its own goes to the page as points, thinned to a few thousand, with the
 * phase folded into one period.
 *
 * The whole bunch goes as two histograms, filled a slice a call and sent with the last.
 * Along the window a particle sits at its slice's number plus its phase as a fraction of
 * the slice's periods. The ranges of the other three axes are those of the frame before,
 * opened by a fifth, since the particles are read once and not kept: the first frame
 * takes them from the first slice that has any, and a particle outside lands in the edge
 * bin. */
EM_JS(void, lucifer_live_bunch, (int is, int nslice, int whole, int n, const double *x,
                                 const double *y, const double *z, const double *pz,
                                 double phi0, double wavelength, int n_wavelength), {
  const ks = 2 * Math.PI / wavelength;
  const twoPi = 2 * Math.PI;
  const X = x >> 3;
  const Y = y >> 3;
  const Z = z >> 3;
  const P = pz >> 3;
  if (!whole) {
    if (n < 1) return;
    const stride = Math.max(1, Math.ceil(n / 4096));
    const count = Math.floor((n + stride - 1) / stride);
    const theta = new Float32Array(count);
    const delta = new Float32Array(count);
    const px = new Float32Array(count);
    const py = new Float32Array(count);
    for (let i = 0, j = 0; j < count; i += stride, j++) {
      const t = (phi0 + ks * HEAPF64[Z + i]) % twoPi;
      theta[j] = t < 0 ? t + twoPi : t;
      delta[j] = HEAPF64[P + i];
      px[j] = HEAPF64[X + i];
      py[j] = HEAPF64[Y + i];
    }
    Module.onLuciferBunch({ mode: "center", slice: is, nslice, n, theta, delta, x: px, y: py });
    return;
  }

  const NX = 240;
  const NY = 160;
  const NT = 160;
  let b = Module.luciferBins;
  if (is === 0 || !b) {
    const old = b && b.seen ? b : null;
    const open = (lo, hi) => {
      const mid = 0.5 * (lo + hi);
      const half = 0.6 * (hi - lo) || 1e-12;
      return [mid - half, mid + half];
    };
    b = Module.luciferBins = {
      long: new Float32Array(NX * NY), trans: new Float32Array(NT * NT), count: 0, seen: false,
      d: old ? open(old.dMin, old.dMax) : null, x: old ? open(old.xMin, old.xMax) : null,
      y: old ? open(old.yMin, old.yMax) : null,
      dMin: Infinity, dMax: -Infinity, xMin: Infinity, xMax: -Infinity, yMin: Infinity, yMax: -Infinity,
    };
  }
  if (n > 0 && !b.d) {
    const range = (base) => {
      let lo = Infinity;
      let hi = -Infinity;
      for (let i = 0; i < n; i++) {
        const v = HEAPF64[base + i];
        if (v < lo) lo = v;
        if (v > hi) hi = v;
      }
      const mid = 0.5 * (lo + hi);
      const half = 0.75 * (hi - lo) || 1e-12;
      return [mid - half, mid + half];
    };
    b.d = range(P);
    b.x = range(X);
    b.y = range(Y);
  }
  if (n > 0) {
    const period = twoPi * Math.max(n_wavelength, 1);
    const sx = NX / nslice;
    const sd = NY / (b.d[1] - b.d[0]);
    const tx = NT / (b.x[1] - b.x[0]);
    const ty = NT / (b.y[1] - b.y[0]);
    for (let i = 0; i < n; i++) {
      let t = (phi0 + ks * HEAPF64[Z + i]) % period;
      if (t < 0) t += period;
      const d = HEAPF64[P + i];
      const vx = HEAPF64[X + i];
      const vy = HEAPF64[Y + i];
      const ix = Math.min(NX - 1, Math.floor((is + t / period) * sx));
      const id = Math.min(NY - 1, Math.max(0, Math.floor((d - b.d[0]) * sd)));
      b.long[id * NX + ix] += 1;
      const jx = Math.min(NT - 1, Math.max(0, Math.floor((vx - b.x[0]) * tx)));
      const jy = Math.min(NT - 1, Math.max(0, Math.floor((vy - b.y[0]) * ty)));
      b.trans[jy * NT + jx] += 1;
      if (d < b.dMin) b.dMin = d;
      if (d > b.dMax) b.dMax = d;
      if (vx < b.xMin) b.xMin = vx;
      if (vx > b.xMax) b.xMax = vx;
      if (vy < b.yMin) b.yMin = vy;
      if (vy > b.yMax) b.yMax = vy;
    }
    b.count += n;
    b.seen = true;
  }
  if (is === nslice - 1 && b.seen) {
    Module.onLuciferBunch({
      mode: "whole", nslice, n: b.count, nx: NX, ny: NY, nt: NT,
      long: b.long.slice(), trans: b.trans.slice(), d: b.d, x: b.x, y: b.y,
    });
  }
});
