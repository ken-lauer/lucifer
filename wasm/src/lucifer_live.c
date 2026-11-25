/* The live record of the WebAssembly build: take_stats_record (src/fel_track_line_mod.f90)
 * calls lucifer_live_row after each stats record, and the row goes to Module.onLuciferRow
 * when the page set one. The run blocks its worker until it ends, so this is how a page
 * draws while the run goes on. Without the callback nothing is copied. */

#include <emscripten.h>

EM_JS(void, lucifer_live_row, (int irec, int nrec, double z, double power, double energy,
                               double bunching, int nslice, const double *slice_power,
                               const double *slice_bunching), {
  if (!Module.onLuciferRow) return;
  Module.onLuciferRow({
    irec, nrec, z, power, energy, bunching,
    slicePower: HEAPF64.slice(slice_power >> 3, (slice_power >> 3) + nslice),
    sliceBunching: HEAPF64.slice(slice_bunching >> 3, (slice_bunching >> 3) + nslice),
  });
});
