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
