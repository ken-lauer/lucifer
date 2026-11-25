---
title: Lucifer changelog
short_title: Changelog
tags: [record]
---

# Lucifer changelog

Development history of Lucifer, newest first. Until 2026-10-21 Lucifer was developed on
the `lucifer-dev` branch of a fork of `bmad-sim/bmad-ecosystem`, which stays as the record
of that history. The entries before that date describe that branch.

- 2026-11-25 Added: a WebAssembly build and a WebGPU device backend, both experimental. `wasm/`
  compiles Lucifer and Bmad for a browser or node on one thread, with a web page that runs an
  input file and plots its records as they are taken, and its stats files agree with a native run
  to between 8e-13 and 1.3e-5 on four examples. `run.device = "webgpu"` asks for the new backend
  (`src/device/lucifer_webgpu.cpp`), which a native build carries in place of Metal when configured
  with `LUCIFER_DAWN_ROOT` and the WebAssembly build carries in a browser. It runs the averaged
  step and the unaveraged mode under the slices propagator, with the field set, the chamber wake
  and slice migration, and refuses the spectral propagator. `check_device.py --device webgpu`
  passes 203 of the 204 checks it reaches before the spectral propagator, inside the Metal ceilings,
  and its lockstep levels are the Metal backend's except in the transverse map, about 3 ulp
  against 1.3. `lucifer --version` now names the backend a build carries, `metal`, `webgpu` or none, and a
  build asked for the other one refuses by name. The device seam gained `luc_dev_backend` for
  that. Measurements and limits are in `wasm/README.md`.
- 2026-11-24 Fixed: a time-dependent run whose integration step slipped the field by more than one
  slice started from noise that was too strong by that number, and nothing said so. `track_fel_line`
  couples a plane of the field to the slices beneath it for a step and then moves the field by the
  step's slippage. At r planes a step a plane meets the beam of one plane in r, and the window is r
  sets of planes that exchange no light, each with the shot noise of 1/r of the electrons of its
  spacing. On `examples/sase` at one wavelength per slice the pulse energy at the end of the first
  undulator was 2.01 +- 0.15 and 2.99 +- 0.21 times that of a step of one period, at steps of two
  and three periods, over eight seeds, and 2.86 +- 0.03 with unaveraged undulators. A quiet load
  with a seed field is unchanged to 1%, and so is the spectral propagator at its derived plane of 15
  wavelengths. The new key `run.step_slip_max`, 1.05 by default, is the largest slippage of a step
  in planes of the field. A step that the lattice leaves to the program is derived within it: with
  `window.n_wavelength = 1` on the Aramis line the step from the gain alone was four periods, 4.01
  +- 0.24 times too strong, and is now one. A step that the lattice states beyond it is refused
  where the beam carries noise, with `THE INTEGRATION STEP OF <element> SLIPS THE FIELD BY <r>
  PLANES`, the largest `ds_step` and the smallest `window.n_wavelength` that are accepted. A quiet
  load is accepted with the line `! step slippage / plane = <r>, above 1.05`. The header prints
  `step slippage / plane` and the statistics file records `setup/step_slip` and `setup/step_from`.
  No example and no tier exceeds 0.9963 planes a step in a run of more than one slice, and no
  recorded digit moves. 24 runs of five check scripts, in windows of one wavelength at a step of
  three periods, hold identities and set the key to 0. Three rows of `docs/generated/validation-
  measured.md` change in their names, which count the arrays of a statistics file, by the two new
  records. `check_diagnostics.py` holds the refusal, the derived step and the two accepted cases,
  and `docs/validation.md` records the measurements under `val-step-slip`.
- 2026-11-24 Fixed: the record that a run reports as the mode peak was chosen by the last bit of the
  field where several records hold the same power. After the last undulator of a line the power
  inside the split angle is the same at the end of every element to a few parts in 1e16, and
  `fel_stats_convergence` took the strict maximum among them. `run/z_mode_peak` then moved by an
  element, and `run/bunching_peak` by percent, with a change of compiler, of Bmad release or of the
  order of a sum: between Bmad 20261120-0 and 20261122-0 it moved in ten examples. The peak is now
  the first record whose power is within 1e-12 of the largest, which on such a plateau is the end of
  the undulator. `tests/scripts/example_record.py` takes `peak_power_s` by the same rule. 49 values
  of `examples/measured.tsv` move: `mode_peak_s` and `bunching_peak` in 20 runs and `peak_power_s`
  in nine, each from a later record of a plateau to its first. The bunching at the peak changes by
  0.03% to 7.8%, the largest in `taper`, 0.0723 to 0.0779, where the peak goes from 56.76 m to 56.24
  m. No other value of that file moves, and no row of `docs/generated/validation-measured.md`.
  `check_diagnostics.py` holds the rule on a segment followed by a drift, a quadrupole and a drift,
  where the strict maximum gave 4.43 m or 4.51 m according to the seed and the rule gives 3.99 m.
  Against the conda-forge packages of Bmad 20261023.0, 20261120.0 and 20261122.0 the peak records
  now agree in 28 of 30 example runs. The two that differ are quiet runs of `space_charge` whose
  power is amplified rounding, 1e-15 W, and differs itself between the releases.
  `docs/validation.md` records the measurements under `val-mode-peak`.
- 2026-11-24 Fixed: the keep mode under the quiet start stored copies of a particle beyond the end
  of its slice. `keep_initial_state` placed copy j of a particle of phase theta0 at theta0 + 2 pi j
  / beamlet_size, so that a copy of a particle in the last wavelength of a slice lay past the end of
  the slice: 47022 of 320000 copies in slices of three wavelengths and 139855 in slices of one, in
  the load of `check_load.py`. The averaged step is periodic in the phase and did not distinguish
  such a copy. With `run.migrate = true` the first call of `fel_migrate_slices` moved it to the next
  slice, and its beamlet was then quiet in neither slice. Copy j now stands at 2 pi floor(theta0 / 2
  pi) + mod(theta0 + 2 pi j / beamlet_size, 2 pi), in the wavelength that holds its particle. A run
  with `run.migrate = false` is unchanged: the SASE pulse energy of `examples/import` agrees along
  the line to 6e-11, and no recorded digit of a check or of an example moves.
  `docs/generated/layouts.md` changes in the largest and the smallest time of its keep-mode dump,
  since a dump holds each returned copy one wavelength from where it was. On `examples/import` with
  no shot noise and migration on, over eight seeds, the pass at the end of the first undulator moved
  45356 to 46382 of the 400000 macroparticles where a later undulator moved 33636 to 34909, and it
  now moves 33645 to 34504. The pulse energy that migration adds to this load is lower by 27% at the
  end of the second undulator and by 12% at the end of the third. It is unchanged at the exit, 9% of
  the SASE pulse energy, since the drift within one undulator separates the beamlets of the
  wavelength at one end of every slice as well. `docs/migration.md` states this under `mig-keep` and
  records the measurement under `mig-keep-measured`, whose rows are in
  `docs/figures/migration-keep.tsv`.
  `check_load.py` holds every phase of the keep load's dump to its slice, at three wavelengths per
  slice and at one. In slices of one wavelength at the example's step of three periods the SASE
  pulse energy was three times that at a step of one period, 42.6 pJ against 14.9 pJ, so the runs of
  that slice length were made at one period. The program gives no warning of a step that advances
  the field more than one slice.
- 2026-11-23 Changed: the minimum Bmad release is 20261122-0, in `BMAD_RELEASE` and in
  `environment.yml`, and `track_fel_line` no longer keeps a copy of the element for each thread of
  an interlude. That release tracks a bunch with a `lat_param_struct` of the call's own and writes
  `param%unstable_factor` only where it changes, which is what the routine `private_elements` and
  its arrays `ele_t`, `lord_t` and `branch_t` did from Lucifer's side, so `track1_bunch` is handed
  the lattice's element again. On twelve cores, with `examples/lcls_electrons` at a hundredth of its
  charge, the thread time in `track1_bunch` is 21.2 s and 21.4 s where it was 23.3 s and 20.3 s, and
  every array of the statistics file is unchanged. On the 128 cores of a Perlmutter node, on the
  line of one LCLS undulator and 18 drifts and quadrupoles with 1.9e8 electrons, the thread time in
  `track1_bunch` with Bmad's change is 866, 980, 1061 and 1340 s at 16, 32, 64 and 128 threads,
  where it was 792, 901, 978 and 1277 s with the copies and 22640 s at 128 threads with neither. The
  interlude takes 26.1 s at 128 threads where it took 25.6 s. The release's `bmad_standard`
  quadrupole map includes the exact kinematic terms, as one step of a split, and with it ten rows of
  `docs/generated/validation-measured.md` move, each a residual at rounding or a difference far
  inside its tolerance, and no row against Genesis4 moves in its printed digits. Of the 1340 values
  of `examples/measured.tsv`, 86 move in seven examples: the 64 of `space_charge` that are at
  rounding, and 22 that are the position of a maximum over records of equal power, `mode_peak_s` and
  `peak_power_s`, with the bunching read at it, `bunching_peak`. Between Bmad 20261023-0 and
  20261120-0 the power and the bunching of eight examples are the same to the last bit, and between
  20261120-0 and 20261122-0 they differ by 7e-12 to 7e-7. The two trackers of Bmad that
  `check_element_offsets.py` prints for the record both move a kicked wiggler by its kick at this
  release, where `bmad_standard` moved it by twice the kick and `runge_kutta` not at all.
  `docs/user-guide.md`, `docs/validation.md`, `docs/input-reference.md` and `docs/performance.md`
  state the release and what depends on it.
- 2026-11-23 Changed: slice migration has a page of its own, `docs/migration.md`, an explanation
  followed by its record. It holds the section `sec-migration` and its Genesis4 source block, the
  effect of migration on a load of beamlets under the label `mig-beamlets`, and under the heading
  `Measurements` (`mig-measured`) the two records `pl-migration-radiation` and
  `pl-migration-electrons`, each with the label it had. The text is moved from
  `docs/particle-load.md` and no number changes. `docs/particle-load.md` is an explanation alone:
  the record of that page supported its section on migration and none of the others. It ends with a
  table, `pl-evidence`, of the pages on which the measurements of the load are recorded. The new
  page states what the first migration pass does to the copies of the keep mode, under the label
  `mig-keep`. Under the quiet start `keep_initial_state` places the copies of a particle over one
  wavelength from its phase, so that a copy can lie beyond the end of its slice, and
  `fel_migrate_slices` transfers such a copy at the first pass. The fraction $(1 - 1/b)/n$ of the
  beamlets is then separated with no drift, for a beamlet of $b$ and a slice of $n$ wavelengths. The
  record of 2026-11-12 holds the six numbers of macroparticles per slice that were measured on the
  example `sase`, 256 to 8192, where the manual held two, and the row of FLASH1 at 12 m, and it
  states which of its fields were added after the day of the measurement. The page says that this
  separation follows from the placement of the copies, which the loader could change, and that its
  radiation has not been measured. The argument for a power inversely proportional to the number of
  macroparticles per slice is stated at a fixed size of a beamlet. The record says of three of its
  results that they are not explained or not known: the lower fraction of beamlets of 8 in the
  example `sase`, the pulse energy of FLASH1 at the exit, which is lower with migration on, and the
  position of the upper end of each range. The page gives the radiation added to a load of beamlets
  as the first reason for the default, and it states in words what follows for a run. That statement
  says that the scan ends at 8192 macroparticles per slice with the whole range above one percent of
  the SASE power, and that it does not hold for the keep mode under the quiet start.
  `docs/user-guide.md` holds the steps of a run with migration under the label `ug-migration`.
  `docs/index.md` lists migration of a beamlet as a whole among the features the program does not
  have. `docs/particle-load.md` states that the weight method in the keep mode gives the shot-noise
  level exactly where every particle of the bunch represents at least one electron.
  `docs/glossary.md` defines the two meanings of seed, the seed field and the random seed, and its
  entry for the load names the three modes. The README of `examples/lcls_electrons` links to the new
  page, and `docs/index.md` and `docs/myst.yml` list it.
- 2026-11-23 Fixed: the checks of `run.interlude_ds_step` hold under Bmad 20261122-0. Two rows of
  `tests/scripts/check_diagnostics.py` compared a run whose interlude elements are cut into pieces
  with the run that tracks them whole, at 1e-9 in the exit power, and failed at 1.014e-9 on a build
  against that release, on Linux and on macOS. Its `bmad_standard` quadrupole map is one step of a
  fourth-order split of the paraxial map and the kinematic remainder, where the earlier map was the
  paraxial one, which composes exactly. A quadrupole whole and the same quadrupole in pieces
  therefore differ by the splitting error of one step. The check now makes two comparisons that hold
  under either map, each at 1e-9: the run with the pipe alone cut against the whole-element run, and
  the run with every interlude element cut against a lattice split by hand into the same pieces. A
  row holds that a step of 0.15 m cuts the pipe and not the quadrupole. The whole quadrupole against
  its pieces has no tolerance: the coordinates converge as the fourth power of the length of a
  piece, and the exit power differs by 1.0e-9 on the check's line and by up to 6.9e-9 along the
  second wiggler, without order in the quadrupole strength. `docs/validation.md` records the
  measurements, and `docs/input-reference.md` states that a quadrupole in pieces differs from the
  quadrupole whole.
- 2026-11-22 Changed: the particle load has a page of its own, `docs/particle-load.md`, divided from
  `docs/fel-physics.md`. It is an explanation. It holds the three values of `beam.load_mode` and the
  two switches in two tables, the sequence that generates a load, the sample, keep and electrons
  modes, the quiet start, the two methods of the imposed shot noise with the groups and the quiet
  floor, and the resampler, each under the label it had (`sec-loading`, `sec-electrons`,
  `sec-quiet`, `sec-noise`, `sec-import`) and with its Genesis4 source block. Its sentences are
  rewritten as full declarative ones, and no statement is removed. The measured numbers that stood
  in the paragraph on migration are a record under the heading `Measurements` of
  `docs/migration.md`: the radiation that migration adds to a load of beamlets in `sase`, LCLS and
  FLASH1, recorded on 2026-11-12, and the pulse energy with migration on over that with migration
  off for the electrons mode and for the weight load, recorded on 2026-11-21. The explanation states
  their conclusion in words and links to them. Each of the 113 numerals removed from
  `docs/fel-physics.md` stands in the two new pages. `docs/fel-physics.md` keeps the heading of each
  section with a sentence and a link, and its section on particle dumps, `sec-pardump`, is a section
  of its own. Three statements are corrected to the program as it is. The first-order kick is the
  one method other than the weight method, where the text spoke of two. The rule of fewer beamlets
  in a slice of little charge acts under the first-order kick and the quiet start, where the text
  said under `shot_noise`, and the weight method does not use `beam.beamlet_min_electrons`. The
  default window of a Gaussian bunch is $2\sigma_z\sqrt{2\ln N_0}$ long for $N_0$ electrons in the
  central slice, and $8\sigma_z$ where $N_0$ is less than one. Five further statements are held to
  the source. In the keep mode the phase of a particle is taken modulo the length of its slice,
  $2\pi$ times `window.n_wavelength`, where the text gave $2\pi$, and the copies occupy the one
  wavelength that begins at that phase. The first-order kick is applied at $\lfloor (b-1)/2 \rfloor$
  harmonics for a beamlet of $b$. The sample mode loads fewer than `beam.n_particle` macroparticles
  in a slice of few electrons under either method, since the weight method omits a beamlet that is
  assigned no electron. The weight method refuses a load with `quiet_start = false`, and in the keep
  mode it counts the electrons of each particle of the bunch. The keep mode rounds its number of
  slices up, and the resampler rounds to the nearest integer. The record of 2026-11-12 states the
  commit `31be058`, the beamlet size, the seeds and the positions that were recorded with it. The
  README of `examples/lcls_electrons` links to the new page, and `docs/index.md` and `docs/myst.yml`
  list it.
- 2026-11-22 Changed: a section of the physics manual is referred to by its label alone, and a check
  holds every label reference of the manual. The 126 links of the form `fel-physics.md#label` in 13
  pages are references by label, `#label`, which the site resolves wherever the section stands. The
  816 cross-references of those pages have the same target and the same text in the built site as
  before. The 138 citations of the form `fel-physics.md sec-x` in the comments of 17 files of `src/`
  and `programs/` and of 19 scripts and lattices read `manual sec-x`, and
  `docs/generated/api.md` quotes them so. The comment of one Genesis4 input file,
  `tests/genesis4/time_dependent/Aramis-td-sase-filter.in`, keeps the old form: the key of the
  cache of Genesis4 references covers the text of every input file, so an edit to that comment makes
  the validation suite run the whole reference set again. The links of the READMEs keep the file name, since the
  forge does not resolve a label. `tests/scripts/check_labels.py` reads the 1170 labels of the pages
  in the contents and of the generated pages they include. It fails on a label defined twice, on a
  reference `#label` that names no label, on a link `page.md#label` whose page does not define the
  label, in a page or in a README, and on a section label cited in the source that the manual does not
  define. It runs with the other page checks, in the examples job of the keystone and in the docs
  job of CI. Before it, the link check read the file of a link and not its anchor, and the site
  built with a warning on a reference that did not resolve. On `main` it found three references
  that rested on a heading with no label: two to `Building` in `docs/user-guide.md` and one in
  `docs/startup-noise.md`. Both headings have a label now. No section moved and no sentence of a
  page changed.
- 2026-11-22 Changed: every page of the manual declares its kind, and every figure is tied to the
  script that draws it. A page is a tutorial, a how-to guide, a reference, an explanation or a record,
  and an explanation or a guide may be followed by its record. The kind is the key `tags` in the
  front matter of each of the 46 pages in the contents of `docs/myst.yml`, in the first Markdown cell
  of the three notebooks, and it is written by `report_examples.py`, `report_api.py`,
  `report_python_api.py` and `report_layouts.py` for the pages they generate.
  `tests/scripts/check_page_kinds.py` fails on a page of the contents with no `tags`, with a value
  outside the five, or with two kinds other than an explanation or a guide and its record.
  `docs/figures/sources.tsv` names the 73 images the pages show in three classes: 40 that the
  keystone redraws at every run, 22 that a full run of `examples/run_examples.sh` redraws, and 11
  that a script draws when it is run by hand, each of those with the SHA-256 of its script and of the
  files the script reads. `tests/scripts/check_figure_sources.py` fails on an image that the file does
  not name and on a hash that no longer matches, and `--update` rewrites a hash after its image is
  redrawn. Both checks run in the examples job of the keystone and in the docs job of CI. The record
  of `docs/electrons-mode.md` begins at the heading `Measurements`, and the README offers the
  quickstart notebook for a first run and the examples for a reader with a task. No page gained or
  lost a sentence otherwise, and no image was redrawn.
- 2026-11-22 Added: a page for the electrons mode, `docs/electrons-mode.md`. It has two parts. The first
  describes the mode and holds no result of a run: the load, the keys the mode uses and refuses, the
  number of particles and their memory as a table and a figure by charge, on the host in FP64 and on
  the device in FP32, the run time, and the limits of the mode. The second, Measurements on the
  examples, holds every measured number: the memory and the run time of `lcls_electrons` on 12 and on
  128 cores, the migration pass, and the comparison with the weight load.
  `docs/figures/electrons_memory_figure.py` draws the figure and prints the table. The text was a
  section of `docs/fel-physics.md`, which keeps a summary under the same anchor. The comparison over 48 seeds is
  now a table by position along the line. `docs/validation.md` said that comparison was over 16 seeds.
- 2026-11-22 Changed: the pages that lead to the electrons mode. `docs/user-guide.md` has a section,
  The three loads, that states what each value of `beam.load_mode` loads and what determines the
  number of particles. `docs/shot-noise.md` says in its introduction and in its Scope section that the
  mode has the shot noise by construction and that neither method of `beam.shot_noise_method` is
  applied in it. The pages of the examples `frames`, `flash1`, `lcls` and `lcls_electrons` were built
  but absent from the contents of the site, and `docs/myst.yml` now lists them. `docs/fel-physics.md`
  stated the comparison of the two loads on the window of `sase` twice, once with 16 seeds and once
  with 48. The sentence with 16 seeds was left from an earlier measurement and is removed. Four sentences of
  `docs/user-guide.md` that spoke of what a method costs or buys now state the run time and what the
  method computes.
- 2026-11-21 Fixed: an interlude no longer loses its threads to one variable of Bmad's. Bmad's
  `check_aperture_limit` sets `param%unstable_factor` to zero at each call, twice for every
  particle, and `param` belongs to the branch of the lattice, which all the threads of an
  interlude shared, so every one of those writes took the cache line from another core. On a
  node of 128 cores the interlude spent 22600 thread-seconds in `track1_bunch` over 18 elements
  and 1.9e8 electrons, 6.5 µs for each particle, and took the same 225 to 230 s at 64 and at
  128 threads. Each thread now tracks through a copy of the element whose branch is its own
  (`private_elements` of `src/fel_track_line_mod.f90`), with the lattice's parameters and the
  lattice's elements. The same interlude then spends 1280 thread-seconds in `track1_bunch` and
  takes 25.6 s at 128 threads, and 76 s where it took 458 s at 16 (`docs/performance.md`). The
  example `examples/lcls_electrons` takes 1519 s on that node where it took 2623 s, its
  interludes 133 s where they took 1235 s. The tracking of every particle is unchanged, and no
  result changes.
- 2026-11-21 Changed: the seam interlude keeps one Bmad bunch for each thread. An interlude takes
  each slice through Bmad's `track1_bunch`, and it allocated the slice's bunch, 224 bytes a
  particle, for every slice of every element and freed it again. On twelve threads that was 12
  percent of the interlude's thread time and grew with the number of threads, 0.37 thread-seconds
  at two threads and 1.41 at twelve on 9.6e6 electrons. Each thread now keeps its bunch's
  particle array for the whole walk, at the size of the largest slice it has met, and the
  interlude of that run takes 0.91 s where it took 1.03 s. Every particle is converted and
  tracked as before, and no result changes. `timing/` of the stats file gains
  `interlude_to_bunch`, `interlude_track` and `interlude_to_slice`, the interlude's time in the
  conversion to bunches, in `track1_bunch` and in the conversion back, summed over the threads.
  A particle's label is no longer read back from the bunch after an interlude, where a label
  above 2147483647 did not fit.
- 2026-11-21 Added: `beam.load_mode = "electrons"` loads one particle for every electron of the
  bunch. The charge of the window is counted as a whole number of electrons, the slices' numbers
  are one multinomial draw with that total, and every electron has its own transverse
  coordinates, energy and phase, so the shot noise is the load's own and nothing is imposed
  (`load_electrons` of `src/fel_init_mod.f90`, `docs/fel-physics.md`). Each slice has a random
  state of its own and the slices are loaded in threads, the same at any thread count. A value
  other than the default in `beam.n_particle`, `quiet_start`, `beamlet_size`,
  `beamlet_min_electrons` or `shot_noise_method` is refused in this mode, and a bunch file is
  accepted only if each of its particles is one electron. `fel_migrate_slices` now runs in
  threads and leaves the slices of the serial scan to the bit, which `run.migrate_check` compares
  at every pass against `fel_migrate_slices_serial`: on 1e5 electrons per slice a pass takes a
  sixth of the serial time on twelve threads. The particle label, the count of macroparticles in
  the stats file (`setup/n_macroparticle`, now an 8-byte integer) and the count of particles
  moved are 8-byte integers. A beam file and a Bmad element wake, which go through a Bmad bunch,
  are refused above 2147483647 particles. A new key, `run.write_final_beam`, says whether the
  beam at the exit is written. It is on by default and off in the electrons mode, where the file
  would hold every electron. The example `examples/lcls_electrons` tracks the 192,386,391
  electrons of the LCLS window in 17 GB and 1 h 52 min on twelve cores, and in 31 GB and 44 min
  on a node of 128 cores, where the interludes take 47 percent of the walk
  (`docs/performance.md`): its gain length is
  3.537 m and its saturation point 65.02 m, where the weight load of `examples/lcls` has
  3.549 m and 65.20 m. The `electron-load` section of the validation suite
  (`tests/scripts/check_electron_load.py`) holds the load's counts, its bunching at one over the
  number of electrons at nine wavenumbers, its moments, the refusals, a bunch file, a tracked
  run with migration and the start-up energy against the weight load. No recorded digit moved.
- 2026-11-17 Fixed: statements in the documentation that the program had moved past. `docs/index.md`
  gave the device to the averaged method alone, listed the unaveraged mode among what the device
  refuses and stated a speedup of 7x to 12x: the device runs both methods, refuses space charge,
  spontaneous radiation, the coherent source and Bmad element wakes on an FEL element, and
  `docs/performance.md` measures 4.7x to 7.2x on a 256-point grid. `docs/input-reference.md` said
  the device refuses two live polarizations in the unaveraged mode and the escaped-field bank, where
  it runs the first and keeps the bank under the spectral propagator, and said the pulse and escaped
  files are in Genesis4's field format, where they are openPMD. `docs/validation.md` quoted thread
  speedups of 7.00x and 9.59x where `docs/performance.md` has 6.54x and 8.62x, named the smoke test
  under `tests/` where it is `programs/lucifer_smoke_test.f90`, and called `field.harmonics` a
  namelist. `docs/genesis4.md` said Lucifer is driven by three namelists. The count of check
  sections, twenty-eight in `docs/index.md` and twenty-nine in `README.md`, is replaced by a link to
  the list. The two references in `docs/performance.md` to the particle-path section of
  `docs/validation.md` resolved to nothing, and the section now carries the label
  `val-particle-path`.
- 2026-11-17 Fixed: the description of an input key is written in full. A key's description was
  stored in 240 characters (`fel_key_struct` of `src/fel_schema_mod.f90`) and a longer one was
  cut without a message, so the descriptions of `field.propagator` and `field.n_wavelength`
  ended in the middle of a sentence and that of `run.fft_plan` lost its period, in
  `python/lucifer/schema.json`, in the docstrings of `python/lucifer/models.py`, in the key
  tables of `docs/input-reference.md`, in the attributes under `params/` of the stats file and
  in the message of a refused value. The description is now a string of its own length. No
  other key's description changed, and no recorded digit moved.
- 2026-11-16 Added: the spontaneous radiation of one undulator is held to the closed forms of
  undulator radiation, in the `undulator-spectrum` section of the validation suite
  (`tests/scripts/check_undulator_spectrum.py`) and on a page of its own,
  `docs/undulator-spectrum.md`, whose seven figures the keystone redraws from the release build's
  run (`tests/scripts/report_undulator_spectrum.py`). The undulators are that of FLASH1, planar,
  at 165 periods and at 55 (`tests/bmad/und_flash1.bmad`), and the Delta afterburner of the LCLS
  in its circular mode at 707 eV and 4 GeV, helical, 100 periods (`tests/bmad/und_delta.bmad`).
  The radiating beam is one loaded slice of 62 electrons, each plane of whose pulse is what the
  slice radiated in one period, so one run gives the on-axis spectrum with no average over seeds.
  The peak of that spectrum at the fundamental frequency is `sinc^2(pi N nu)`: its full width at
  half maximum is 0.8859/N to four figures for the three undulators, and it differs from `sinc^2`
  by 1.2e-5 of its maximum at 165 periods, which is the difference of a pulse sampled once a
  wavelength. The energy radiated per unit angular frequency and solid angle at the maximum, in
  J s/sr an electron, is 1.0000 of the closed form with the coupling factor of the planar and of
  the helical undulator. Away from the axis the peak is displaced by `nu = -x`,
  `x = gamma_z^2 (k_perp/k_0)^2`, to 3e-4 of its width, where the resonance of undulator
  radiation is `nu (1 + nu) = -x`: the default propagator diffracts every frequency at the
  carrier's wavenumber and gives the red shift to first order, 5.2 widths of the peak from the
  resonance at x = 0.14. Under `field.propagator = "spectral"` the peak is on the resonance to
  0.03 of its width at 55 periods. The radiated energy at the maximum of each transverse
  wavenumber is the spectrum of the deposited source to 3e-7 in the averaged mode and to 0.01 in
  the unaveraged one: neither applies the angular factor of undulator radiation, which at
  x = 0.14 is 0.34 in the plane of the oscillation for FLASH1. On the Metal device the peak of
  the 55-period undulator has the width and the maximum of the CPU's, and the planes of its
  pulse differ from the CPU's by 2.6e-4 of the largest, in seven rows of the device
  section (`tests/scripts/check_device.py`). The section adds 78 rows to
  `docs/generated/validation-measured.md`, and the two builds agree in every digit of them.
- 2026-11-16 Changed: the Bmad transport model evaluates its quadrupole matrix in its own particle
  loop. `fel_transverse_track_bmad` called Bmad's `quad_mat2_calc` twice a particle a step, a
  call into Bmad's library that the compiler could not place in the loop. The routine now carries
  that matrix as a transcription of `quad_mat2_calc`, takes the sine and cosine of the focusing
  plane from one call of `fel_sincos`, and advances a plane with no focusing, the x plane of a
  planar element without `kx`, as the drift the matrix is at zero strength. The arithmetic is
  Bmad's and its rounding is not: on one cell of FLASH1 at 528 slices of 8192 particles under
  Lucifer's own models, 57 of the 166 arrays of the statistics file differ from the run before,
  by 1e-15 of themselves or less. On that cell the particle push takes 10.3 s where it took
  11.4 s, against 10.0 s under Genesis4's transport model, and the run 21.6 s where it took
  22.7 s. Four rows of `docs/generated/validation-measured.md` moved, each a difference at the
  level of rounding: the rotation and crossed-field rows near 1e-15 and two rows of the
  `fft-plan` section. The loop still makes one scalar sine and cosine call a particle.
- 2026-11-16 Changed: the Bmad transport model no longer asks `quad_mat2_calc` for the path-length
  coefficients. `fel_transverse_track_bmad` calls Bmad's `quad_mat2_calc` twice a particle a
  step, once a plane, and passed the optional `z_coef` and `dz_dpz_coef`, which Bmad then
  computed and the routine never read, since the path length is advanced in `fel_advance`. The
  two arguments are dropped and the matrix is the same. On one cell of FLASH1 at 528 slices of
  8192 particles under Lucifer's own models, every array of the statistics file is unchanged and
  the particle push takes 11.4 s where it took 12.0 s, the mean of three runs of each on 12
  threads.
- 2026-11-15 Added: a wisdom file of the machine, for the transforms the source's record of
  plans does not serve. `run.fft_plan = "wisdom"` planned from the text of
  `src/wavefront_wisdom_mod.f90`, which was measured with the FFTW of conda-forge on Apple silicon
  for the power-of-two grids, and every other platform and grid fell back to FFTW's estimated
  plan: both builds of the Linux CI job did, where a 256-point field solve read 2.69 s under the
  estimate and 1.61 s under a measured plan. `lucifer --fft-wisdom [<points> ...]` measures the
  plans of the square grids named, the powers of two from 32 to 2048 by default, at
  `FFTW_PATIENT`, and adds them to a file of the user's cache directory, named for the FFTW
  version and the build's processor. A grid the source's record serves, or the file holds, is not
  measured, and a call that measures nothing leaves the file's bytes alone. Under `wisdom` the
  planner tries the source's text, then the file, then the estimate, each text read, planned
  from alone and forgotten. A run never measures and never writes the file, so runs from one
  file repeat their last bits, and a run the source's text serves is planned the same whatever
  file the machine carries. `setup/fft_plan` and the resolved input file name `wisdom_file`
  where the file made the plan, and the fallback's warning line names the command. The new key
  `run.fft_wisdom_file` takes `cache`, a path or an empty string for none, and the environment
  variable `LUCIFER_FFT_WISDOM_FILE` stands for the cache file. The validation suite and
  `examples/run_examples.sh` set it to nothing, so no recorded digit belongs to a file of the
  recording machine, and no recorded digit moved. `check_fft_plan.py` measures a 127-point plan
  into a cache of its own, holds two runs from it to the same bytes in every array of the
  statistics file and to the estimated plan in the window energy, and holds a second
  `--fft-wisdom` to the file's bytes. The Linux CI job runs the command before the suite. The
  tracker's grid is always square, so the command takes square grids. The spectral propagator's
  transforms along tau stay on the estimate: a measured plan gains 2 and 7 percent at the
  lengths 40 and 48 the suite runs (`docs/performance.md`). The user guide gains a section on the
  cache directory, `~/.cache/lucifer` or `XDG_CACHE_HOME`, that lists the three files kept there,
  the wisdom file, the validation suite's Genesis4 reference sets and its device lock, with what
  writes and reads each, the key or environment variable that places it elsewhere and what
  removing it does. `tests/scripts/check_cache_page.py` holds that table to the code in the docs
  workflow and the examples job.
- 2026-11-15 Changed: the averaged field solve works in each thread's FFTW buffer, and the
  rounding of its arithmetic is fixed by the source. `fel_field_step` copied a plane into FFTW's
  aligned buffer and back at every transform, four copies and two passes a step with the source
  filter off, and allocated its megabyte source array once a slice a step. It now copies the
  plane into the buffer once, transforms, multiplies and transforms back there, and writes the
  plane back in the pass that divides by the transform's points, and the source is accumulated in
  a second buffer the thread keeps (`wavefront_fft2_buffers`, `wavefront_fft2_aligned`).
  `wavefront_fft2` keeps its interface. The passes are the new `src/fel_field_solve_mod.f90`,
  where each complex product is written out in its parts and the file is compiled with
  `-ffp-contract=off`. As complex array expressions in `fel_track_mod.f90`, at `-O3` with
  contraction on, the compiler multiplied them with fused or with separate instructions as the
  statements around them changed, so an edit that left the arithmetic alone moved the last bit of
  a run. On one cell of FLASH1 at 528 slices of 8192 particles the field solve takes 7.0 s where
  it took 10.9 s and the run 20.4 s where it took 25.0 s, against Genesis4's 19.1 s, and with
  Lucifer's own models 22.7 s where it took 27.2 s. On the Benchmark1-SASE line at 96 slices of
  2048 particles the field solve takes 11.3 s where it took 12.5 s and the walk 20.4 s where it
  took 21.7 s. `timing/` of the statistics file gains `init_beam`, `init_field`, `final_beam`
  and `final_field`, the seconds a run spends reading and writing its beam and field outside the
  walk: 1.14, 0.05, 1.17 and 0.22 s on that cell. Reading a beam file counts each slice's
  independent transverse samples in parallel, which took the read from 1.29 s. Fifteen rows
  of `docs/generated/validation-measured.md` moved, each a difference at rounding level, no
  Genesis4 tier's level moved in seven digits, and every tolerance holds unchanged.
  The estimate of a run's time is refitted, with a worst residual of 10.7 percent
  (`docs/performance.md`, `docs/validation.md`).
- 2026-11-14 Changed: the transverse transform is planned from a record of a measured plan, and a
  run on a power-of-two grid takes less time. `wavefront_fft2` planned with `FFTW_ESTIMATE`, which
  gives the same plan in every run and, at a 256-point grid, a plan 2.2 times slower on twelve
  threads than the one FFTW's planner finds by timing. A plan found by timing differs from one run
  to the next in the last bit of every output, so it cannot be made at run time.
  `util/make_fft_wisdom.py` measures the plans of the square power-of-two grids from 32 to 2048
  points once, at `FFTW_PATIENT`, and writes FFTW's wisdom text into
  `src/wavefront_wisdom_mod.f90`. Each thread reads the text, makes its plans from it alone and
  forgets it, so every run and every thread makes the same plan and no other plan of the program is
  made from it. The new key `run.fft_plan` takes `wisdom`, the default, `estimate`, the plan of
  every earlier run, and `measure`, a plan timed in the run, which does not repeat its last bits.
  A grid the text does not hold, or an FFTW that does not accept it, is planned as under
  `estimate`: the run writes a warning line, and the resolved input file and `setup/fft_plan` of
  the statistics file name the plan in use. On the Benchmark1-SASE line at 96 slices of 2048
  particles and twelve threads the field solve takes 12.5 s where it took 25.2 s and the walk
  21.7 s where it took 33.6 s, and on one thread the walk takes 186 s where it took 372 s. On one
  cell of FLASH1 at 528 slices of 8192 particles, where Genesis4 takes 19.1 s, Lucifer with
  Genesis4's models takes 25.0 s where it took 28.7 s (`tests/perf/flash1_cell_table.sh`,
  `docs/performance.md`). Seventeen rows of
  `docs/generated/validation-measured.md` moved, each a difference at rounding level or a level
  of the unaveraged mode in its fourth digit or beyond, and every tolerance holds unchanged. In `examples/measured.tsv` the positions of the
  mode's peak and of the peak power moved between neighboring records in fifteen runs, by 0.08 to
  0.76 m, with the bunching read there, since both curves are nearly level at their maxima and
  the last bits decide which record holds the largest value. No power or energy of an example moved in
  five digits. The new `fft-plan` section of the validation suite, `check_fft_plan.py`, holds two
  runs under `wisdom` and a run at one thread against one at eight to the same bytes in every
  array of the statistics file, holds `wisdom` to `estimate` in the window energy, measured at
  9.6e-16, and holds a 127-point grid under `wisdom` to the arrays of `estimate`. The estimate of
  a run's time is refitted to the new measurements, and the copies of `wavefront_fft2` into
  FFTW's buffer and back, which stay, are 9.4 percent of the samples of the 96-slice run.
- 2026-11-13 Added: the chamber wake of `[wake]` runs on the Metal device in the averaged mode. A
  device run with `wake.on` was refused. The host now forms each slice's decrement of gamma over one
  step, `eloss*dz/m_electron`, in double precision at an FEL element's entry, and the push kernel
  adds its slice's value to the energy offset after its Runge-Kutta stages, where
  `fel_wake_apply_slice` acts in the CPU's step. The device carries the phase as a fixed-point
  variable of its own, so the phase is untouched where the CPU rescales z. No pass and no readback
  is added, and the device's busy seconds on the two SASE windows of `tests/perf` are 0.063 and
  0.280 s with the wake on against 0.066 and 0.284 s without it. Between undulators the host applies
  the wake as before, and after a migration event the refreshed loss rates go up with the next
  element. With the device in the twin's role `run.fp32_check` covers the wake, and the CPU twin
  still refuses it. `check_device.py` holds the lockstep rows with the wake on under the ceilings of
  the window without it, the window power against the CPU's at 1.8e-6, the energy the wake removes
  at 2.8e-5 of itself, two device runs identical on every array of the statistics file, the run
  under the spectral propagator, and on a migrating window the wake record's 49 refreshes at the
  CPU's positions with rates within 3.7e-4. The new key `run.device_wake_mutate` enlarges the
  device's decrement by 2^-4 for that check, which then reads 6.25e-2. On `examples/sase_wake` the
  device's exit power is 19.103 MW against the CPU's 19.122 MW and its exit pulse energy 1.3242 nJ
  against 1.3268 nJ, where the wake lowers the exit power from 57.5 MW, and the run takes 9.8 s
  against 40.5 s on twelve threads. A wake with a mean loss rate of 74 keV/m lowers gamma by 55000
  spacings of the single-precision energy offset a step, and the energy removed over that line
  agrees with the CPU's to 9.0e-7 of itself (`docs/validation.md`, the chamber wake on the device).
  Bmad element `sr_wake` definitions on an FEL element, space charge and the unaveraged mode with a
  wake stay refused with the device.
- 2026-11-13 Changed: the run prints its settings in boxes, and no program reads what it prints.
  The header has one part for each table of the input file, with a row for each key under the key's
  own name, its value with a unit, and a mark where the value was derived (`*`) or set on the command
  line (`~`). A `derived` part holds the quantities that follow from the settings, among them the
  Pierce parameter, the gain and cooperation lengths, and the ratios slippage over window, cooperation
  length over slice, beam size over grid cell and gain length over step. A `storage` and a `work` part
  state the files the run will write and the steps it will take. A line that begins with `!` warns
  where a ratio is outside the range the defaults are derived for. The closing block has a `result`,
  a `timing` and an `output` part. The boxes are drawn in Unicode where the locale is UTF-8 and in
  ASCII otherwise, and `--ascii` and `--unicode` choose one. On a terminal the progress is one line
  rewritten in place, and `--progress` with `bar`, `table` or `none` chooses. The messages of setup and of Bmad's lattice parser are printed with `--verbose`
  alone. The run writes `<out_root>.resolved.toml`, the input file with every key filled, which
  reproduces the run. Every number the printout shows is in the stats file as a value: three new
  groups, `setup/` for what the program worked out before tracking, `timing/` for the wall clock by
  phase with the estimate, and more scalars in `run/`, whose attributes `files` and `file_bytes` list
  the files written, and an `origin` attribute on each key of `params/`. A `load_only` run writes a
  stats file with `params/`, `setup/` and no record. The package takes a run's dumps from that list
  and its `out_root` from its own arguments, and `lucifer.stats.scalars` returns a group as a dict.
  The checks, the examples runner and the performance scripts read those values where they matched
  printed lines, and `python -m lucifer.stats <file> <group/name>` prints one for a shell script. A
  key the program derived is marked derived whether the input file left it out or stated the value
  that asks for the derivation. No program message names a Markdown file. `lucifer --help` prints the arguments, the
  options and the files a run writes, `lucifer --version` also prints the device backend, which the
  no-argument output carried, a run with no argument prints one usage line and exits with 2, and an
  option the program does not know is refused. Three scripts that nothing
  ran are removed: `check_comments_only.py`, `check_prose_only.py` and `report_numbers.py`.
- 2026-11-12 Changed: `beam.n_particle` is derived where the input file does not set it in the
  sample mode: 512 beamlets of the beamlet size, 2048 macroparticles for a run that carries the
  fundamental alone and 4096 with the third harmonic. The header states the count and its origin. A
  set count is loaded as set. The keep mode, where the key counts the particles of
  the bunch, and a run from a dump are unchanged. The result follows the beamlets in a slice and not
  the macroparticles. In seeded steady-state runs of nine machines, three real and six scaled from
  them, the gain length is short by an amount inversely proportional to the beamlets: by 0.5% for
  LCLS, 0.7% for FLASH1 and 1.7% for Aramis at 512, and by 3 to 5% for the two most
  emittance-dominated scalings ([](shot-noise.md#shot-count)). The error grows with the beam
  emittance over the radiation's and falls with the current, and it does not follow the Rayleigh
  length over the gain length. The gain length of one seeded run varies between seeds by 3 to 5% at
  512 beamlets. In a seeded run the third harmonic's power before saturation is 4.7 times too high at
  512 beamlets of 8. The LCLS example states no `beam.n_particle` and loads 2048 macroparticles
  where it loaded 4096. `docs/fel-physics.md` states the radiation that slice migration produces by
  separating the members of a beamlet: 0.011 to 0.027 of the SASE power at 8192 macroparticles a
  slice in the example `sase` and 0.09 to 0.21 at 1024, a share of the start-up that the amplified
  radiation outgrows, with the test, the same input with `shot_noise = false`.
  `check_shot_noise.py` holds the derived count and a set count. The unaveraged
  mode takes the same beamlet size as the averaged, 4 for the fundamental, where it took 8 at least:
  over the Aramis line in that mode the gain length at beamlets of 4 and of 8 is 2.4219 and 2.4223 m
  with 512 beamlets, and the maximum power agrees to 2%. The averaged twins of the examples
  `unaveraged` and `mixed_line` no longer set `beamlet_size`, both runs of each pair deriving 4.
- 2026-11-12 Changed: `beam.beamlet_size` is derived from the harmonics the run carries where the
  input file does not set it. It is twice the highest harmonic of `field.harmonics` plus 2, which is
  4 for the fundamental alone, 8 with the third harmonic and 12 with the fifth, where it was 8 in
  every run. In the sample mode it is the smallest divisor of `beam.n_particle` at or above that, 16
  for the fifth harmonic at 4096 macroparticles, and with an unaveraged element it was 8 at least until the
  entry above. The
  header states the size, whether it was derived or set, and the highest harmonic a field may be
  carried at. On evenly spaced phases harmonic M - h of a beamlet of M is not distinguished from
  harmonic h, so the bunching of the fundamental appears at harmonic M - 1 of each beamlet,
  multiplied by M - 1 ([](shot-noise.md#shot-size)). Fixed: a beamlet too small for a carried
  harmonic was accepted. `harmonics = [1, 3, 5]` at the former default of 8 gave the fifth harmonic
  1.93 +- 0.31 times its power in the exponential regime of FLASH1 and 1.43 +- 0.10 times its pulse
  energy at the exit, against a beamlet of 16. A beamlet of 4 gave the third harmonic 21 times its
  power on FLASH1 and 4.3 times on LCLS, and 309 times in the seeded example `harmonics`. A beamlet
  of exactly twice the harmonic gave 1.10 to 1.62 times. A generated load whose beamlet size is not
  above twice the highest carried harmonic is now refused with the size that is accepted. At the
  fundamental the result follows the number of beamlets in a slice and not their size: beamlets of
  2, 4 and 8 give the same gain length and the same exit pulse energy at equal beamlets, so a run
  that carries the fundamental alone has twice the beamlets at the same `beam.n_particle`, or the
  same beamlets at half of it, which is 1.4 times shorter in run time on FLASH1 and LCLS at 4096
  macroparticles a slice and 1.09 on the example `sase`. The checks that hold recorded levels set
  `beamlet_size = 8`, and their levels are unchanged. The examples that carry the fundamental alone
  now load beamlets of 4, and each is a different shot at its seed: the FLASH1 example's exit pulse
  energy is 39.2 uJ where it was 53.0, and over 32 seeds it is 48.9 +- 0.9 uJ with beamlets of 4 and
  50.2 +- 0.8 uJ with beamlets of 8, a per-shot spread of 10%. The LCLS example's is 264 uJ as
  before. The averaged twins of `unaveraged` and `mixed_line` and the three inputs of
  `coherent_source` set `beamlet_size = 8`, since each is compared with a run on beamlets of 8, and
  the fitted rates in the README of `spontaneous` are refitted, 100.4% of the analytic rate with
  damping alone and 99.7% with both switches. `check_shot_noise.py` holds the derived size,
  the noise power at each carried harmonic and the refusal. Added: `docs/shot-noise.md` has
  diagrams of the quiet beamlet beside macroparticles at independent phases, of the beamlets of a
  slice of one wavelength and of three, and of the weight load on a beamlet of 40 electrons and of
  2, and a section on the number of macroparticles in a beamlet with the measurements.
- 2026-11-12 Fixed: `.github/workflows/lucifer-docs.yml` installs Node 22, where it installed Node 20.
  The workflow installs the current mystmd from npm, and mystmd 1.13.0, released 2026-11-12, requires
  Node 22 or later and stops before the build under Node 20, so the site was neither built nor
  deployed.
- 2026-11-11 Changed: `docs/shot-noise.md` is rewritten in the register of a physics text, and it
  leads with the quiet start. A new section derives the noise of macroparticles at random phases,
  which is the shot-noise power multiplied by the number of electrons per macroparticle, and the
  page's first figure and its table of bands show a fourth load, `quiet_start = false` with
  `shot_noise = false`: on the page's Gaussian bunch its spectrum is 4.3 to 4.4 times the shot noise
  above a third of the resonant wavenumber, where the closed form gives 4.42, its peak slice has
  about 6 times its shot noise, and a slice four rms bunch lengths from the peak has 0.002 of it.
  `tests/scripts/shot_noise_spectrum.py` runs one process a seed and takes 3.4 minutes on 16 cores
  where it took 20, and the three loads it recorded before are the same numbers. Fixed: the header
  of a run with `quiet_start = false` and `shot_noise = false` stated that the quiet start leaves no
  bunching below harmonic `beamlet_size`. It now states that the load has the noise of its
  macroparticles at random phases. Fixed: under the weight load one `ran_seed` gave different shots
  in the debug and the release build. `fel_ran_binomial` chose between its two algorithms by
  comparing the expected count with ten and the probability with one half, and in a load those are
  often ratios of whole numbers, ten electrons left for each macroparticle left or one of two equal
  weights left, which round to either side. On a Gaussian bunch of 85 slices the two builds drew
  different counts in 29 slices at one seed of four. The comparisons are now made with a margin, a
  kept particle of a whole number of electrons to rounding is counted as that number, and the two
  builds assign the same electrons to every macroparticle at eight seeds. A run under the weight
  load, the default, is a different shot at the same seed than before, and the examples are rerun.
  The spectrum record and the page's table of four loads at six seeds are remeasured with the
  corrected draw: the weight load is 0.988 to 1.006 of the shot noise in the six bands, and the sase
  example and FLASH1 start 1.08 +- 0.08 and 0.990 +- 0.019 times as high as under the first-order
  kick.
- 2026-11-11 Changed: `beam.shot_noise_method = "bessel"` is removed. The key is `"weight"`, the
  default, or `"first_order"`, and an input file that set `"bessel"` is refused with the two values
  in the message. It sets `"weight"` for the shot noise at every electron count, or `"first_order"`
  for Fawley's and Genesis4's kick. Under the two values that stay every load is the same bits as
  before, and no recorded level moves. `"bessel"` sized the kick at each harmonic as the z at which
  J1(z) is the bunching the draw asks for, and held a draw that asked for more than J1's maximum,
  0.5819 at z = 1.8412, at that kick. With one harmonic kicked its level was 1 - exp(-0.3386 N) for
  a beamlet of N electrons. With the three kicks of the default beamlet it was 1 - 4/(9N), 1 +
  0.99/N and 1 + 0.00/N at harmonics 1 to 3 to first order in 1/N: 0.991 at 48.8 electrons a
  beamlet, 0.91 at 10 and 0.22 at one, where the first-order kick has 0.951, 0.79 and 0.16. The
  share of the draws held was exp(-0.3386 N): 0.2% at 18 electrons a beamlet, 3.4% at 10 and 71% at
  one. A Monte Carlo of 4e8 beamlets at each of six electron counts agreed with its closed form
  within two standard errors of 5e-5. A kick that gave a beamlet the three bunchings asked for at
  once was looked for by Newton's method and exists for every one of 2000 beamlets at 150 electrons
  a beamlet, for 90% at 50, for 42% at 18 and for 16% at 10, so it was not taken. The method is
  removed because it is a kick. On a Gaussian bunch of 384 slices of three wavelengths, 50 electrons
  a beamlet at its peak, at 12 seeds, it loaded 1.06 times what `"first_order"` loads up to the
  third harmonic and shared the rest with it: 1e-4 of a slice's shot noise at five rms lengths from
  the peak, 0.004 of the shot noise below 0.3 of the resonant wavenumber and 5 times it at the
  eighth harmonic. The weight load is the shot noise in each of those places. `docs/shot-noise.md`
  is put in the order of use, the default first, and opens with the two measurements as figures: the
  noise power of every slice of that bunch against its place, and the bunching spectrum of the bunch
  from zero to 8.6 resonant wavenumbers, at 48 seeds under each method and with no noise.
  `tests/scripts/shot_noise_spectrum.py` runs the loads on demand and writes the record
  `docs/generated/shot-noise/spectrum.json`, which it refuses to write when the weight load's
  spectrum is more than 0.05 from the shot noise in one of six bands. The record has the weight load
  at 0.985 to 1.007 in the six, and the first-order kick at 0.0037 below 0.3 resonant wavenumbers,
  0.87 about the fundamental and 4.3 above the eighth harmonic. `report_shot_noise.py` writes the
  page's table of the bands from the record and `shot_noise_figures.py` draws its figures from it.
  With no noise the spectrum is under 1e-14 between the multiples of a third of the resonant
  wavenumber. Beside each multiple it has a pair of narrow lines, 1.2 times the shot noise at the
  first and falling as the inverse square of the multiple, which are the steps of the current from
  one slice of three wavelengths to the next. `tests/scripts/shot_noise_monte_carlo.py` loses its
  `--joint` and `--weight` options: it draws the weight load's counts, and with `--kick` the first-
  order kick.
- 2026-11-11 Fixed: a slice of several wavelengths was loaded with all its particles in one of its
  periods. A slice is `window.n_wavelength` wavelengths long and holds the charge of all of them,
  and the generator, the resampler and the keep mode each stood its particles in the first: with
  slices of three wavelengths a dump held its charge in one third of every slice. The averaged step
  reads a phase modulo 2 pi and its results were not affected, and neither were the unaveraged
  step's. A dump tracked on by another code had the gaps, and its bunching spectrum had lines at
  every multiple of the resonant wavenumber over `n_wavelength`, up to 1e4 times the shot noise.
  The macroparticles of a slice now stand on one even grid over the whole slice (`fel_slice_fill`,
  [](#sec-quiet)), with uniform weights, and a beamlet is the grid points whose phases
  within a period differ by a whole number of 2 pi over `beamlet_size`, so the quiet start holds at
  every harmonic. The keep mode stands a particle at its own phase in its slice. With no noise the
  bunching of a slice at those wavenumbers is 2e-16 where it was 0.83. A slice of one wavelength
  is the same bits as before. A run with longer slices is the same shot where nothing reads a
  particle's place in its slice: over six seeds the start-up power and the exit pulse energy of the
  sase example are the same to 4e-10, and those of FLASH1 and LCLS to 6e-4, where a
  macroparticle's phase within a period moves by up to one step of the grid, in the same run time.
  Migration, a Bmad wake and the resampler do read it, and a run with one of them is a different
  shot: `examples/migration` exits at 3.35 nJ where it exited at 2.79 nJ, `examples/frames` at
  1.80 pJ from 3.83 pJ, `examples/bmad_wake` at 2.689 nJ from 2.667 nJ, and the import example's
  file load at 16.3 pJ from 15.9 pJ. Four checks of `check_seam_wake.py` and one of
  `check_beam_format.py` had held only because neighboring slices did not touch, and are restated
  ([](validation.md)). The FP32 lockstep twin holds a particle's place as a single-precision
  offset from its slice's mean, and its residual guard falls with the slice length: 1.65e3 ulps
  on FLASH1, 12 wavelengths a slice, from 3.31e3, and 253 on LCLS, 68 wavelengths, from 1.13e3,
  against its floor of 32. Every example with slices of several wavelengths is rerun.
- 2026-11-11 Changed: the shot noise is imposed through the weights by default, and
  `beam.shot_noise_method` replaces `beam.shot_noise_kick` ([](shot-noise.md#shot-weight)). Under
  `"weight"` the loader moves no phase. Every macroparticle of a beamlet comes to stand for a whole
  number of electrons, one multinomial draw of the bunch's electrons over its macroparticles
  (`fel_weight_noise`, `fel_ran_binomial`). The noise power is then the shot noise as an equality,
  at every harmonic below `beamlet_size` and at any number of electrons, where the kick from J1
  loads 0.91 of it at 10 electrons a beamlet and 0.22 at one and reaches harmonics 1 to 3. The
  loaded charge is the bunch's exactly, and a slice's charge varies about its mean as the real
  beam's does, by 0.7% for a slice of 18740 electrons. A beamlet that draws no electron is not
  loaded, so a slice of few electrons loads few beamlets with no rule, and
  `beam.beamlet_min_electrons` is read by the kicks alone. In the keep mode every particle keeps its
  own charge. `"bessel"` and `"first_order"` are the two kicks, the same bits as before, and an
  input file that set `beam.shot_noise_kick` sets `beam.shot_noise_method` to the same value. A run
  with shot noise that names no method is a different shot at the same `ran_seed`. Over six seeds
  the import example's kept bunch, 3.76 electrons a particle, starts 1.62 +- 0.16 times higher
  than under the kick from J1, where the levels give 1.61. The sase example, FLASH1 and LCLS start
  and exit within the spread of six shots of where they did, in the same run time. The weight load
  needs the quiet start, and a load without it is refused with `"bessel"` in the message. A
  harmonic field may now start from noise up to harmonic `beamlet_size - 1`. Every example with
  shot noise is rerun.
- 2026-11-11 Changed: the shot-noise kick is sized from the bunching it gives, and the new key
  `beam.shot_noise_kick` selects it. A kick of size z gives a
  beamlet the bunching J1(z). The loader sized it as z/2, the first-order form of Fawley's
  algorithm, so a beamlet of N electrons started with less than its shot noise: low by about
  2.4/N at the fundamental, 0.95 of it at 50 electrons a beamlet and 0.16 at one. With
  `"bessel"`, the default, the kick is the z at which J1(z) is the bunching the draw asks for
  (`fel_bessel_kick`). The fundamental is then low by about 0.44/N: 0.99 at 50 electrons a
  beamlet, 0.91 at 10 and 0.22 at one. What is left comes from the kicks at the other harmonics
  and from the largest bunching a kick gives, 0.582: a draw that asks for more is held there, and
  the load's report counts such draws. `"first_order"` gives the kick as before, the same bits,
  and the checks that compare a load with Genesis4 or hold a level recorded before set it. The
  random numbers are the same under both, so a `ran_seed` is the same shot with larger kicks.
  A run with shot noise that does not set the key starts higher than before by the ratio of the
  two levels, which the header and the load's report state. Over six seeds the start-up power of
  the sase example is higher by 1.0266 +- 0.0012 where the levels give 1.0274, that of FLASH1 by
  1.00037 and that of LCLS by 1.0016. FLASH1 and LCLS saturate and their exit pulse energy moves
  by 2e-5 and 1e-4 of itself. Every example with shot noise is rerun: the sase example exits at
  857.5 pJ where it exited at 845.4 pJ, and the import example's kept bunch, 3.8 electrons a
  beamlet, loads 0.62 of its shot noise where it loaded 0.55 and exits at 8.63 pJ where it exited
  at 7.77 pJ. Under the kick from J1 a beamlet under one electron is no longer kicked as one
  electron, and the warning for such beamlets states that kick's level. `check_shot_noise.py`
  holds the load to both closed forms and holds the difference of the two kicks on the same draws
  to the difference of the forms, 0.0140 against 0.0139 +- 0.0008 at 146 electrons a beamlet.
- 2026-11-10 Changed: under `shot_noise` the sample mode loads a slice of little charge with fewer
  beamlets, so that no beamlet stands for less than `beam.beamlet_min_electrons` electrons, 1 by
  default ([](shot-noise.md#shot-fewer)). A slice of N electrons has `min(n_particle/beamlet_size,
  max(1, floor(N/beamlet_min_electrons)))` beamlets and keeps its charge. A slice with no
  charge has no particles in the sample mode, with the noise or without it, where it had
  `beam.n_particle` of zero weight. Before, every slice had
  `beam.n_particle` macroparticles, and a beamlet under one electron was kicked as one electron:
  a slice of 6 electrons over 128 beamlets started with 0.008 of its shot-noise power, and now
  starts with 0.161. Both FLASH1 inputs warned on every run that about a sixth of their beamlet
  draws held under one electron. FLASH1 now loads 146 of its 351 slices with fewer beamlets, tracks
  880832 macroparticles where it tracked 1437696, and prints no warning. Its exit pulse energy
  over six seeds is 49.9 +- 1.9 uJ against 48.2 +- 2.7 uJ before. A run with such a slice is a
  different shot at the same `ran_seed`, since the random numbers after that slice differ, and a
  load with none is the same bits as before. `beam.beamlet_min_electrons = 0` gives every slice
  `beam.n_particle` macroparticles again, which the checks that compare a load with Genesis4 set.
  The keep mode is unchanged. The load's report states the noise power loaded over the shot-noise
  power of the window, the slices with fewer beamlets and the slices of less than one electron.
  The warning `<count> beamlet draws had fewer than one real electron` is replaced by one that
  states the slices that hold one electron or more and have a group under one, their share of
  the charge and the noise power loaded in them. The footer no longer lists a slice as thin for
  its beamlet count when it holds fewer than 128 electrons. The FP32 check's residual guard is
  read on the slices of 256 particles or more, since a slice of one beamlet has one sample of the
  phase increment and FLASH1 was refused under `run.fp32_check = "lockstep"` at 13.5 ulps.

- 2026-11-03 Added: a research prototype of a spectral field propagator, `field.propagator =
  "spectral"`, outside the keystone and recorded on `docs/spectral-field.md`. `fel_spectral_mod`
  transforms a member's whole window in (x, y, tau), diffracts each mode at its own wavenumber
  `k0 + kappa` in place of the one `k0` of the slice propagator, and carries the slippage as a
  continuous phase ramp or, under `field.spectral_slippage = "slices"`, as the whole-slice
  rotation of before. The push and the deposit are untouched, and a step runs in the slice
  propagator's order: the kernel, the deposit, then the slippage on both. Three forms meet light
  the ramp moves to the window's head, `field.spectral_boundary`: the headroom alone, with the
  run refused above `field.spectral_head_tolerance`; a cos^2 sponge over
  `field.spectral_sponge_slices`; and zero padding along tau sized from the schedule's largest
  shift, the removed energy joining the escaped energy under both. The unaveraged mode, the
  device, the FP32 check and the coherent source are refused with the key, and every run of the
  keystone takes the default. `tests/scripts/spectral_field.py` makes the four measurements the
  page records. A chirped Gaussian in vacuum against the exact paraxial solution: the slice
  propagator errs at 0.77 of the relative bandwidth and the spectral one at 1e-9. The steady-state
  tier: the two agree to 5e-15. The SASE tier with the source filter off, as the tiers run: the
  spectral propagator differs from the slice run by 13 percent of the exit power, which a
  kernel at `k0` reduces to 7e-10 and the source filter to 1.6e-3, so the difference is the group
  delay of the wide-angle shot-noise light the filter removes, and the tier is not reproduced
  within its tolerance of 1e-3 as it is configured. The boundary forms and the cost are on the
  page. No recorded digit moved.
- 2026-11-09 Changed: the `spectral` and `spontaneous` sections of the validation suite run on
  inputs sized for what each check measures ([](validation.md#val-spectral),
  [](validation.md#val-spontaneous-emission-the-two)). The spectral section's three SASE runs stop
  at the second undulator, `run.track_end = "UND##2"`, since the tier's window of 32 slices holds
  the start-up light alone and the propagators' level at the undulators' ends sits between 5.8e-3
  and 9.6e-3 along the whole line: the three runs took 41 s on the debug build against 434. The
  SASE comparison's bound is 1.5e-2 at the measured 5.8e-3, where it was 2e-2 at 8.7e-3, and the
  coarse field's level is 8.3e-2 against the sweep's bound as before. Three rows join the levels
  page: the coarse field against the slice run, 7.9e-2, above the SASE comparison's bound, which
  shows the comparison sees a coarser field, and the field at two slices a plane, 4.3e-2 and 0.52
  of the level at four, which shows the coarse check's level follows the sampling, since no coarser
  sampling than the derived one is accepted on this window. The spontaneous section's thread pair
  runs at a grid of 128 in place of the reference 256, the identity being of the draws' order
  under threads and no grid quantity, and the ledger is read from a run at the reference grid with
  the same switches, so every spontaneous level keeps its digits. In one round on the Linux
  runner the debug build's section block took 887 s against the baseline's 2128 and the release
  build's 879 and 957 s against 1135, so the pull request took 25.3 minutes against 28.4, and
  the spontaneous section is then the longest at 358 to 450 s.
- 2026-11-08 Added: the FP32 check's CPU twin runs under the spectral propagator in both modes,
  `run.fp32_check = "lockstep"` with `field.propagator = "spectral"` and no device. The twin's record
  spans the window and the pad, rounded from the FP64 record before the step, and takes the kernel
  pass along tau in single precision in the FP64 pass's order, through FFTW's single-precision
  interface, then each slice's deposit and add, with its rows read after the FP64 kernel pass and
  deposit and before the slip (`fel_fp32_spectral_pass`, `fel_spectral_twin_close`). The unaveraged
  twin takes the kernel's remainder the same way after its substeps, and on a segment's last record
  step the half substep the exit handoff carries the FP64 record back by, and its field row is read
  after the FP64 remainder pass and before the slip (`unavg_twin_correct`). Setup had refused the
  check without the device under the propagator. It now refuses freerun there, since the twin keeps
  no slip and a one-slice window carries no pad and no ramp, and a field coarser than the slices
  with the CPU twin, whose rows are read slice by slice. `check_fp32.py` records the twin under the
  propagator on the steady state, where a window of one slice gives the slice propagator's levels
  to the digit, and on the eight-slice window, where the field row reads 5.1e-6 against 5.3e-6 and
  theta 9.7e-6 against 9.3e-6, with the read-only proof, the mutation and the thread identity.
  `check_unaveraged.py` records it on the sandwich window: transverse 9.3e-7, momentum 5.9e-6,
  energy 1.9e-5, phase 3.6e-6, phasor 6.7e-8, field 7.7e-6, and the ledger row 8.3e-2, the window's
  own, since a slice there turns over almost nothing. `check_device.py`'s spectral and
  unaveraged-spectral lockstep ceilings are three times those levels, the rule its other ceilings
  follow, where they were the slice path's: pz 6.5e-7, theta 2.9e-5, phasor 3.8e-7, source and
  field 3.8e-5 on the averaged rows, and x and y 2.8e-6, px and py 1.8e-5, pz 5.7e-5, theta 1.1e-5,
  phasor 2.1e-7, source 2.5e-1 and field 2.4e-5 on the unaveraged ones, and every device level sits
  inside. The refusal row of its section 14 goes.
- 2026-11-08 Fixed: the saturation demo runs again. `examples/saturation_demo/run.sh` handed the
  tracker Genesis4's own dumps, `AramisSat-initial.par.h5` and `.fld.h5`, which the tracker has
  refused since it began reading openPMD alone, with `BEAM FILE IS NOT openPMD` and the converter
  named. The runner converts the two dumps once, untimed, through `convert_genesis.py`, and the two
  input files state `lambda0` and `window.n_wavelength`, which a converted dump does not carry and
  the tracker's second refusal asked for. No check had run the demo, since the examples job checks
  its locations alone. Rerun at grid 256 against Genesis4 4.6.16, Genesis4 reaches 3.484 GW, the
  averaged mode 3.485 GW, a relative 3.3e-4 where the README said 4.9e-4, and the unaveraged mode
  6.35 GW, +0.600 in ln where it said +0.615, in 22, 34 and 1064 s at 12 cores each. The README's
  digits and the report's prose are that run's, its energy budget the ledger's, 6.9e-8 J given and
  closing to 1.8e-12 of it, and the claim that the averaged mode ran a quarter faster than Genesis4
  is gone from the README and from `docs/validation.md`: on this machine and toolchain Genesis4
  took 22 s and the averaged mode 34 s at equal cores.

- 2026-11-08 Changed: the reference is the Genesis4 4.6.16 release, and every input that held an odd
  transverse grid for the reference's sake runs a power of two. 4.6.16 carries one change over
  4.6.15, `FieldSolverFFT` propagating the transverse field on the wavenumbers the transform
  carries at either grid parity, the correction this code's kernel took on 2026-09-09 and this
  project offered upstream. Against 4.6.16 on the unchanged inputs every digit recorded on an odd
  grid is reproduced, and the three rows that moved are the comparisons that already ran even
  grids: the device's rows against its Genesis reference at grid 64, P1 6.3096e-05 -> 1.4734e-05
  and P3 2.1616e-05 -> 2.3199e-05, and the two startup cross-checks at 256 by under 4e-4 in ln
  ratio. The five reference input files under `tests/genesis4/` then moved from `ngrid` 255 to 256,
  `check_harmonics.py` from 255 to 256 and its own runs from 63 and 151 to 64 and 128,
  `check_phasing.py` from 151 and 63 to 128 and 64. The
  tiers' levels at 255 and at 256 on the debug build: tier1 1.825899e-06 -> 1.568854e-06,
  tier1_unavg 6.984497e-02 -> 6.102423e-02, tier2_genesis 1.771890e-05 -> 1.365597e-05, tier2_bmad
  5.001254e-02 -> 4.846885e-02, td1 8.362073e-07 -> 8.357080e-07, td2_genesis 2.376734e-06 ->
  2.293948e-06, td2_bmad 3.442186e-02 -> 4.002424e-02, tdsase 2.349627e-06 -> 2.365384e-06, tdsc
  2.868371e-04 -> 2.373113e-04, tdwk 8.917019e-07 -> 8.949320e-07, weight_split 3.532394e-13 ->
  3.606216e-13. The production build differs where it did before, tier1_unavg 6.102604e-02,
  tier2_genesis 1.365595e-05 and weight_split 3.577366e-13. Every tolerance is unchanged and every
  level stays in its own order, td2_bmad at the 3.9e-2 the kernel's correction gave at 256 before
  the reference carried it. The harmonic tier reads P1 1.192e-07 and P3 2.179e-04 at 256 where 255
  gave 5.3211e-08 and 1.2745e-04, and the phasing curve against Genesis4's shifter 2.359e-08 and
  its exit power 1.263e-08 at 128 where 151 gave 1.8788e-08 and 9.2672e-09, against bounds of
  1e-6, 1e-3, 1e-6 and 1e-6. The CPU's level against the device's Genesis reference reads 8.4e-7
  again, where it read 6.4e-5 between the kernel's correction and the reference's. Two odd grids
  remain, both this code's own: `lucifer_smoke_test` with its input-file twin at 63, the odd-grid
  path itself, and the unaveraged coupling probes at 129, whose parity is the bilinear gather's.
  The source-filter, spectral and harmonic sections run inputs derived from the reference inputs,
  and their rows moved within their bounds with them, the filter-on level 2.1770e-06 -> 2.1294e-06
  and the SASE tier's spectral comparison 5.8449e-03 -> 5.8944e-03 among them. The validation
  suite refuses any reference but 4.6.16, as it refused any but 4.6.15.

- 2026-11-08 Changed: on a pull request the Linux CI job's debug build runs the refusals and the
  eleven tiers and leaves the 24 check sections to the push to `main`, the weekly schedule and a
  dispatch, so a pull request waits on the release job alone ([](validation.md#val-linux-ci)).
  In one round on the runner the debug job took 7.0 and 8.4 minutes in the pull request's form
  and 46.2 with every section, and the release job 28.5 to 30.4, so the pull request took 30.2
  minutes against the 46.2 a full debug job took beside it.
  `tests/run_fel_validation.sh --no-sections` runs the reference set, the refusals, the tiers,
  thread independence and the tier comparison, states in its header that no section runs, and
  records every section as a skip with the reason `not run: --no-sections`, which
  `report_validation.py` refuses. The release job runs every section on every event, the debug
  job runs every section at every merge, and the keystone never passes the option. A read past
  the end of an array that only the debug build's bounds checks catch, reached only through a
  check section and shown only on Linux, now fails the run after the merge and not the pull
  request. The debug job keeps its name, which the branch protection on `main` requires, and the
  suite's step and the step summary state the form. The dispatch input `no_sections` runs the
  pull request's form.
- 2026-11-06 Changed: the Linux CI job's validation suite takes about 0.6 of its time on both
  builds, with every check section still run on both builds
  ([](validation.md#val-linux-ci)). The Genesis4 reference set, which a runner generated cold on
  every run in 300 to 380 s, is restored from the repository's cache under the key the suite
  computes, `tests/run_fel_validation.sh --reference-key`, and saved after a run that had to
  generate it. And the suite allocates eight cores on a machine with fewer, so the runner's four
  cores run two check sections at once with four threads each where they ran one: two at once
  took 0.71 of the debug suite and 0.68 of the release suite against one at a time on the runner,
  and four at once did no better. `--section-workers` sets the sections at once, the workflow's
  dispatch inputs set it and the allocation for a measurement, and the suite's header states the
  allocation and the machine's own count where they differ. A machine of eight cores or more and
  the keystone are unchanged.
- 2026-11-06 Added: the unaveraged mode runs on the device under the spectral propagator,
  `run.device = "metal"` with `fel_method = unaveraged` and `field.propagator = "spectral"`
  ([](spectral-field.md#spectral-unaveraged), [](validation.md#val-device-unaveraged)). The device's
  record step keeps the form the CPU takes: the substeps diffract each slice at k0 on the window's
  planes, and after the last substep the kernel's remainder at k0 + kappa and the slippage ramp run
  once over the window and its pad on the resident record, as a transverse transform pair about
  the transform along tau with the remainder's factors (`luc_dev_unavg_remainder`) and the slip
  passes the averaged step takes. The energy ledger's pad and sponge columns come from a reduction
  of |E|^2 over every resident plane before and after the two passes (`field_energy`), summed on
  the host in FP64 in index order. With the FP32 check on, the device is the twin and its rows are
  read after the substeps, as the mode's twin reads them. On the sandwich probe the exit power
  agrees with the CPU's run to 1.9e-5, the pulse file holds the same 147 planes, the ledger closes
  at 3.7e-4 of the turnover, the FP32 transform pairs' own level, and the twin's rows sit at the
  probe's own levels under either propagator. The `device` section of the validation suite holds
  it with recorded levels on both builds. The run-time estimate counts an unaveraged segment's
  two passes along tau once a record step and not once a substep, which it had counted since the
  mode ran under the propagator on the CPU. `tests/perf/unavg_spectral_table.sh` measures the
  probe under both propagators on both sides. No recorded digit moved.
- 2026-11-05 Changed: the Metal backend's Fourier transform along tau under the spectral propagator
  (`tau_pass` in `src/device/lucifer_metal.mm`) is rewritten, and the device's spectral step takes
  less than half the GPU time it did, 0.100 s against 0.219 s on the 24-slice SASE window and 0.367
  s against 0.859 s on the 96-slice one ([](performance.md#perf-device-tau)). Each step of the
  spectral propagator transforms the field along tau at every transverse grid point, multiplies each
  mode by the paraxial kernel at k0 + kappa or by the phase ramp that carries the slippage, and
  transforms back. The device evaluates that transform as a mixed-radix Stockham FFT in threadgroup
  memory, the on-chip memory the threads of one threadgroup share. The earlier version computed each
  term's array indices with integer division at run time, evaluated a radix-R stage as R separate
  R-term sums, 16 complex multiplications per four outputs for radix 4, and filled the threadgroup
  memory with two buffers. The new version compiles the sequence of stages into the kernel when the
  run starts, so the indices are constants. It evaluates radices 2, 3, 4, 5 and 7 as butterflies,
  three complex multiplications and eight additions per four outputs for radix 4, and keeps the
  direct sum for larger primes, so any length still transforms. It runs the stages in place in one
  buffer of at most half the threadgroup memory, which measured fastest. The transform takes 4.7,
  7.3 and 10.9 times less GPU time on windows of 24, 96 and 1280 slices at one field plane a slice.
  The device's spectral step now takes 1.9 and 1.4 times the GPU time of its slice-propagator step
  on the two SASE windows, against 3.4 and 3.0 before, where the CPU's ratio is 2.2 on both. The
  header's run-time estimate uses the new GPU rate for the transform, `fel_cost_tau_device$` =
  1.5e-11 s per grid point, per log2 of the length and per pass, from 6.3e-11 s.
  `tests/perf/tau_pass_table.sh` measures the transform's GPU time pass by pass with
  `run.device_timing = true`, and the header's `Device` line states how many transverse grid points
  one threadgroup transforms together. The `device` section of the validation suite holds the
  device's spectral runs to the CPU's within its tolerances as before. Six of its recorded levels
  changed in their last digits, because the single-precision sums are accumulated in a different
  order: the time-dependent lockstep field row from 6.3121e-6 to 6.3133e-6, the window power from
  2.1858e-5 to 2.1853e-5, the difference between the device's and the CPU's escaped-field ledgers
  and escaped energies from 3.97e-7 to 4.07e-7, and the coarse field's window power and exit power
  per slice from 5.50e-5 and 9.38e-5 to 5.40e-5 and 9.19e-5. No other recorded digit moved.
- 2026-11-05 Added: the unaveraged mode runs under the spectral propagator, `fel_method = unaveraged`
  with `field.propagator = "spectral"` ([](spectral-field.md#spectral-unaveraged)). The record step's
  substeps diffract each slice at k0 as they do, and after them the kernel's remainder at k0 + kappa
  and the ramp run once over the window and its pad (`fel_spectral_correct`, `fel_spectral_slip`),
  where the walk rotated the record. On the sandwich probe over 200 slices from shot noise the mode's
  two runs differ by 5.4e-2 of the peak field and 0.2 percent of the exit power, the level the
  all-averaged twin's own two runs sit at, 4.5e-2 and 0.02 percent. A second form, the kernel and
  the ramp at every substep, was measured on the same probe and not taken: 1.3e-1 of the peak field
  from the slice propagator's run and 3.5 times the walk. The ledger under the ramp counts the pad's
  planes in its field column and the sponge's removal in its escaped column, since light between
  the window's head and its next crossing sits in neither, and closes at 5e-10 on the probe. The
  `unaveraged` section of the validation suite runs the sandwich under the propagator: the ledger,
  the exit power against the slice propagator's run, and the refusals of the device and of a field
  coarser than the slice with the mode. `spectral_field.py unavg` measures the probe into the record.
  No recorded digit moved.
- 2026-11-05 Fixed: a stated `field.n_wavelength` equal to the window's slice runs on every line
  under the spectral propagator, as the key left unset does. The cliff at a quarter of the
  cooperation length had refused any stated value above it, so on a line whose slice is itself
  above the cliff, the `flash1` example at 0.30 and `lcls` at 0.50, the slice was refused when
  stated and derived when left unset. The cliff now refuses a field coarser than the slice
  alone, and a stated slice above it runs with a `Field sampling` line that says where the
  slice sits. The `spectral` section of the validation suite checks it on the SASE tier set up
  with its slice raised to 192 wavelengths, 0.31 of the cooperation length: the stated slice
  runs, the unset key derives the same value, and twice the slice is refused.
  `tests/scripts/spectral_field.py` runs each line's first row of the sweep on the tracker
  itself, and the record's first rows on `flash1` and `lcls`, measured on the tracker built
  with the cliff raised, stand as measured. No recorded digit moved.
- 2026-11-04 Added: the spectral propagator runs on the device, `run.device = "metal"` with
  `field.propagator = "spectral"` ([](spectral-field.md), [](validation.md#val-device-spectral)). The
  step's command buffer carries the pass along tau over the window and its pad with the kernel at
  k0 + kappa, a mixed-radix transform of any length in threadgroup memory whose twiddles are read
  from one table, and the slippage follows as slip passes of the ramp, the plane at the pad's first
  slot read by the direct sum at each crossing and downloaded for the bank, so the pulse file is
  written under the device. The field coarser than the slices rides too, the push gathering and the
  deposit scattering on the two planes about a slice by `fel_field_sample`'s weights, and so do
  harmonic members and two polarization planes at one plane a slice. A resident record larger than
  the device's working set, or a window and pad longer along tau than the threadgroup memory
  transforms, is refused with both numbers before any upload, and the header's `Device` line states
  the resident bytes beside the bank's. The device section of the validation suite judges it as it
  judges the slice propagator, with the lockstep rows read before either record slips, at the slice
  path's own levels, the bank's ledger closing at the CPU's level and the coarse field against the
  CPU's coarse run. The FP32 check without the device stays refused under the propagator, and the
  device table of `docs/performance.md` gains the spectral rows. No recorded digit moved.
- 2026-11-04 Changed: `.github/workflows/lucifer-linux.yml` removes the runner image's toolsets the job
  never uses before it builds, and prints the disk before and after the validations with the work
  directories' sizes. The validation suite leaves about 13 GB in its work directory on either build,
  12 GB of it in the check sections, and on 2026-11-04 the release job's runner filled during the
  sections after five runs had fit.
- 2026-11-04 Changed: `docs/spectral-field.md` is written from one record. `tests/scripts/spectral_field.py all`
  runs the seven measurements, the sweep and the two FEL cases included, and writes every number and curve
  into `docs/generated/spectral/measured.json` as each finishes, with the tracker's version, the toolchain,
  the machine, the day and the thread counts. `tests/scripts/report_spectral.py` writes the page's tables
  and figure captions into `docs/generated/spectral-measured.md`, which the page includes between markers,
  and draws the figures and three diagrams, the window with its pad and the bank, the rotation against the
  ramp, and the field's planes over the beam's slices, into `docs/generated/spectral/` through
  `lucifer.plot.save`. The keystone runs the report from the committed record and diffs the Markdown, so a
  moved curve fails it through its caption, and the figures stay out of the diff as the example figures do.
  The page is rewritten in a reader's order: when to select the propagator, the keys, how it works around
  the diagrams, what it is measured to do, what it costs, what it does not cover and what is next. Every
  spectral run of the script now states `field.n_wavelength` at the window's slice, where the key left unset
  had measured the derived coarse field. The sweep's rows above the cliff run on a second tracker given as
  `--exe-open`. `fel_cost_mod` counts what the spectral propagator runs, `fel_cost_passes`: the pad's planes
  in the transverse transform pair and the passes along tau, two a step and the interludes' own, and
  `fel_cost_tau$` is refit from the cost rows by that count, 6.72e-10 s per point per log2 of the transform's
  length per pass where 1.76e-9 had carried the pad's transverse share. No recorded digit moved.
- 2026-11-04 Added: `field.n_wavelength`, the field's plane along tau in wavelengths, a whole multiple
  of `window.n_wavelength`, so under the spectral propagator the field is sampled coarser than the
  beam's slices (`docs/spectral-field.md`). A beam slice reads the two planes around it by linear
  weights, the deposit splits each slice's source between them by the same weights and divides a
  plane's sum by the slices it spans, and the source filter runs once a plane, so a step pays for
  the field at its planes and for the beam at its slices. The stats' field rows stay on the beam's
  axis, each from the plane its slice reads, and the dumps, the frames and the pulse file carry the
  field's own planes at their spacing. Unset, the key derives a tenth of the cooperation length at
  the beam's rho, printed with its origin and cut so the window keeps 8 planes, which on the SASE
  tier's beam over 1280 slices holds the exit energy to 0.5 percent of one plane a slice and cuts
  the walk from 692 to 195 s at 12 threads. A stated value above a quarter of the cooperation
  length is refused, where the sweep found the energy falling by percent. Under the slice
  propagator the key must equal the window's slice. The validation suite's `spectral` section gains
  the derived coarse field against one plane a slice on the SASE tier, 8.0e-2 of the exit peak
  against a bound of 1.5e-1, and its spectral run is held to one plane a slice. A dark field file
  at another spacing gives its grid alone and the field starts dark on its own planes. Harmonic
  fields and `run.dump_reduced` are refused with a coarse field.
- 2026-11-03 Changed: the spectral propagator, `field.propagator = "spectral"`, is a mode of the
  program, checked in the keystone, and its slippage is the phase ramp alone with the escaped-field
  bank under it (`docs/spectral-field.md`). The window is followed along tau by a pad of 4 free
  slots and a cos^2 sponge of 12, every transform runs over both, and `fel_spectral_apply` banks a
  plane from the pad's first slot each time the accumulated slippage crosses a whole slice, the
  pass split there in the transform domain, so the escaped and pulse files are what the slice
  propagator writes and the window's energy plus the escaped energy is conserved. A pass slips at
  most one slice, since a pass of several was measured to carry 2e-3 of the exit peak power round
  the periodic transform to the tail slice. The keys `field.spectral_slippage`,
  `field.spectral_boundary`, `field.spectral_sponge_slices` and `field.spectral_head_tolerance`
  are removed with the forms they selected, and an input file that sets one is refused as an
  unknown key. The validation suite gains the section `spectral`, `tests/scripts/check_spectral.py`:
  the steady-state tier under `spectral` against the slice run at 1e-12, the SASE tier with the
  source filter on under both propagators at 8.7e-3 of the exit power against a bound of 2e-2, a
  pulse through a pipe for the ramp by one slice against the rotation at 1e-9, and the bank's
  ledger, which closes to 7e-11 under the rotation and 1.2e-6 under the ramp with the tail slice
  dark. The field phase costs 2.2 times the slice propagator's at one thread and 2.4 at eight on
  the SASE tier, and the header's estimate carries the passes along tau through `fel_cost_mod`.
  The unaveraged mode, the device, the FP32 check and the coherent source stay refused with the
  key, each message naming the reason. No recorded digit of the slice propagator moved.
- 2026-11-03 Added: the two FEL cases on `docs/spectral-field.md`, `seeded` and `chirped` in
  `tests/scripts/spectral_field.py`. A chirped Gaussian seed at 1 Å, 0.53 to 5 percent relative
  bandwidth, through the first Aramis segment and the full line under both propagators with the
  source filter on, and the segment again on the bunch without its shot noise. With the seed the
  only light the two differ by 2.3e-3 to 6.5e-3 of the peak field over the segment, which is the
  whole-slice slippage's position against the beam, 2.6e-3, with the vacuum test's bandwidth
  error above it at 5 percent. With the noise on, the start-up light's difference of 8e-2 covers
  it, and through the line the two differ by 2e-2, 4e-4 in wavelength and 0.6 percent in peak
  power, with no trend in the bandwidth, while the step cut from three periods to one moves the
  spectral run by 9.5e-2 and 2.4 percent. An energy chirp of 0.25, 0.5 and 1 percent across the
  window from noise through the line: the chirp moves the exit energy by 2.9, 0.28 and 0.010 of
  the unchirped run's and the propagators agree on it to 2 percent. The comparison moves the
  slice run's field by the slippage residual its file records before it differences, since the
  segment leaves two thirds of a slice unapplied. No recorded digit moved.
- 2026-11-03 Added: an FEL element's `x_offset`, `y_offset`, `kx`, `hkick` and `vkick` are
  honored, where the offsets and the kicks were read by nothing and a nonzero `kx` was refused.
  `setup_fel_elements` reads the girder-composed offsets into the roll-off's axis, and both
  transverse maps, `fel_transverse_track` and `fel_transverse_track_bmad`, focus about it, as
  Genesis4's `TrackBeam` and Bmad's `offset_particle` do. A planar `kx` is Bmad's roll-off
  wavenumber, the field `cos(kx x) cosh(ky y)` with `ky^2 = kx^2 + ku^2`: the roll-off pair becomes
  `-kx^2` and `kx^2 + ku^2`, the Bmad maps take `track_a_wiggler`'s `k1x` and `k1y`, and the
  unaveraged mode integrates the vector potential of that field (`fel_unavg_bfield_general`,
  with its FP32 and Metal twins). A `kx` on a helical element is refused, as is a pitched element.
  The kicks are `px/p0` and `py/p0` over the element, half at each face in the averaged mode as
  `offset_particle` applies them and a uniform field in the unaveraged mode as Bmad's integrators
  apply them. The header prints the three for an element that has any. The validation suite gains
  the `element-offsets` section, `check_element_offsets.py` on `tests/bmad/offset_probe.bmad`: the
  averaged mode against `bmad_standard` at 1e-4, both modes against `runge_kutta` at 2e-2 with the
  ramp factor, the kicks against the attribute at 1e-9, the composition of all three at 5e-2, and
  the device against the CPU at 5e-5. Two things about Bmad came out of the measurement and are
  printed for the record: at release 20261023-0 `bmad_standard` applies a wiggler's kick twice,
  through `offset_particle` and again through the kick folded into its multipoles, and
  `runge_kutta`'s planar field carries no kick. Every recorded digit held.
- 2026-11-02 Fixed: three statements written before the features they describe landed said
  otherwise. The coupling section of `docs/fel-physics.md` said only the fundamental was used,
  where the field set carries each harmonic member with the Bessel coupling at the odd harmonics
  of a planar device, as its own field-set section says. The descriptions of
  `bmad.radiation_damping_on` and `bmad.radiation_fluctuations_on` said the switches act in the
  interludes, where both FEL modes honor them inside the FEL step as well, as the physics page's
  spontaneous-emission paragraph says. `docs/genesis4.md` listed one-to-one tracking and its
  sorting among what Lucifer lacks, where `load_mode = "keep"` with migration keeps every real
  particle at its own weight and moves it between slices, and listed the taper among the models it
  lacks, where a taper is a per-element attribute of the lattice. The field-error model of
  Genesis4's `&lattice` namelist stays listed as absent.
- 2026-11-02 Changed: a change is merged into `main` as one pull request, by rebase, with the
  changelog entry as its description and `added`, `changed` or `fixed` as its label, and GitHub
  generates a release's notes from the pull requests merged since the last tag, grouped by those
  labels as `.github/release.yml` says. The Linux job runs on pull requests against `main` as well
  as on pushes to it, so the second platform is checked before the merge. The keystone precedes
  the push as before, and the changelog stays the detailed record a release's notes link to.
  `docs/user-guide.md` states the practice.
- 2026-11-02 Changed: `liblucifer` is a shared library, linked against Bmad's shared
  libraries, and `cmake --install` places it. `CMakeLists.txt` honors `BUILD_SHARED_LIBS`, on by
  default, and gives the library the numeric part of the version and the major part as its
  soversion.
  `cmake/FindBmad.cmake` takes `libbmad`, `libsim_utils` and `libforest` in their shared form under
  a shared build and their archives under `-DBUILD_SHARED_LIBS=OFF`, which keeps the archive
  `liblucifer.a` with the reason it had: a shared library that folded Bmad's archives into itself
  would give a program that also loads `libbmad` two copies of Bmad's module variables. The
  install places the tracker in `bin/`, the library in `lib/`, the modules in `include/lucifer/` and
  `LuciferConfig.cmake` with its version file and the exported target `Lucifer::lucifer_lib` in
  `lib/cmake/lucifer` (`cmake/LuciferConfig.cmake.in`), where it placed the tracker alone. The
  target carries Bmad's module directory and libraries by path, OpenMP, and `-fdollar-ok`, which
  Bmad's names need. HDF5 and toml-f are the shared library's own and public only for the archive.
  The installed tracker finds the library beside its own `bin` through its rpath. A build against
  the conda-forge package, installed into a prefix and run from outside the tree, gave the
  steady-state example's recorded exit power, 801.994 MW, and a two-line program that uses
  `fel_version_mod` configured with `find_package (Lucifer)` against that prefix, linked and ran.
  Every recorded digit held on both configurations. The conda-forge recipe can now drop its two
  lines that copied the archive and the modules into the prefix, and its test for the archive.
  The Linux job lists the installed files and shows the installed tracker loading `liblucifer`
  and `libbmad`.
- 2026-10-30 Added: `docs/glossary.md`, the words the pages use for the pieces of a run, each with the
  page that defines it: the slice, the window and its head and tail, the beamlet, the grid, the plane,
  the field set and its members, the field record and its rotation seam, the slippage and the bank,
  the segment, the interlude and the seam, the step and the substep, the walk and the comb, the
  statistics record, the dump, the frame and the slab, the checkpoint and the ledger. The two words
  with two meanings, `record` and `plane`, carry both. The index's table of the two FEL methods named
  its column `tracking_method` where the attribute is `fel_method`.
- 2026-10-30 Added: the glossary opens its beam section with a figure of the window,
  `docs/figures/window.svg`: the slices in window order with the tail and the head, the bunch low in
  the window and the slippage headroom ahead of it, light slipping toward the head and leaving into
  the bank, a slab, and one slice enlarged to its wavelengths, its beamlets and its transverse grid.
  `docs/figures/window_figure.py` draws it and is run by hand, since the figure holds no data.
- 2026-10-30 Changed: a frame of a slice range costs the slices it writes. `fel_dump_frame` cut the
  field frame of a range, and every field frame inside an unaveraged segment, from a scratch copy of
  the whole window. The window was copied and every slice carried back half a substep through
  `fel_field_diffract_by` on one thread. The copy was then rotated into time order with `cshift`
  and the range cut last. On FLASH1
  at one wavelength a slice, 4212 slices at `ngrid` 128 with a frame of 12 slices at every FEL step,
  a frame cost 2.26 s. The 5185 frames of the line took 11282 s of a 13116 s walk, against a header
  estimate of 1412 s. The frame is now a copy of the slices it writes, each taken from its record
  through `fel_field_index`. So a range across the record's rotation seam comes out in order. The
  carry is a transform pair a slice, the slices in parallel. `unavg_field_to_midpoint`, the carry at
  a segment's entry and exit, runs the same parallel loop. The first segment's 826 frames take
  11.2 s where they took 1869.5 s, 0.014 s a frame. Every frame's field and beam file, the final
  dumps and the statistics file are the same bytes dataset by dataset. That holds for the 12-slice
  range, for a range of 61 slices across the seam, and for the whole window. `fel_field_diffract_by` is unchanged and forms its
  phase table for each slice. Forming it once per loop was built and measured: every form of the
  routine that took the table from its caller compiled its multiply with other roundings at -O3,
  and on a grid of 255 points the production build's `tier1_unavg` level moved from 6.984652e-02
  to 6.984636e-02. `docs/performance.md` carries the table, measured on
  `tests/perf/flash1_frames.toml`. Every recorded digit held.
- 2026-10-30 Changed: the example pages' figures and the Python page's are SVG, where they were PNG
  at 110 and 90 dpi, which read soft on a high-density display. `lucifer.plot.save(fig, path, dpi=150)`
  writes a figure in the format its suffix names, and for an SVG fixes the layout, salts the element
  ids and writes no date, so the same figure is the same bytes on every run. `python -m lucifer.plot`,
  `examples/run_examples.sh`, `tests/scripts/python_page_figures.py` and `report_tier_figures.py`
  write through it, and `compare()` no longer fixes its own layout, so a figure drawn on screen still
  follows the window. The per-slice gray lines are drawn rasterized, one image in a vector file at the
  file's dpi, since 96 slices as paths made the SASE example's SVG 4.1 MB. With them at 150 dpi it is
  694 kB, and the 17 summary figures are 7.9 MB against 5.7 MB as PNG. The command line's default
  resolution is 150 dpi, where it was 160.
- 2026-10-30 Changed: the tier figures on `docs/validation.md` are SVG, where they were PNG at
  110 dpi, which read soft on a high-density display. An SVG is 167 to 219 kB against 143 to 183 kB
  for the PNGs, and stays sharp under the reader's zoom. Each takes the class
  `col-body-outset-right`, which widens it 3rem past the text column. `col-page` had spread it under
  the site's left navigation, and `col-page-right` runs under the sticky outline at the right.
  `lucifer.plot.compare` fixes its layout once drawn, each block and axes rounded to 1e-5 of its
  parent with the layout engine then off: the constrained-layout solver's result varied in its last
  bits between processes, and matplotlib names each SVG clip rectangle by a hash of its bounds, so
  the same arrays drew a different file on every run. `report_tier_figures.py` salts the SVG ids and
  writes no date, and three runs now write the same bytes.
- 2026-10-30 Changed: `examples/migration`'s figure is the run with migration on drawn over the run
  with it off, through `python -m lucifer.plot compare`, in place of the summary figure of the one run.
  An example directory names its own figure in `figure.args`, one line of arguments to
  `python -m lucifer.plot` that `examples/run_examples.sh` runs from the directory, and draws under
  `--no-figures` too, into its scratch directory, so the plotting path it names runs on every
  examples job.
- 2026-10-30 Added: `docs/validation.md` shows each of the eleven tiers as a figure, Lucifer over
  Genesis4 with the difference beneath each curve, and `weight_split` as Lucifer over Lucifer.
  `tests/scripts/report_tier_figures.py` draws them through `lucifer.plot.compare` from a kept work
  directory of the validation suite into `docs/generated/validation/`, and writes
  `docs/generated/validation-figures.md`, each caption stating what the tier runs, the four blocks,
  the largest difference in each at two significant figures, the tier's level from the results file
  against its tolerance from `compare_fel.py`'s table, and which quantity sets the level. The
  keystone's regeneration runs it from the production pass's work directory and diffs the captions
  with the other generated pages. The figures stay out of the diff, as the example figures do. The
  tier table's names link to the figures. `compare_fel.py` carries its tolerances in one table,
  `TOLERANCE`, which its options default to.
- 2026-10-30 Added: `lucifer.compare` reads a Lucifer run and a reference run, a Genesis4 `.out.h5`
  or a second stats file, into one form, `Curves`, and takes their differences, each divided as
  `DIVISOR` says: the power elementwise by the reference's power, floored at 1e-9 of its peak, the
  bunching by the reference's peak bunching, the mean energy change by the largest change, the exit
  power across the window by its peak, and a field amplitude by the peak amplitude. A difference is
  taken only where the two runs share their record positions to 1e-9 m and their window, and nothing
  interpolates. `lucifer.plot.compare(stats, reference, fields=None)` draws the run over the
  reference with the difference beneath each curve, in four lettered blocks, with the reference thick
  and solid and the run thinner and dashed, and each difference axis carrying its power of ten in its
  label. `python -m lucifer.plot compare <stats.h5> <reference>` writes it. `docs/python.md` shows
  the call, and `python/tests/test_compare.py` runs the readers and the differences without the
  executable.
- 2026-10-30 Changed: the field reader of the check scripts, `read_field` with `is_openpmd` and
  `components`, moved from `tests/scripts/fieldio.py` into `lucifer.field`, which reads one
  polarization of an openPMD EXT_Wavefront file or a Genesis4 `.fld.h5` into per-slice complex arrays
  in V/m with the grid spacings, the wavelength and the plane's position. `fieldio.py` imports them
  and keeps `write_genesis` and `field_power`, so every check script reads as before and the package
  reads a Genesis4 field with the same conversion the checks use.
- 2026-10-29 Changed: `.github/workflows/lucifer-linux.yml` validates the release build beside the
  debug build, as one job definition over a matrix of the two, each on its own runner, with
  `fail-fast` off so neither cancels the other. Each job builds its configuration against the
  conda-forge `bmad` package with the user guide's two cmake lines, installs the tracker and runs
  `steady_state` from the prefix, runs the validation suite with its own `--build`, `--results` and
  `--work-dir`, and runs the wavefront validation on its own build's `wavefront_drift_test`. Every
  step and the summary heading name the build. The release build is the one the conda-forge package
  ships, and it was run on Linux by the recipe's `steady_state` test alone. Both jobs assert
  tolerances, never the recorded digits. The validation suite's header names the build `--build`
  declares.
- 2026-10-29 Added: `check_program.py` checks the refusal of a name outside its set for each of the
  eleven keys that take one, with the set the schema carries in the message, and fails when a key gains
  a set without a check here. The length refusal of a string is checked with 61 characters in
  `run.track_end`, where it used `field.seed_polarization = "xyz"`, which the set now refuses first.
  `check_device.py` matches the device's refusal at the key table.
- 2026-10-29 Added: `tests/scripts/check_allowed_values.py` reads each name-valued key's set from the
  key table and follows the component it fills through the copies the code makes, an assignment or an
  argument. It fails when the code compares the value against a name outside the set, in an `==`, a
  `/=` or a case of a select, and when a name in the set is compared nowhere and is not the default,
  naming the file, the line and the key. It needs no build and runs in the docs workflow and the
  examples job.
- 2026-10-29 Changed: the JSON Schema gives each key with a set of names an `enum`, `models.py` types
  its field as a `Literal` of the set, and the key tables on `docs/input-reference.md` list the set in
  their bounds column, now headed bounds or names. All three are written from the key table. A set
  that matches in any case is an enum of each name in upper, lower and title case with
  `"x-any-case": true`, since an enum cannot say any case. The schema version is 2. `lucifer.Input`
  refuses nothing it did not refuse before, and its test for a nested table, which took the
  `Literal[...]` annotation for a class name, requires a name.
- 2026-10-29 Changed: a string key that takes one of a set of names carries the set in the key table,
  `src/fel_schema_mod.f90`, and `fel_schema_set` refuses any other value as the input file is read,
  with the key, the value and the set: `IN THE INPUT FILE, [run] device = "metl" IS NOT ONE OF "",
  "off", "metal".` The eleven keys are `run.interlude_model`, `transport_model`, `source_model`,
  `fp32_check` and `device`, `beam.z_distribution` and `load_mode`, `field.seed_polarization`,
  `wake.model` and `material`, and `space_charge.model`. Each had been refused by the routine that used
  it, with a list and a message of its own, and those refusals are gone. `beam.z_distribution` and
  `wake.material` match in any case, where three spellings of each name were taken, so `Ran_gauss` now
  runs as `RAN_GAUSS`. A name is checked before its length, so `field.seed_polarization = "xyz"` is
  refused for the name. `fel_device_known` moved to `fel_setup_mod` and reads the device's set from
  the table.
- 2026-10-29 Fixed: on macOS 15 and later the Metal backend compiled its kernels with fast
  single-precision math functions. `fastMathEnabled = NO` had set safe arithmetic and precise functions
  together, and its replacement, `mathMode = MTLMathModeSafe`, sets the arithmetic alone and leaves
  `mathFloatingPointFunctions` at its fast default. The backend sets both, so the kernels run precise
  sine and cosine on every macOS, as a build against an older SDK already did. Every device row of
  `docs/generated/validation-measured.md` moved inside its tolerance and no CPU row moved. The device's
  steady-state exit power against the CPU went from 6.09e-4 to 5.99e-4. The walk is 0.3 to 2.3 percent
  longer, measured in `docs/performance.md`.
- 2026-10-29 Fixed: `docs/validation.md` named the particle-path timing program
  `tests/lucifer_advance_bench.f90`. It is `programs/lucifer_advance_bench.f90`, where it has been since
  the sources moved to the repository root.
- 2026-10-29 Fixed: the distribution route in `docs/user-guide.md` and `util/conda_compile` created
  `bmad-build` from Bmad's `.github/bmad-build-env.yaml` alone, which has no toml-f, so a build environment
  made as written stopped Lucifer's configure with `Could not find a package configuration file provided
  by "toml-f"`. Both now install `toml-f>=0.5` into the environment once after creating it.
- 2026-10-29 Fixed: `tests/environment-validate.yml` did not list nbformat, nbclient or ipykernel, which
  `tests/scripts/run_notebooks.py` imports to execute the notebooks in the examples job, so an environment
  created from the file failed that job with `No module named 'nbformat'`. The file lists all three.
- 2026-10-27 Changed: `check_retired_words.py` fails on `run_fel_benchmark` and on the word benchmark
  standing alone, any case, so `the benchmark`, `a benchmark pass` and `BENCHMARK` are refused. The
  performance benchmark, the advance benchmark, `Benchmark1-SASE`, `microbenchmark` and Genesis4's
  `benchmark/` directory in a path pass.
- 2026-10-27 Added: `docs/validation.md` opens with a definition of the keystone and a table of every
  test: the Genesis4 tiers, the check sections, the recorded digits, Bmad's regression suite, the
  wavefront validation, the examples and the performance benchmark. Each row gives what the test
  compares against, its build, where it runs and what it judges. The page states that no test in the
  keystone or in the Linux CI job judges a wall clock, and why the CI job builds the debug
  configuration. `README.md`, `docs/performance.md` and the docstring of `tests/test_keystone.py`
  carry the same definition.
- 2026-10-27 Changed: `tests/run_fel_benchmark.sh` is `tests/run_fel_validation.sh`, and the prose
  calls it the validation suite. It judges no wall clock. It compares against Genesis4 over the eleven
  tiers and holds the check sections to their bounds. The Linux CI workflow is
  `.github/workflows/lucifer-linux.yml`, named `Lucifer - Validation (Linux)`, where it was
  `lucifer-keystone.yml`, and its step `Benchmark, debug build` is `Validation suite against Genesis4,
  debug build`. A reviewer had read that step as a timing run on a shared runner. Where the prose said
  the benchmark for Genesis4's own case, the line or its parameters, it names Benchmark1-SASE.
  `tests/run_perf_benchmark.sh`, the performance benchmark, is the one benchmark left.
- 2026-10-27 Fixed: the Metal backend did not compile against a macOS SDK older than 15, which
  conda-forge builds with, since it set `MTLCompileOptions.mathMode`, first declared in the macOS 15
  SDK. The macOS 15 branch is now compiled only where the SDK declares it, and an older SDK compiles
  the `fastMathEnabled = NO` branch alone. A build against the macOS 15 SDK or later is unchanged.
- 2026-10-27 Fixed: a string from the input file was stored in its fixed-length component cut to
  fit, and checked later as the shorter text, so `field.seed_polarization = "xyz"` ran as `"x"` and
  a `run.track_end` past 60 characters was looked for under its first 60. A list with more entries
  than its array, 41 locators in `run.dump_beam_at`, printed the refusal and then ran with the first
  40. `fel_schema_set` now refuses a string longer than its component, a list longer than its array
  and a list entry longer than an element, with both lengths in the message, and fails the key in
  each case. An unknown `run.device` was checked only after the device's configuration checks, one
  of which noted that the device does not cover the escaped-field bank while quoting the misspelt
  name. `fel_device_known` now refuses the name first. `check_program.py` holds all four refusals.
- 2026-10-27 Changed: the Python package lists its dependencies, `numpy>=1.24` and `h5py>=3.8`,
  which its readers import, where it had listed none. They are the lowest versions its tests have
  passed under, measured with Python 3.11, its stated minimum, and conda-forge's numpy 1.24.4 and
  h5py 3.8.0. `tests/environment-validate.yml` states Python 3.12 as a minimum where it pinned it.
- 2026-10-27 Removed: `source-explorer/`, a browser prototype of sampled sources and diffraction
  that was independent of the build. Its `src/app.js` imported `physics.js`, `plots.js` and
  `worker.js`, which were never in the repository, so it could not be built from it.
- 2026-10-27 Changed: the Python package states its license, `GPL-3.0-only`, its author and the
  repository's and documentation's addresses, and builds with setuptools 77 or later, the first to
  read an SPDX license expression.
- 2026-10-27 Added: a version. The build takes it from `-DLUCIFER_VERSION=<version>` when given,
  else from `git describe --tags --dirty` in a checkout, else from the `describe-name` line of
  `.git_archival.txt`, which `git archive` fills from the tag in a release archive, else
  `0.0.0-unknown` (`cmake/LuciferVersion.cmake`). It is written into `fel_version_mod.f90` in the
  build directory at every build, and rewritten only when it changes. `lucifer --version` prints it
  with the Bmad version, the header prints it on a line of its own after the Bmad version, and the
  stats file records it as `meta/lucifer_version`. The user guide's sample output leaves the line
  out, since it changes with every commit. The Python package reads the same tag through
  setuptools-scm. `cmake --install` places the tracker alone in the prefix's `bin/`, and the Linux
  CI job runs the steady-state example from the installed tracker in an empty environment.
  Releases are tags of the form `v<version>` on GitHub.
- 2026-10-26 Changed: the footer's Exit line, `examples/measured.tsv` and the example pages called the
  window's field energy at the exit the pulse energy. Slippage carries light out of a fixed window,
  so on the SASE example that number was 34 pJ while the pulse holds 845 pJ. The Exit line now states
  `window energy` and `pulse energy`, the second the stats file's `field/total/pulse_energy` at the
  last record. `tests/scripts/example_record.py` records the old value as `exit_window_energy` and
  the pulse's as `exit_pulse_energy`, and `check_diagnostics.py` holds the two printed numbers to the
  last record within the print's 1e-3.
- 2026-10-26 Changed: the pulse is written as the light leaves. `fel_drain_bank` streams each leaving
  slice into `<out_root>-pulse.wf.h5` after room for the window, and `fel_finish_pulse` reverses the
  banked planes in place at finalize, two at a time, as it drifts each to the exit, then writes the
  window ahead of them. The pulse had been built at finalize from `<out_root>-escaped.wf.h5`, which
  was written whether or not it was kept, so both files were on disk at once. On the SASE example
  that peak was 2.58 GB and is now the pulse's 1.34 GB, and the header's `Bank` line states the
  bytes kept as the peak. The escaped file is written only under `run.write_escaped`. The pulse is
  dataset-identical to the one the earlier finalize wrote, on the SASE example's 1280 planes and on
  the diagnostics check's runs, attributes included. Its file is 81545 bytes larger on the SASE
  example, the chunk index of a dataset that grows. The header's slice count now includes the
  slippage residual a continuation starts with.
- 2026-10-26 Changed: a run keeps the escaped light as the whole pulse alone, `<out_root>-pulse.wf.h5`,
  and the bank the pulse is built from, `<out_root>-escaped.wf.h5`, only under the new key
  `run.write_escaped`, off by default. The two files held the same light twice. On the SASE example
  the escaped file is 1.24 GB beside the pulse's 1.34 GB, so a run kept 2.58 GB of bank files and now
  keeps 1.34 GB. The pulse carries what the escaped file had beyond its planes, each banked slice's
  transmission position and 25 params, in the group `lucifer/pulse`, whose rows are those of
  `lucifer/escaped`, and `lucifer.field.read_pulse` reads it. The bank still streams to the escaped
  file during the run, so memory stays a few planes, and the file is removed once the pulse is
  written. Only a kept file is put in the mesh's order. The escaped file is also made only when the
  first slice with light leaves, so a run whose light stays in its window, as a derived window holds
  the slippage, writes nothing. Before, it streamed every empty slice to disk and removed the file at
  the end. The header's new `Bank` line states, before the run tracks, the slices that will leave and
  for each member of the field set the bytes the run keeps and the peak while both files exist. On
  the SASE example it states 1.3424e9 and 2.5842e9 bytes, against 1342430395 and 2584266495 written.
  The checks hold the estimate within 1% of the files on a one-member, a harmonic and a
  two-polarization run and on every example. `run.write_escaped` with the bank off is refused, and a
  device run that sets it is refused as one that sets `run.keep_escaped_field` is.
- 2026-10-26 Fixed: a derived time window lost light at its head. The window's headroom was one
  wavelength per undulator period, while the walk's schedule also slips each interlude run by
  floor(Lz / (2 gamma0^2 lambda)) + 1 wavelengths, the end of the lattice by +1, each chicane by
  floor(delay / lambda), and each undulator by L (1 + aw^2) / (2 gamma0^2 lambda) rather than its
  period count. On the Aramis line the periods alone are 3192 of the 3552 wavelengths the schedule
  slips, 10.1% short, on FLASH1 990 of 1098 and on LCLS 3762 of 3879, and an unseeded one-segment run
  with the derived window let 4.2e-15 J escape. `fel_setup_slippage` in `src/fel_setup_mod.f90` is
  now the one sum: `fel_setup_schedule` takes the walk's rotations from it, and `fel_init_beam` the
  derived window's headroom, nint of the sum over `n_wavelength` in whole slices beyond the bunch's,
  which never falls short of the rotations the sum produces. The header's `Slippage` line states the
  sum by term and its `Window` line what a derived window holds of it, and `check_diagnostics.py`
  holds the two printed sums equal on the Aramis segment and on a chicane line, with no light escaping
  either. No recorded digit moved: every benchmark tier loads its window from the reference dump,
  and every example and check whose bunch is generated states its window or is steady state, so the
  diagnostics check's run, which stated 6e-8 m until now, is the one derived time-dependent window in
  the benchmark. A stated window is unchanged. A drawn bunch's window, its particles' own
  extent, is unchanged too, and gets no headroom as before.
- 2026-10-26 Added: a run's dumps in Python, reached as files and read on first use, in the form
  LUME-Genesis uses. `Result.particle_files` and `Result.field_files` map a key to each dump the
  footer lists, `final`, `initial`, `at<n>-<element>`, a frame by its record number, and `escaped`
  and `pulse`, with `-h<h>` for a harmonic. `Result.particles` and `Result.fields` map the same keys
  to an openPMD-beamphysics `ParticleGroup` or `Wavefront`, read on first access and kept, and show
  every key with its file size and whether it is loaded without reading a file. `load_particles()`,
  `load_fields()`, `load_particles_by_key()` and `load_field_by_key()` read them as LUME-Genesis's
  output does, and `Lucifer.run(load_particles=True, load_fields=True)` reads them all when the run
  ends. A `slice` argument reads one slice of a beam dump from its particle patch alone, the same
  rows a whole load gives. A Result holds its run's temporary directory, so the files outlive the
  `Lucifer` that ran them, and `archive(path, include_dumps=True)` copies the dumps into a directory
  beside the archive named for its stem, where `from_archive()` finds them. The new module is
  `lucifer.dumps`.
- 2026-10-26 Changed: the footer's file list names every dump the run wrote: the initial state under
  `run.write_initial`, the dumps at elements, and the frames, which it had left out, each frame series
  as one row whose records are a shell brace range, `<out_root>-{000001..000012}.beam.h5`, with the
  series' size. A dump is listed when the switch that writes it was on in this run and the file is
  there, so a rerun in one directory no longer lists an earlier run's dumps under the same
  `out_root`. The escaped and pulse files are listed when slices were banked. On a run with every
  kind of dump the list names the 21 files on disk and no other.
- 2026-10-25 Changed: the escaped-field bank and the reconstructed pulse are openPMD EXT_Wavefront files,
  `<out_root>-escaped.wf.h5` and `-pulse.wf.h5`, like every field dump, so `Wavefront.from_openpmd` of
  openpmd-beamphysics reads either and the last file in Genesis4's field layout is gone. Their planes
  run along z in increasing position along the pulse, the z of `gridGlobalOffset` 0 for the pulse and
  the window length for the escaped file, as `refposition` was, and both polarizations are components
  `x` and `y` of one file, where the Genesis4 layout wrote `-pulse-x` and `-pulse-y`. The pulse's
  `zCoordinate` is the exit plane. The escaped file's is NaN, since each of its planes left the window
  at its own position, which the group `lucifer/escaped` beside the mesh carries as `zTransmit` with
  each plane's moments at banking as `wavefrontParams`, 25 columns the dataset names. The bank still
  streams as slices leave, into component datasets that grow one plane at a time, and the planes are
  reversed in place at finalize, so peak memory stays a few planes. On the sase example the run took
  61.4 s against 60.8 s with the Genesis4 layout, and the two files are 1.6 MB and 1.0 MB smaller.
  `lucifer.field.read_escaped` returns the Wavefront with the two arrays, and the check scripts read
  the new files at every level they held before. A file in the old layout is read by
  `Wavefront.from_genesis4`, and `tests/scripts/convert_genesis.py to-openpmd` converts it.
- 2026-10-25 Changed: the escaped-field bank, `run.keep_escaped_field`, is on by default, since the
  light is what an FEL makes and the pulse is what goes on to a beamline or another code. A run
  from which no light leaves the window banks nothing and writes neither `-escaped.fld.h5` nor
  `-pulse.fld.h5`. A device run, whose kernels carry no bank, runs without one and says so unless
  the input file or the command line sets the key, which is refused as before. The benchmark's
  tiers set the key false, since Genesis4 keeps no bank and nothing in the comparison reads one.
  With the tiers so set a keystone took 581 s against 558 s before, and a benchmark pass wrote
  14.9 GB against 5.6 GB. With the tiers banking too a keystone took 588 s, and a pass wrote
  22.9 GB. The examples job writes 20.6 GB against 2.4 GB, about 2.6 GB of it for each of the
  sase, sase_wake, bmad_wake and import runs. The sase example writes the bank, so the planned
  example for it leaves `examples/README.md`.
- 2026-10-25 Changed: the summary figure's energy panels draw `field/total/pulse_energy`, the whole
  pulse, over `field/total/energy`, the window's, labeled $E_\mathrm{pulse}$ and
  $E_\mathrm{window}$, so light leaving the window does not read as light lost.
- 2026-10-25 Added: `escaped_energy` and `pulse_energy` in each field set's `total/` group of the
  stats file, in J on the record axis. The window is fixed and slippage carries light out at its
  head, so `field/total/energy`, the window's energy, falls when light leaves. `escaped_energy` is
  the energy that has left by that record, summed at every slippage step on every path, and
  `pulse_energy` is the window's energy plus it. On the sase example the window's energy peaks at
  59 pJ and ends at 34 pJ, while the pulse ends at 845 pJ. `BMAD-STATS-EXT-FEL.md` names the two as
  F12b, and its F17 states the version rule: a minor version adds what a reader of an earlier one
  can pass over, and a major version changes a meaning. The extension is version 1.1.
  `lucifer.stats` reads every minor version of major 1 and exposes `Stats.fel_version`, and
  `tests/scripts/validate_bmad_stats.py` requires each declared extension's version attribute in
  MAJOR.MINOR form. `tests/scripts/check_diagnostics.py` holds the pulse to the window plus the
  escaped energy at 1.9e-16 at every record, the escaped energy to the banked slices at 8.1e-15 and
  to the unaveraged ledger exactly, and the pulse to never falling where the window's energy falls
  at 50 of 89 steps. A window with room for the slippage escapes nothing.
- 2026-10-25 Added: three notebooks under `docs/notebooks`, on the site under Notebooks: a quickstart
  that loads the steady-state example's input file into a `Lucifer`, runs it, shows its output and
  stats, draws the summary and two plots, changes a key and runs again, and restores an archive;
  one on the input file, built, written, read and looked up in the schema; and one on the output,
  read with `lucifer.stats` and `lucifer.beam`. A code cell holds a few lines and shows its value
  rather than printing it. `tests/scripts/run_notebooks.py` executes them with nbclient from a scratch
  copy of `examples/steady_state` and writes them with their outputs, and `examples/run_examples.sh`
  runs it into `docs/notebooks` with figures on and into its scratch directory under `--no-figures`,
  so every examples job executes them while their stored outputs stay out of the regeneration diff.
  `tests/scripts/check_notebooks.py` refuses a code cell over six lines, a call of print, a value with
  no stored output, an error output, execution counts out of order and a markdown cell over three
  sentences, and runs in the docs workflow and the examples job.
- 2026-10-25 Fixed: a second `Lucifer.run()` in one directory failed when the stats file of the first
  was open, "CANNOT CREATE FILE FOR WRITING", since the program cannot write over a file a reader
  holds open, and it ran the input file written at the first run, so a key changed between the runs
  was not read. `Result.stats` now opens the file once and `Result.close()` closes it, and `run()`
  closes the last output's file and writes the input file as it stands before every run.
- 2026-10-25 Fixed: under IPython's inline backend only the first figure `lucifer.plot` drew in a
  notebook was shown. `matplotlib.rc_context`, which set the figures' style, restores every
  rcParam on leaving, `interactive` among them, and that switched interactive mode off after the
  first figure. The style is now set and restored key by key.
- 2026-10-25 Fixed: `Stats.params` returned numpy scalars, `np.int32(12345)` for `run.ran_seed`. It
  returns plain Python values.
- 2026-10-25 Added: `lucifer.Lucifer`, one object for a run, in `python/lucifer/lucifer.py`. It carries
  the names and meanings of lume-base's `CommandWrapper`, the interface LUME-Genesis's `Genesis4`
  shares, without depending on lume-base: `input`, `output`, `initial_particles`, `workdir`, `path`,
  `command`, `timeout`, `verbose`, `configured`, `finished`, `error`, `configure()`, `run()`,
  `write_input()`, `load_input()`, `load_output()`, `fingerprint()`, `copy()`, `reset()`, `archive()`,
  `load_archive()`, `from_archive()`, `to_hdf5()`, `from_hdf5()`, `get_run_script()` and `plot()`, with
  `summary()` and `threads` beside them. The five MPI names and `from_yaml` are left out, since the
  program threads with OpenMP and its input is TOML. A run happens in a temporary directory inside
  `workdir`, in `workdir`, or in the input file's own directory, and the input file is written there
  with the lattice and every file it names as absolute paths. `initial_particles` takes a
  `ParticleGroup`, written there and named by `beam.position_file`. The archive is the stats file,
  which holds the input echo and every output array. `Lucifer`, `Input`, `Result` and `Stats` show a
  one-line representation and a table in Jupyter, and `run()` prints only with `verbose`.
  `python/tests/test_lucifer.py` tests the object without the executable and compares its public names
  with `CommandWrapper`'s where lume-base is installed; `check_program.py` runs it on the smoke lattice
  from a temporary directory and from the input's own, archives, restores and plots it. `lucifer.run`
  takes a `timeout`, a `Result` may name its stats file, and a run whose header gives no root falls back
  to the program's default `fel_track`, where it named `fel_td`.
- 2026-10-25 Fixed: nine example READMEs named their variant input files with the `.in` suffix of
  the namelist format, `lucifer_detuned.in` for `lucifer_detuned.toml`, so the commands they showed
  failed as written. They name the `.toml` files, and `tests/scripts/check_examples.py` now refuses a
  `lucifer_<name>` file a README names that is not in its directory.
- 2026-10-25 Changed: `lucifer.plot` labels curves with symbols and draws the layout in
  LUME-Genesis's colors. With `tex=True`, the default of `plot` and `summary`, a curve that
  openpmd-beamphysics has a name for, `sigma_x`, `norm_emit_x`, `energy`, `sigma_energy` and the
  Twiss quantities of `beam/bunch` and `beam/slice_twiss`, is labeled by `beamphysics.labels.texlabel`,
  so the beam sizes read $\sigma_x$; power, bunching, the field's sizes and emittances, the energy
  change and the harmonics' powers take symbols of their own; any other curve keeps the file's
  `@long_name`, as all do with `tex=False`. The layout draws each FEL element's `aw` as a red box on
  its own axis and each quadrupole's `k1` as a blue box on a twin axis at the right, at their values,
  with the two zeros at one height, in place of boxes scaled to fit. Every box has an edge in its
  color: a 0.08 m quadrupole on the 57 m SASE line is a pixel wide at its true length, and without
  the edge it rendered nearly invisible. The examples' and the Python page's figures are redrawn.
- 2026-10-25 Added: the Plotting section of `docs/python.md` shows the figures its examples draw,
  the power and bunching against s, the rms beam and field sizes, the projected and slice-average
  emittances at the element ends, and the summary figure, each under the code that draws it, from
  the run of the sase example. `tests/scripts/python_page_figures.py` holds that code as regions,
  saves each figure to `docs/generated/python/` and checks its labels and layout, and
  `examples/run_examples.sh` runs it after the examples, into its scratch directory under
  `--no-figures`, so the keystone's examples job runs the page's code on the real run while the
  figures stay out of the regeneration diff. `tests/scripts/check_python_page.py` holds the page's
  blocks to the regions and refuses an image the page shows that does not exist and a figure the
  script saves that the page does not show. The smoke run's plots stay in `check_program.py` as
  checks. `lucifer.plot` draws the slices of an axis's first curve alone, names an axis by every
  quantity on it when the names fit, and with the layout drawn covers the whole line in s, so
  curves at the element ends sit over their elements; the examples' figures are redrawn with it.
- 2026-10-25 Added: `lucifer.plot` draws curves of a stats file against s with the lattice layout
  under them, in the form of LUME-Genesis's `plot`: `plot(stats, y, x, y2, xlim, ylim, ylim2, yscale,
  yscale2, include_layout, include_legend, return_figure, ax, reduce, labels)`, with `Stats.plot` and
  `Result.plot` calling it. A curve is a dataset path, a path with components named by its axes'
  labels, `beam/bunch/twiss/norm_emit[x]` or `beam/slice/sigma[x,x]`, or one of nine derived
  quantities whose formulas the module states, the rms sizes, the normalized emittances, the energy
  change and the field emittances. Labels come from each dataset's `@long_name` and `@unit`, scaled by
  the SI prefix openpmd-beamphysics's `nice_scale_prefix` chooses where the unit takes one; a curve
  on the record and slice axes draws a line per slice under its window total or slice mean, a curve
  on the element-end axis draws points, and the layout is drawn from the file's `lattice` group. A
  curve the file cannot give is refused naming what it has. `summary` is the standard figure, each
  panel one call of `plot` and a layout under each column, and `python -m lucifer.plot <stats.h5>` writes it. openpmd-beamphysics is
  the extra `lucifer[plot]`, and matplotlib is imported only when a plot is drawn, so the core
  package keeps no dependency. `examples/plot_fel.py` is removed: it had failed on import since the
  reader moved into the package, and the examples' figures, which `examples/run_examples.sh` now
  draws with the module, had not been redrawn since 2026-10-23 and showed the SASE example's power
  near 4 GW where its record and stats file say 59 MW. The examples script runs the module on the
  steady-state example even with `--no-figures`, so the keystone's examples job fails on a plotter
  that fails, and `check_program.py` checks the labels, the layout, the summary's panels and the
  refusal. The example READMEs say `python -m lucifer.plot`.
- 2026-10-25 Fixed: `Stats.unit_of` raised `KeyError` for every dataset whose units are per entry,
  `beam/slice/sigma`, `field/x/sigma` and `beam/slice/centroid` among them, since it looked
  `coords/bmad_unit` up as an axis and it is a coordinate on the `bmad` axis. It reads the coordinate
  directly. Nothing had called it.
- 2026-10-25 Added: the Python package is documented. `docs/python.md`, on the site after the page on
  reading the output, describes the install, the schema the package carries and why it is the one
  copy, `Input` and the generated models and what they leave to the program, running the program
  with `lucifer.run`, a scan through overrides and a refusal, the two readers, and the flat
  converter, with the From Python section of the user guide and the Python side of the output page
  moved there and its stale `st.params["global"]` corrected to `st.params["run"]`. Each of its nine
  Python examples is the code of a region a test runs: the four that need no executable in
  `python/tests/test_page.py` under pytest, the five that run the program in a section of
  `tests/scripts/check_program.py` that works in a directory of its own with `LUCIFER_EXE` set, as
  the page does, and `tests/scripts/check_python_page.py` holds each block to its region byte for
  byte and refuses a block with no region and a region no block shows.
  `tests/scripts/report_python_api.py` writes `docs/generated/python-api.md` from the package through
  inspect, every public class and function with its signature and its own docstring as written, the
  models by name with a pointer to the input reference, in a fixed module order, and refuses a module
  without `__all__`, a module its order does not name and a public name without a docstring of its
  own. Each module now declares `__all__`, `FlatError`, the generator's two entry points,
  `schema.main`, `Stats.close` and the dotted access of `Input` gained the docstrings they lacked,
  and `FlatError` had been showing `ValueError`'s. The keystone regenerates the page as the seventh
  page set, and the docs workflow installs numpy and h5py, regenerates and diffs the page, and runs
  the page check.
- 2026-10-25 Changed: the word deck is retired. The file a run reads is the input file, its keys
  are input keys, and the usage text reads `lucifer <input.toml>`. The Bmad corpus never says deck:
  it says input file, and master input file for a program's own, and Genesis4 says main input file.
  The reader is `fel_read_input` with the argument `input_file`, and its messages say `IN THE INPUT
  FILE`, `CANNOT READ THE INPUT FILE` and `THE INPUT FILE ... NAMES NO LATTICE`, as do the check
  scripts that quote them. The schema's title is `Lucifer input`. In the package `Deck` is `Input`
  and `DeckOps` is `InputOps` in `python/lucifer/inputops.py`, the converter of flat text is
  `python/lucifer/flat.py` with `FlatError`, run as `python -m lucifer.flat`, the first argument of
  `lucifer.run` is `input_file`, and so is the field of `Result` that named it. The column of
  `examples/measured.tsv` that names a run's file is `input`. `make_deck`, `phase_deck`,
  `GENESIS_DECK`, `DECK_GLOBS` and the other names that carried the word say input in the benchmark
  and the check scripts. The tree carried the word on 803 lines in 104 files, 971 mentions outside
  the changelog and the generated pages, and carries none. `tests/scripts/check_retired_words.py`
  adds the word, alone or inside an identifier, and reads the C and Objective-C sources, the Genesis4
  input files, the TOML input files, the TSV tables, the JSON and the lattices as well, where it
  found five older misses: two excerpts of `tests/number_classes.tsv` that still quoted harness and
  no longer matched their pages, and three comments naming `chamber_wake%` and `wavefront_init%`
  components, which now name `wake.write_kernels`, `wake.on` and `field.harmonics`. The Genesis4
  input files' comments changed, so the next benchmark run misses the reference cache once.
- 2026-10-25 Fixed: `docs/performance.md` named the performance input files `tests/perf/*.in` and
  `unavg_sample.in`, and `examples/README.md` named the variants `lucifer_averaged.in` and called
  each line a namelist parameter, all from before the input file became TOML. The page names the
  four files the device table runs and `unavg_sample.toml`, and the README names
  `lucifer_detuned.toml` and `lucifer_transcribed.toml` and calls each line an input key.
- 2026-10-25 Added: the Python package carries the input file as typed models, a runner and the readers.
  `python/lucifer/schema.json` is the one committed copy of the schema, written there by the
  keystone's `lucifer --schema`, and `python -m lucifer.generate` writes `python/lucifer/models.py`
  from it, a dataclass per table, `Run`, `Window`, `Beam` with `Resample`, `Field`, `Wake`,
  `SpaceCharge` and `Bmad`, and `Input` with the lattice and one of each, every field typed with the
  program's default and a docstring of the key's description and bounds; the keystone regenerates
  both and requires no diff, and the docs workflow regenerates the models from the committed
  schema. `Input.toml()` writes the keys set away from the defaults, every key with `explicit=True`,
  `Input.read` and `Input.loads` go through `tomllib`, `Input.from_flat` through the converter, and
  `inp["beam.n_particle"]` reaches a key by its dotted name; an unknown key is Python's own
  `TypeError`, and a bound stays the program's. `lucifer.run(input_file, cwd, exe, threads, overrides)`
  writes a `Input` or takes an input file path, runs the executable named by `exe`, by `LUCIFER_EXE` or
  found on `PATH`, passes the overrides as `table.key=value` arguments and returns a `Result` with
  the output, `out_root`, the stats file's path and `.stats` opened through the reader; a nonzero
  exit raises `LuciferError` with the program's error text. `tests/scripts/read_stats.py` is
  `lucifer.stats` and `beamio.py` is `lucifer.beam`, moved whole, and the fifteen scripts that
  imported them import them from the package. `python/tests/test_models.py` holds the models to
  the schema field by field and the generated file to the generator, round-trips an input file, and runs
  in the docs workflow; `check_program.py` runs a `Input` from the models through `lucifer.run` on
  the smoke lattice and reads every set key back from the echo, an override through it from
  `params/`, and a refusal through it as `LuciferError`. `docs/user-guide.md` describes the three
  uses under From Python.
- 2026-10-24 Fixed: the default of `run.source_filter_width` is declared in double precision,
  `0.05_rp` in `src/fel_struct.f90` where it was `0.05`, a single-precision literal that the
  declaration widened to `5.000000074505806e-2`, the one input default so declared. The sigmoid's
  width was wrong by 7.5e-10 of itself on every run that left it unset. The eleven benchmark tiers
  land on their recorded digits, and seven of the examples move at a peak: the record the mode peak
  or the power peak sits at moves by one, 0.08 m, with the power at it unmoved to four digits, and
  the bunching at the mode peak with it, `0.3014` to `0.3020` for the steady state, since the peak
  is the highest of records that differ in their last digits. The old width given as an override,
  `run.source_filter_width=0.05000000074505806`, brings every old digit back, which is what traces
  the move to the constant. `examples/measured.tsv` and the example pages carry the new digits.
- 2026-10-24 Changed: the echo in `meta/input_echo` and the defaults in the schema write a real
  with the fewest significant digits, 15 to 17, that read back to the same value, so `0.05` reads
  `5.0e-2` where it read `5.0000000000000003e-2`, and `2.5e-3` and `2.0e-1` likewise, while a value
  that needs all 17 digits keeps them.
- 2026-10-24 Added: a key of the deck can be set on the command line, after the deck, as
  `table.key=value`, `lucifer lucifer.toml beam.n_particle=4096 run.out_root=s7`. The value is TOML,
  and a bare value for a string key is quoted, since the shell strips the quotes. `fel_read_deck`
  takes the arguments after the deck, assembles them into one TOML text, a heading and a key for
  each dotted name, parses it in memory with toml-f and reads it through the same table walk after
  the deck, so an unknown key, a key in the wrong table, a wrong type and a value outside its bounds
  are refused with the deck's own messages, and an argument without `=` or without its table is
  refused with the form. Each override applied is printed before the header, and the echo in
  `meta/input_echo` and the record under `params/` carry the resolved values. `programs/lucifer.f90`
  passes the arguments, and its usage text gives the form. `tests/scripts/check_program.py` runs
  the smoke lattice with `run.out_root`, `run.ran_seed` and `beam.n_particle` overridden and reads
  them back from the output root, the echo and `params/`, and runs five refusals from the command line, a key no table
  has, a key in the wrong table, a value outside its bounds, an argument without `=` and a key
  without its table. The overrides are one TOML text of dotted keys, since a heading per override
  is refused on the second key of one table.
- 2026-10-24 Changed: the deck is one TOML file, read through a schema that is the program's, and
  the three namelist groups are gone. `src/fel_schema_mod.f90` holds one table of every key the deck
  can set, 106 keys in nine tables, each with its TOML table and name, its type, its unit, its
  bounds where a bound is a refusal, a one-sentence description and the structure component it
  fills: `lattice` at the top, `[run]` for the run switches, `[window]` for the slicing, `[beam]`
  for the bunch, the load and the files with `[beam.resample]` for the resampler, `[field]` for the
  radiation start and the field files, `[wake]`, `[space_charge]` and `[bmad]` for the Bmad switches
  the tracker honors. Keys are lower-case words with underscores, `run.out_root` where the deck said
  `global%out_root`, `beam.n_particle` for `beam_init%n_particle`, and the longitudinal fill is
  `beam.z_distribution`, `beam.z_min` and `beam.z_max`. The defaults are not in the table: every
  default the schema reports is read from a default-constructed run, so the table cannot disagree
  with the declarations. `src/fel_input_mod.f90` reads the deck with toml-f, from conda-forge,
  through the table, and refuses an unknown key with the keys of its table, a key in the wrong table
  with the table it belongs in, a value of the wrong type with the type expected, and a value
  outside its bounds with the value, the bounds and the key's meaning, before anything runs, so a
  bound in the table is a refusal setup no longer sees. `lucifer --schema <file>` writes the table
  as JSON Schema with a schema version, 1, which every stats file now records in `params/`;
  `docs/generated/schema.json` is that file and `docs/generated/input-keys.md` the key tables
  `tests/scripts/report_input_keys.py` renders from it, both regenerated and diffed by the keystone.
  The echo in `meta/input_echo` is the resolved deck as TOML, and `params/` is written by one loop
  over the table, a subgroup per TOML table, where it was 200 hand-written lines naming each key
  again. `docs/input-reference.md` includes the generated tables and keeps the prose, in the new
  names, and `tests/scripts/check_input_reference.py` holds the package's routing table, the key
  tables and every dotted key on every page to the schema. The Python that exists moved into the
  package `python/lucifer`, installed into `bmad-fel-validate` with its own pip and no dependencies,
  and `lucifer.deck.to_toml` routes flat `key = value` text, in the old names or the new, into the
  deck's tables, so the check scripts' templates stayed as they were and `tests/scripts/nml.py` is
  gone. The 32 example decks are `lucifer.toml` and its variants, the five perf decks and every deck
  the benchmark and the check scripts write are TOML, and the examples' record of 1,191 rows is
  unmoved to every digit. `environment.yml` and the build environments take `toml-f`,
  `CMakeLists.txt` links `toml-f::toml-f` and adds the active conda prefix to the search path. The
  old names, `global%` and the other prefixes, the `&fel_` groups and `lucifer.in`, join the retired
  words of `tests/scripts/check_retired_words.py`. The keystone reproduces every recorded digit.
- 2026-10-24 Changed: the word harness is retired. The comparison against Genesis4 with its
  tolerances and check sections, `tests/run_fel_benchmark.sh` and the scripts under `tests/scripts`,
  is the benchmark, and `tests/run_perf_benchmark.sh` is the performance benchmark. The word is
  testing jargon that Bmad's own corpus uses once, in a comment of one regression test, and it stood
  192 times in 60 files here: 27 on `docs/validation.md`, 9 in the CI workflow, 21 in the comments
  of `src/*.f90` and `programs/*.f90`, which `docs/generated/api.md` reproduces, and one in a
  message `fel_stats_mod` prints about the mode emittances, which now says the benchmark compares
  them as a set. `tests/scripts/check_retired_words.py` reads every Markdown, Python, shell,
  Fortran, YAML and CMake file git tracks, less this changelog's history and the generated pages,
  and fails naming each line that carries a retired word, `harness`, `gate` or `refused by name`,
  with the reason for each in the script. It runs in `.github/workflows/lucifer-docs.yml` beside the
  conformance and link checks and at the end of `examples/run_examples.sh`, so the keystone's
  examples job carries it. On the tree before the edit it named 134 lines, and after it none in 130
  files. The entries of this changelog dated before 2026-10-23 keep the word as history.
- 2026-10-24 Changed: `docs/performance.md` is re-measured on gfortran 15.3 and clang 21.1, the
  toolchain the recorded digits belong to since 2026-10-23, and every table on it carries one line
  naming the toolchain, the machine and the day it was measured, the re-measured tables with
  2026-10-24 and the kept ones with their September day and gfortran 13.3. The phase profile at 96
  slices of 2048 particles on 12 threads: walk 33.574 s against 30.333 on 2026-09-07, the field
  solve 74.9 percent against 71.5 and the particle push 12.5 against 15.6, the push 11 percent
  faster across the toolchain and the solve, which is FFTW's, 16 percent slower; at 504 slices the
  walk is 165.546 s against 164.650. The thread sweep reaches 11.22x at twelve threads against
  9.59x, with the one-thread walk 372.3 s against 290.8. The transform-length table, now the phases
  deck at each grid through a `--grid-scan` option of `tests/run_perf_benchmark.sh`, puts `ngrid`
  256 within 0.3 percent of 255 where the old toolchain's FFTW had the power of two 1.17x slower.
  The same binary with the June-2024 fftw 3.3.10 placed first on its library path runs the 96-slice
  deck in 30.481 s at 255 and 32.952 s at 256 against 32.418 and 32.308 with today's 3.3.11, so the
  old library reproduces the September walk at 255 to half a percent, and the 11 percent between the
  two phase-profile records is the grid the benchmark moved to through a library that paid 8 percent
  for a power of two, which today's does not. The sampling split puts the transform at 73.9 percent
  of the samples against 68.8, and the unaveraged split gains a third column from
  `tests/perf/unavg_sample.in`. The device table's decks are `tests/perf/*.in` and
  `tests/perf/device_table.sh` prints it: the device is 7.3x, 6.1x, 9.1x and 0.7x the twelve-thread
  CPU on its four cases against 7.3x, 8.2x, 12.4x and 0.9x, the device walls longer by 20 to 48
  percent. The five constants of `src/fel_cost_mod.f90` are refitted by
  `tests/scripts/fit_cost_rates.py` over sixteen phases logs: push 2.03e-7 against 2.06e-7 s per
  particle-step, deposit 2.08e-8 against 1.30e-8, transform 4.68e-9 against 4.02e-9 s per grid point
  per log2(ngrid) per step, serial fraction 0.0105 against 0.021 and walk share 0.883 against 0.878,
  with the worst residual 16.5 percent against 4.0, on the sweep's four- and eight-thread rows,
  where one serial fraction cannot carry a sweep whose efficiency is 92 percent at four threads and
  94 at twelve. The device ratio and the dispatch floor follow the table, 9.1 and 5.1e-4 s a step.
  `tests/scripts/estimate_vs_clock.py` prints the estimate-against-the-clock table from fifteen
  footers, the eleven tiers and four examples each run alone at twelve threads, which read 0.87 to
  1.94 against 0.82 to 1.87. The phases mode also takes `--ngrid` and `--no-sweep`. The audit
  section says the production flags are `-O2` with per-file `-O3`, which the build's own
  `flags.make` carries, where the page had named `-ftree-vectorize -march=armv8.3-a`. Nothing in the
  code changed, and the keystone reproduces every recorded digit.
- 2026-10-24 Changed: every path that still named `doc/`, the pages' directory until they moved to
  `docs/` on 2026-10-23, names `docs/`: 206 mentions in 70 files, among them the headers and
  comments of `src/*.f90` and `programs/*.f90`, which `docs/generated/api.md` reproduces, the check
  scripts, `CMakeLists.txt`, `docs/validation.md`, `docs/fel-physics.md`, the examples' READMEs and
  the changelog entries of 2026-10-23. Forty-one of those were links in the READMEs of the form
  `../../doc/x.md`, dead on GitHub since the move while the site stayed whole because
  `tests/scripts/report_examples.py` retargets them when it writes the example pages, and
  `source-explorer/README.md` linked `../code/fel_track_mod.f90`, dead the same way.
  `tests/scripts/check_links.py` resolves every relative link in every committed Markdown file
  outside `docs/generated/` against the tree, the file part of a target with an anchor included, and
  fails naming each that does not resolve. It runs in `.github/workflows/lucifer-docs.yml` beside
  the two conformance checks and at the end of `examples/run_examples.sh`, so the keystone's
  examples job carries it. On the tree before the edit it named 42 dead links, and after it none
  among 335. `tests/wavefront/environment.yml` is `tests/environment-validate.yml`, so the two
  environment files no longer share a name. `searchf.namelist` is removed: it was Bmad's `getf`
  index, named a file the move had taken away, and nothing in the repository read it. The CI job's
  banner step runs `genesis4` inside a shell that exits zero after printing it, so `conda run` no
  longer prints an error line for the status the step ignored.
- 2026-10-23 Changed: the Linux CI job in `.github/workflows/lucifer-keystone.yml` installs
  conda-forge's `bmad` package from `environment.yml` and builds Lucifer's Debug configuration
  against it with the two cmake lines of the user guide, `FC` named by path and `LUCIFER_BMAD_ROOT`
  exported for `tests/run_fel_benchmark.sh` to find the package's `tao`. It clones nothing and
  builds no distribution. Until now it cloned `bmad-sim/bmad-ecosystem` at the declared release,
  appended the Linux-only packages to Bmad's own environment file, sourced `dist_source_me` and
  built the distribution's debug tree, 6.4 minutes of a 37.5-minute run measured on 2026-10-23.
  `util/bmad_release_check` runs on the environment's prefix before the build. The job's header
  comment says what it now varies, the Bmad build among it, and what it leaves out, the regression
  suite the package does not carry. The first green run against the package, on 2026-10-24, took
  36.0 min end to end, the benchmark 33.9, the Lucifer build 0.7 and the two environments 0.9,
  against 37.5 for the clone-and-build run of 2026-10-23 with 6.4 in the Bmad debug build and 30 in
  the benchmark. The benchmark and the wavefront validation run unchanged at their tolerances, and
  the device section skips on a runner as before.
- 2026-10-23 Changed: Lucifer builds against conda-forge's `bmad` package. `cmake/FindBmad.cmake`
  searches `include/bmad` for `bmad.mod`, where the package keeps its 373 module files, as well as
  `modules/` and `include/`. It reads the release the tree carries from `bmad_version_mod.mod`
  beside `bmad.mod`, the gzip stream gfortran writes with the `bmad_version_date` string inside,
  through gzip, and from a checkout's `bmad/modules/bmad_version_mod.f90` when gzip is absent, sets
  `Bmad_RELEASE`, prints it, and refuses a tree below the minimum in `BMAD_RELEASE` with both values
  in the message, the date and the revision compared as numbers. `util/bmad_release_check` reads a
  prefix the same way, and its self-test reads a checkout and a prefix made for the purpose, 23
  cases. `tests/run_fel_benchmark.sh` looks for `tao` in `LUCIFER_BMAD_ROOT`'s `bin/` and on PATH
  after the tracker's directory and the checkout's `debug` and `production` bin, and prints the one
  it took. `util/conda_compile` finds the environment's `clang++` by a glob rather than `ls`, whose
  output carries color codes under an alias. `environment.yml` at the root names `bmad` in its nompi
  variant, `compilers` and `cmake` from conda-forge, each a minimum, as the `lucifer-build`
  environment, and `docs/user-guide.md` gives that route first, the two cmake lines with
  `LUCIFER_BMAD_ROOT=$CONDA_PREFIX`, and the distribution route through `util/conda_compile` second,
  as the one the recorded levels come from. `docs/validation.md` says why the keystone stays on the
  distribution build: the package is a production Bmad, and the debug pass and the regression job
  need the distribution's debug tree. Against the package, `bmad` 20261023.0 nompi with hdf5 2.2.0
  and gfortran 15.3, the Release build takes 29 s on an M3 Max, the configure reports release
  20261023-0 from the module file, and the binary links the package's static archives, OpenBLAS and
  the six HDF5 libraries with the Metal backend. The benchmark on that binary, `--build production`
  in its own work directory, took 4 min 16 s: all 11 tiers at the recorded production levels to
  every printed digit, every one of the 704 checks passing, and 3 of them moved against the record,
  the phasing exit-power ratio by 3e-7 of itself and the SASE startup and import startup levels at
  their last digit. Nothing is re-recorded. The keystone on the distribution build reproduces every
  recorded digit.
- 2026-10-23 Changed: Lucifer builds with its own `CMakeLists.txt` against an installed Bmad, named
  by `LUCIFER_BMAD_ROOT`, a distribution build's `production/` or `debug/` root or a prefix of the
  same shape, and no longer includes Bmad's `Master.cmake` or sources `dist_source_me`. The two
  lines a user types are
  `cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DLUCIFER_BMAD_ROOT=<bmad>/production` and
  `cmake --build build-release --parallel`, and the binaries land in `build-release/bin`.
  `cmake/FindBmad.cmake` finds `bmad.mod`, the archives `libbmad.a`, `libsim_utils.a` and
  `libforest.a` ahead of their shared libraries, and the ten libraries `ACC_BMAD_LINK_LIBS` resolved
  to on the production build of 2026-10-23, `xrlf03`, `xrl`, `fgsl`, `gsl`, `gslcblas`, `lapack95`,
  `lapack`, `blas`, `fftw3` and `fftw3_omp`, each with its reason, searched in the tree's `lib/`, in
  `packages/{production,debug}/lib` beside a distribution build and in `$CONDA_PREFIX/lib`, and
  nowhere else: CMake's default search had taken the SDK's `liblapack.tbd`, Accelerate, where the
  Bmad tree links OpenBLAS. HDF5 comes through `FindHDF5` with `HDF5_ROOT` at the environment,
  linked through the two lists it fills, `HDF5_Fortran_HL_LIBRARIES` and `HDF5_Fortran_LIBRARIES`,
  since the `hdf5::` targets name the two front libraries alone and a static `libbmad.a` then fails
  on `h5ltread_dataset_c`, which `libhdf5_hl_f90cstub` carries. The flags are the ones
  `Master.cmake` gave a user program,
  `-cpp -fno-range-check -fdollar-ok -fbacktrace -ffree-line-length-none -fopenmp -fPIC` with `-O2`
  for Release and `-g -O0 -fno-range-check -fbounds-check -Wuninitialized` for Debug, `-O3` on
  `src/fel_track_mod.f90` in both, `-std=gnu99` for the C shim, `-std=gnu++17 -fobjc-arc` for the
  Metal backend and `-Wl,-no_compact_unwind` at the link on macOS. The X11 libraries and the
  `CESR_*` defines the distribution passed are dropped, since no Lucifer source uses them. The
  `fftw3f` search, the `LUCIFER_HAVE_FFTW3F` define on `src/fel_fp32_mod.f90` and the Metal choice,
  a Clang-family Objective-C++ compiler with the Metal and Foundation frameworks, else
  `src/device/lucifer_device_stub.c`, carry over as plain CMake. `util/conda_compile` builds the
  Bmad distribution as before and then runs the two cmake lines into `build-debug/` or
  `build-release/` at the root, with `FC` named by path, and prints the compiler CMake chose from
  the build directory's own record. `util/locations.sh` and `tests/test_keystone.py` default the two
  binary directories to `build-debug/bin` and `build-release/bin`, and `tests/scripts/vec_audit.sh`
  reads `build-release/CMakeFiles/lucifer_lib.dir` and resolves the relative `-Jmodules` CMake
  writes against the build directory. The four `cmake.*` specs are gone. The Linux CI job builds
  Lucifer with the same two lines against the clone's `debug/`. The keystone on the binaries the new
  build produces reproduces every recorded digit, the 11 tiers on both builds, the 704 check rows
  and `examples/measured.tsv`, with the compiler and flags unchanged, in 558 s with a confirming run
  of 546 s on the staged tree.
- 2026-10-23 Changed: the repository is laid out as a standalone project at its root. `lucifer/code`
  is `src/`, with `lucifer/device` under `src/device/` and the wavefront propagator's modules beside
  the FEL modules. `lucifer/program/lucifer.f90`, the smoke test and the advance benchmark from
  `lucifer/tests` and `lucifer/wavefront/wavefront_drift_test.f90` are the four main programs in
  `programs/`. `lucifer/doc` is `docs/`, `lucifer/examples`, `lucifer/tests` and `lucifer/util` are
  at the root, the wavefront validation is `tests/wavefront/`, and `BMAD_RELEASE`,
  `searchf.namelist` and `CMakeLists.txt` sit at the root with `cmake/`. The move is one commit of
  283 renames with no file's content edited, and every path in the scripts, the two workflows,
  `myst.yml`, the pages and the README follows it. `docs/README.md` is folded into the root
  `README.md`, which now carries the layout, the two build lines and the document table.
  `docs/generated/api.md` gains the three programs that were under `tests/` and `wavefront/`, since
  `report_api.py` now reads `src/` and `programs/`. The build directories are `build-debug/` and
  `build-release/`, ignored as `build-*`.
- 2026-10-23 Changed: the recording toolchain is gfortran 15.3 and clang 21.1 from conda-forge,
  where every digit recorded before was measured with gfortran 13.3 and the clang of 2025-06. The
  `bmad-build` environment is created again from Bmad's own `.github/bmad-build-env.yaml`, whose
  unpinned `compilers` entry resolved to GCC 13.3 on 2025-06-26 and resolves to 15.3 today, the
  compiler conda-forge's `bmad` 20261023.0 package and the Linux CI job build with. Both trees were
  built clean against Bmad 20261023-0, 3 min 27 s for debug and 5 min 30 s for production. The
  keystone against the new toolchain reproduces all 11 tiers to every printed digit, and 39 of the
  704 rows of `docs/generated/validation-measured.md` moved at their fifth digit, every one inside
  its bound. At full precision 77 of the 520 numeric checks moved, the largest by 4.8e-2 of its
  bound, the keep-mode moments at 1.0e-11 against 1.0e-10, and the lockstep and device levels by at
  most 1e-2 of theirs. One production tier moved by 5.6e-7 of itself, below its seventh digit. In
  `examples/measured.tsv` the exit powers hold their printed digits, and 28 rows moved. The
  saturation position of eleven decks flipped by one record where the power curve is flat at its
  peak, the bunching read at that record moved with it, and two rows moved in their last digit.
  `util/conda_compile` puts the environment's bin first on PATH and refuses a `gfortran` found
  anywhere else. `conda activate` leaves another environment's bin ahead when the invoking shell put
  it there, and the compiler packages no longer export `FC`, `CC` and `CXX` on activation, which had
  hidden that. On macOS the script sets `CC`, `CXX` and `OBJCXX` to the environment's clang by path.
  `dist_source_me` names `gcc` and `g++`, the environment carries no `g++`, and the Metal backend
  had compiled as the stub under the `g++` the name found outside it. It prints the compiler CMake
  chose, from the newest `CMakeFortranCompiler.cmake` in the project's build tree, beside the line
  `dist_source_me` prints from the PATH's first `gfortran`, which on this machine was MacPorts' and
  never the one that built the binaries. `tests/scripts/vec_audit.sh` puts the compiler's own
  directory first on PATH, since the conda-forge gfortran drives its assembler and linker through
  the clang beside it. The vectorization audit on `docs/performance.md` follows the new compiler's
  report: 47 loops vectorized and 251 not in `fel_track_mod`, where 13.3 gave 45 and 237, and the
  rejection reads `unsupported control flow in loop`. `docs/validation.md` names the toolchain
  beside the machine, and `docs/user-guide.md` says the environment file resolves the compilers of
  the day it is created.
- 2026-10-23 Changed: `lucifer/BMAD_RELEASE` names Bmad 20261023-0, which carries
  bmad-sim/bmad-ecosystem PR 2225. That PR corrects `parser_read_sr_wake` for a `z_long` table that
  sets `smoothing_sigma`. Its smoothing kernel was an exponential ramp rather than a Gaussian, and
  the table's z = 0 entry was not halved before smoothing, so such a table took 13 to 16 percent too
  much energy from the beam. Lucifer applies Bmad's element wakes through the seam, so a user
  lattice with a smoothed table is what the new minimum protects. No lattice under `lucifer/` sets
  `smoothing_sigma`, and PR 2223's change to `track_a_lcavity` reaches no lattice under `lucifer/`
  either, since none holds an lcavity. PR 2204 renumbers `ref_tilt_tot$` and adds
  `dpz_ele_dpz_start$` in `bmad/modules/bmad_struct.f90`, which every Lucifer module compiles
  against, and no Lucifer routine reads either. The keystone against the new release reproduces all
  11 tiers, the 704 checks of `docs/generated/validation-measured.md` and every row of
  `examples/measured.tsv` with no diff, and `docs/generated/sample-output.md` changes only in the
  Bmad version its first line prints. Bmad's regression suite reports 54 passed and 3 skipped, which
  it reported at 20261018-0 too, where `docs/validation.md` had said 53.
- 2026-10-23 Added: `tests/scripts/startup_noise.py` records the provenance of its runs in each JSON
  it writes. That is the Lucifer commit of the source tree, marked + when the tree had uncommitted
  changes, the build the binary's directory names, the genesis4 version from its banner, the
  machine, the backend and the day. Each experiment records its wall time when it ran a deck, and an
  experiment that came whole from the cache keeps the time of the run that made it rather than
  writing 0, which the per-case times did before.
- 2026-10-23 Added: `tests/scripts/report_startup_noise.py` writes
  `docs/generated/startup-noise-measured.md`, the twelve measured tables of the startup-noise page,
  from the committed JSON of each machine, and the page includes each table from that file between
  its markers, with its caption and its label. A provenance table says which commit, build,
  genesis4, backend and day measured each machine's record and how long the run took. The keystone
  regenerates the file beside the four page sets, at no run cost, since the driver runs on demand
  and the record is committed. A record lacking an experiment a table needs refuses to render, since
  an include whose markers are missing brings in the whole file. The page's prose carries no digit
  the tables carry and points at them, and the user guide's Split paragraph points at the
  steady-state example's table in place of four stale numbers.
- 2026-10-23 Changed: the startup-noise record of every machine is re-measured cold on the
  production build of lucifer 631235b, on the device, 59 minutes for Aramis, 36 for the FLASH probe,
  26 for FLASH1 and 54 for LCLS. The committed Aramis record had no tolerance and no cause
  experiment and the three others no tolerance, which the page's tables showed, so those are
  recorded for the first time. Of the numbers both records carry, the floor, beamlet and window
  powers moved below their printed precision. The filter rows moved by what one seed moves over 57 m
  of SASE gain after the even-grid propagator correction. The derived default's mode power at the
  exit on Aramis at 1024 particles reads +86 percent where the record had +102, and at 4096 +22
  percent for +19. The FLASH probe reads +16 for +22 and LCLS at 1024 +15 for +19. The wide-angle
  factors moved the same way, 1670 for 1546 on Aramis. The tolerance sweep's trends are the page's,
  and every saturation point is unmoved. The page's claims hold at every table, read against the new
  values.
- 2026-10-23 Fixed: the deck `startup_noise.py` runs Lucifer on from Genesis4's dumps stated no
  filter. Since the source filter became the default it compared a filtered run against Genesis4's
  unfiltered one, and the agreement read a relative difference of order one. The deck states
  `source_filter = F`, and the agreement reads 1.9e-6 at all three grids again.
- 2026-10-23 Fixed: three statements on the startup-noise page disagreed with its own record. The
  FLASH1 two-row table gave the bunching at 20.4 m as 0.134 and 0.177, a rise of a third. The record
  gives 0.341 and 0.374, a rise of a tenth, which is what the four-machine table and the prose said.
  The FLASH1 excess over the analytic startup power was given as 2.5 to 3.4 at every cell and load,
  where the record gives 1.9 to 3.9 and 17.5 at the finest cell with the lightest load. The
  staircase's increments were given in MW where the record gives 53, 63, 67 and 22 kW per slice.
- 2026-10-23 Changed: `docs/changelog.md` is wrapped at 100 columns, each entry at spaces with its
  two-space continuation indent and no code span split across a line break. Before, 716 of its 1,954
  lines ran past 100. No word moved: the file's whitespace-separated tokens are those of the
  previous version, and its entries unwrapped are byte-identical to the previous version's.
- 2026-10-23 Added: `tests/scripts/check_comments_only.py` reads shell scripts, the `.sh` files and
  a file with no suffix whose shebang names a shell. A comment is a `#` that begins a word outside
  quotes, outside a `${...}` expansion and in a command substitution's own context, and a here
  document's body is code. Under `--base` it also holds the line range each script's `--help` prints
  with `sed -n`, so a header edit cannot change what the help shows.
- 2026-10-23 Changed: the comments of the ten shell scripts are in the register of the Fortran and
  Python comment passes, with every command unchanged by the checker above. The comment lines went
  from 761 to 766, the dates in them from 3 to 0, their semicolons from 3 to 0 and the lines past
  110 columns from 2 to 0. Four statements were wrong against the code. The benchmark and the
  wavefront validation said to build from the bmad-ecosystem root, where the build runs from the
  Lucifer clone's root. The benchmark's `--genesis` default left out the bmad-fel-validate
  environment, and its prerequisites described a binary built from the Genesis repository. Its
  device section said it took a conversion checkout, which the check does not.
- 2026-10-23 Changed: the in-cone startup target of `check_load.py` is 1.3253e5 W per 3 kA slice,
  the startup-noise page's unfiltered deck at 1024 particles on 256 points, rerun by
  `startup_noise.py`'s filter experiment on the production build. The page recorded 1.328e5 W from
  that deck on 2026-09-06, before the even-grid propagator was corrected. The same deck reads
  1.2298e5 W at 4096 particles against the page's 1.23e5 W, and 1.3250e5 W on the device at 1024.
  The entry below on the grid parity check, and the check's own comment, said the target came from
  255 points. It came from 256, the grid the check runs, and what the check reads against it is the
  difference between its Gaussian bunch and the page's flat window.
- 2026-10-23 Fixed: `tests/scripts/example_record.py` looked for a harmonic's exit power under
  `field/<harmonic>/power`, where a harmonic keeps it under `field/<harmonic>/total/power`, so the
  harmonics example's record carried no third-harmonic power. The record gains `exit_power_harm3`,
  4806.9 W, and the example's page shows it. `docs/validation.md` said the third harmonic climbs to
  5.1 kW, and it now points at that page instead of carrying the digit.
- 2026-10-23 Changed: the vectorization audit on `docs/performance.md` follows today's report.
  `fel_track_mod` has 45 loops vectorized and 237 not, where the page said 26 and 158,
  `fel_unaveraged_mod` 19 and 92 against 12 and 33, and `fel_collective_mod` 5 and 50 against 5 and
  49. The reasons' counts moved with them. The table of hot loops names each loop by its routine,
  since all five line numbers had moved, and the RK4 row names `unavg_push_all`, the routine's
  actual name. `tests/scripts/check_beam_format.py`'s two comments on the dump's time resolution
  agree with the file: an arrival of 1.9e-7 s against a slice step of 1.0e-18 s, a ratio of 1.9e11,
  and an ulp of 2.6e-5 of a step. One comment had said 3e10 and 6.5e-6.
- 2026-10-23 Fixed: `run.unaveraged_ramp_periods = 0` ran an unaveraged element with a hard edge,
  while the refusal's message, the struct's comment and the input reference all said 0 keeps the
  default of 2 periods and only the sentinel -1 is a hard edge. Setup now takes the default at 0,
  from one named constant, `fel_ramp_periods_default$`, and the stats file records the value the run
  used. The pre-run block gains an Unaveraged line, printed when the line has an unaveraged element,
  with the substeps a period, the ramp and where the ramp came from. `check_unaveraged.py` holds the
  dark probe at 0 byte-identical in its diag to the probe at the default, which the earlier code
  fails. `check_input_reference.py` reads a struct default written as a named constant as that
  constant's value. No deck in the benchmark or the examples sets 0, so no digit moves.
- 2026-10-23 Fixed: a negative `window.n_wavelength` was derived from the gain as though it were 0.
  The derivation took any value at or below zero, and the two refusals of a value below one in
  `fel_init_mod.f90` run after it and never saw one. Setup now refuses a negative value with the
  value in the message, and derives only at 0. The two later refusals guard a caller that builds the
  beam without running `fel_setup_lattice` first, and their messages say so. `check_load.py` holds
  the refusal of -3.
- 2026-10-23 Changed: the stats module's comments and two dataset descriptions written into every
  stats file, `coords/ct_slice` and `run/slice_spacing`, named the retired `field.window_sample`.
  They name `window.n_wavelength`.
- 2026-10-23 Changed: twelve checks in `check_diagnostics.py`, `check_spontaneous.py`,
  `check_two_polarization.py` and `check_unaveraged.py` were labelled "(1 = yes)" while recording 0
  for yes against a bound of 0.5. Their labels say "(0 = yes)", their values and bounds are
  unchanged, and the generated tables carry the new labels.
- 2026-10-23 Added: a grid parity check in `check_diagnostics.py`, section `diagnostics`. The
  steady-state example's deck runs at its 256 points and at 255 with the cell held, the half width
  scaled by 254/255, and the exit power's relative difference is held at 3e-2, measured 1.1e-2. On
  an even count the axis falls between four cells, so a beam on the axis reads a centred field low
  by dx²/2w² through the bilinear gather, and the deposit returns the same deficit. Every check
  whose reference is an analytic value of a field the beam samples on the grid was run at both
  parities of one cell. The unaveraged planar coupling factor reads 0.74864 at 128 points and
  0.75050 at 127, 2.5e-3 of a 5e-3 tolerance, which is why the probes run on 129. The in-cone
  startup reads 1.382e5 W per 3 kA slice at 256 points and 1.336e5 W at 255 against a target of
  1.33e5 W measured on 255, so the parity is 3.4e-2 of the 0.35 tolerance and most of what the check
  reads. The seed containment reads 0.9999997 at 64 and 63 points, the spontaneous captured fraction
  3.316e-2 at 256 and 3.304e-2 at 255 in a range of 1e-2 to 8e-2, the coherent source's limit
  identity 1.802e-2 at 128 and 1.807e-2 at 127 against 5e-2, and the harmonic one-step deposit
  2.4e-14 at 151 and 2.1e-14 at 150 against 1e-12. The one-step deposit's own power moves by 3.4e-2
  between the parities, as the in-cone power does, while the ratio its check holds does not. The
  decks that hold an odd grid on purpose say why beside their grid line: the harmonic and phasing
  checks and the Genesis reference decks for the comparison against Genesis4, the smoke test's twin
  for the odd-grid path, the unaveraged probes for the axis, and the saturation demo on its page.
- 2026-10-23 Changed: the user guide's account of the Split block says what its bunching is, the
  mean over the window at that record weighted by the live charge of each slice, and that the
  bunching at the mode's peak is not the largest along the line, which the examples' record carries
  as the bunching maximum. The descriptions of `run/power_inside_angle_peak` and
  `field/total/power_inside_angle` and the statistics extension's F12a say the power inside the
  split sums both polarization planes.
- 2026-10-23 Fixed: the power inside the split angle was integrated over the x plane alone while the
  total summed both planes, so on a run with two live planes the whole y plane counted as outside
  the split. `field/total/power_inside_angle`, `run/power_inside_angle_peak` and the Split block now
  integrate both planes within the same angle, a dark plane adds nothing, and on a run with one
  plane nothing moves. On the crossed-undulator example the power outside the split at the exit
  falls from 185.02 W, the y plane's own 185.01 W, to 0.358 W, and the mode peak moves from the
  start to the exit. `check_two_polarization.py` holds the y plane's share outside the split on the
  crossed run, the exit's outside power less the x plane's own at the y set's entrance over the y
  power, at 0.5, measured 0.140 averaged and 0.142 unaveraged. A split taken on one plane reads 1
  there.
- 2026-10-23 Changed: every measured number on the example pages is written by the run that measured
  it. `examples/run_examples.sh` records a fixed set of quantities for every deck it runs, through
  `tests/scripts/example_record.py` from the run's stats file and log, into `examples/measured.tsv`,
  1,219 rows for the 30 decks, which the keystone regenerates and diffs beside the pages. Each
  example's page carries its rows as a table, a column per deck, and the user guide's sample output
  is written from the steady-state example's log. The READMEs carry no digit the record carries and
  point at the table. Of the numbers they quoted from runs, nearly every exit power, saturation
  position, wide-angle ratio and energy change was stale against the current binary, among them
  `steady_state`'s exit at 792.7 MW against 802.0 MW recorded and `migration`'s exit powers at 86.3
  and 123.4 MW against 77.2 and 111.7 MW. The published values the `flash1` and `lcls` pages compare
  with stay as citations, and a number from a run of a variant that is not a deck in the directory
  left with its sentence kept in words.
- 2026-10-23 Fixed: the unaveraged coupling probes of `check_unaveraged.py` ran on a 128-point grid
  since the decks moved to powers of two on 2026-09-09. The probe beam sits on the axis and the
  formula divides by the seed's on-axis envelope, and with an even count the axis falls between four
  cells, so the gather read the Gaussian seed low by dx²/2w0², 3.0e-3 at that grid and waist, and
  charged it to the coupling factor: the planar factor measured 0.74864 against the closed form's
  0.75095 where it had measured 0.75051. The probe pair is back on 129 points, which the CPU takes,
  and the three factors read 0.75051, 0.84803 and 0.21287 again, at 5.9e-4, 5.9e-4 and 7.1e-4 from
  their closed forms. The check's tolerance of 5e-3 let the move pass every keystone, and the
  generated tables now carry the factors to five digits.
- 2026-10-23 Changed: every check script records what each check measured, through
  `tests/scripts/checkrec.py`, beside the line it prints, and the benchmark gathers the records into
  its results file beside the section outcomes. `report_validation.py` renders one table per check
  section from the two builds' records, 22 tables of 699 checks, each under a label
  `val-levels-<section>`, and refuses a check recorded in one build and not the other.
  `validation.md` carries no digit a table records: its prose says what each check is and why and
  points at the table, and fifteen hand-written tables of levels went. Of the digits the page
  carried, 118 were stale against what the scripts measure today, among them the unaveraged coupling
  factors at 3.1e-3 of the closed form where the page said 5.9e-4 and the device's source-filter
  agreement at 1.2e-5 where the page said 1.7e-4. `tests/scripts/report_numbers.py` classifies every
  number on the pages as a default, a standard, a tolerance, a measurement, a setting, a citation or
  a count, with the hand classifications in `tests/number_classes.tsv`, and lists the measured
  numbers no generated page carries yet.
- 2026-10-23 Changed: the twelve documentation pages other than this one and the twenty example
  READMEs carry one line per paragraph and read in Bmad's register. They carry 4,584 sentences at a
  median of 17 words where they carried 3,374 at 21, none over 40 words where 463 were, no prose
  semicolon where there were 26, and no date, since a measurement keeps its machine and
  configuration and this page holds the dates. Every sentence has a subject and a finite verb, where
  about 350 stood as fragments such as "Measured on this input: ..." and "Refused at parse time:
  ...". The opening sentences of the three generated pages, written by their generators, are
  sentences too. Every number, code span, formula, label, link, heading and table cell is as it was,
  by `tests/scripts/check_prose_only.py`, except where a page disagreed with the code. About sixty
  statements did, among them the checks each script runs, the device's source-filter grid, the FEL
  element's refusals, the default window's one-electron rule, the slippage residual under a
  continuation, and the CI job's trigger. Two anchors that MyST could not resolve, each a label
  stacked above another, now resolve. The exit powers quoted on nine example pages date from before
  the decks moved to power-of-two grids and stand until the examples are measured again.
- 2026-10-22 Fixed: `check_unaveraged.py` ran the unaveraged mode with `fp32_check = "freerun"` and
  discarded whether the run was refused, so a run that went ahead passed. The check now requires the
  run to fail with its message, `DOES NOT COVER THE UNAVERAGED MODE`, and fails when it does not, as
  a fragment the program never prints shows.
- 2026-10-22 Changed: the comments and docstrings of the Python checks, the keystone suite, the
  readers, the report generators and the two example scripts say what each block does and why, as
  the Fortran's do. Every tolerance keeps the number that sets it and names the page that holds it.
  How a number was found, when, and what a run cost went, and the one measurement no page held, the
  chicane's slice-floor boundary, is on `validation.md`. About eighty docstrings and comments that
  disagreed with their code now match it, among them the source filter's edge at twice the Nyquist
  frequency, the eleven tiers of `compare_fel.py`, the checks each module docstring lists and the
  tolerances the import check applies. Five argparse descriptions that broke off mid-sentence are
  complete. `check_comments_only.py` compares a Python file as its syntax tree with the docstrings
  removed, and every file's tree is identical to before. The shell scripts are not yet covered.
- 2026-10-22 Fixed: the setup warning for the source filter said the default was measured over
  ratios of 0.3 to 3, the band the warning fires outside. It now says the ratio is outside 0.3 to 3
  and that the default was measured over ratios of 1.14 to 1.86 on four machines, the range
  `startup-noise.md` records. The band is unchanged.
- 2026-10-22 Changed: the comments of every module, the driver, `CMakeLists.txt` and `fel_sincos.c`
  say what each block does and why in short sentences. Every formula, Genesis citation, caveat and
  parameter stays. How a fact was found, when and by whom, which check showed it and what it cost
  went, and a measurement a comment carried is cited by the page that holds it. Eight measurements
  no page held moved to `validation.md` and `performance.md`. 27 routine headers whose first line
  did not repeat the declaration now do, and about thirty comments that disagreed with the code now
  match it, among them the helical polarization (1, +i)/sqrt(2), the source filter's edge at
  lambda/dx and the y component's params in the escaped bank. `tests/scripts/check_comments_only.py`
  proves an edit changed comments only, and the code of every file is identical to before.
- 2026-10-21 Fixed: `run_examples.sh` ran a directory's decks in the shell glob's order, which
  follows the locale's collation, and under `en_US.UTF-8` the import example's
  `lucifer_from_file.in` sorts ahead of `lucifer.in`, whose bunch file it reads. It failed with
  `hdf5_open_file` in every fresh checkout, and passed elsewhere only because a bunch file from an
  earlier run sat in the ignored outputs. Each directory now runs `lucifer.in` first and the rest in
  byte order.
- 2026-10-21 Changed: Lucifer lives in a repository of its own, `ChristopherMayes/lucifer`, carrying
  the history of every commit that built it. It builds against a Bmad checkout that `BMAD_DIR`
  names, at or after the release in `lucifer/BMAD_RELEASE`, where it had been built inside the
  fork's checkout. The repository root holds `LICENSE`, the GPL-3.0 text, a README, and a
  `.gitignore` carrying the rules Bmad's own `.gitignore` gave Lucifer: `debug`, `production`,
  `*.mod`, `*.digested*`, `__pycache__` and `.DS_Store`. Lucifer is licensed GPL-3.0-only, the
  routines transcribed from Genesis 1.3 Version 4 being derivative works of it under the same
  license. The workflows run on `main`, and the documentation is published from this repository.
  Every recorded digit held.
- 2026-10-21 Changed: the Bmad release Lucifer needs is declared in `lucifer/BMAD_RELEASE`, a
  minimum, currently `20261018-0`, where it was a sentence in the user guide that nothing read.
  `lucifer/util/bmad_release_check` compares a checkout's `bmad_version_date` with it, the date and
  the unpadded revision as numbers, since `20261018-10` sorts below `20261018-2` as a string, and
  refuses a checkout below it or a value missing or malformed on either side. The build script runs
  it before it builds anything or touches `util/dist_prefs`, the keystone suite's preflight runs it
  with its self-test, and the Linux CI job runs it on a shallow clone of `bmad-sim/bmad-ecosystem`
  at the declared tag, which it now builds and validates against in place of the checkout it runs
  in. The saturation demo takes its locations from `util/locations.sh`, makes every path absolute
  before it changes directory, takes the MPI launcher beside genesis4 before any on PATH, and has a
  `--show-locations` option that `run_examples.sh` exercises from a directory outside both
  checkouts. Every recorded digit held.
- 2026-10-21 Fixed: `refposition` in the two Genesis4-format field files, `-escaped.fld.h5` and
  `-pulse.fld.h5`, carried the wavefront's `ref_position`, a sum of the optical paths the field had
  been drifted along interludes, where Genesis4 reads `refposition` as the window start and places
  slice `i` at `refposition + (i - 1) * slicespacing`. Genesis4 importing a pulse file beside the
  exported beam, whose `refposition` is 0, would have placed the light metres from the electrons.
  The pulse file now writes 0, the live window's tail, and the escaped file writes the window
  length, the slot just past the head. The escaped file's slices were numbered in the order they
  left, head first, the reverse of Genesis4's order, and are renumbered tail to head at finalize,
  each with its `z_transmit` and `wavefront_params`. The wavefront's field is now `s_position`, the
  beamline position openPMD's `zCoordinate` carries, which the FEL walk sets to its lattice position
  after every piece and the openPMD writer takes from the wavefront rather than an argument.
  Backward slippage with `keep_escaped_field = T` is refused, since a slice transmitted from the
  tail has no place ahead of the window. The diagnostics section checks all of it against Genesis4's
  own import of the pulse file. Every recorded digit held.
- 2026-10-21 Changed: openPMD-beamphysics is a package installed in the validation environment, at
  0.16.3 or later, the first release carrying `Wavefront.from_openpmd` and `write_openpmd`.
  `wavefront/tests/environment.yml` states that minimum and is the one place a version is stated.
  The scripts import whatever that environment holds and print its version and path before any
  section runs. A development version is installed into the environment too. The `--beamphysics` and
  `--pyrepo` options, `OPENPMD_BEAMPHYSICS`, the `PYTHONPATH` the wavefront validation set and the
  sibling-checkout default are gone, and an interpreter without the package is refused with the
  install command. The Linux CI job no longer clones the `openpmd-wavefront-rw` branch, which it
  refused at any tip but one commit and which the merge upstream moved. The same job now passes
  `--build debug` with `--results`, which the benchmark has required since 2026-10-20 and the job
  did not give. Every recorded digit held.
- 2026-10-20 Changed: the harness locations hold under any spelling. The benchmark records the build
  its `--build` option declares, debug or production, which `--results` now requires, where it read
  the flavor off the binary's directory name and wrote `unknown` for a directory named otherwise,
  which the table generator then refused after the whole run. The keystone suite resolves a relative
  `BMAD_DIR`, `LUCIFER_DEBUG_BIN`, `LUCIFER_PRODUCTION_BIN` or `OPENPMD_BEAMPHYSICS` against the
  directory it was started in and hands every job the absolute values, where a relative one passed
  its preflight and failed in the job, which runs from the Lucifer source. A `BMAD_DIR` naming a
  directory with no `util/dist_source_me` is passed over with a note, since `dist_source_me` uses
  that name as a loop variable and leaves it at the checkout's `util/` once sourced. The shell
  scripts take the rule from `util/locations.sh`, which they source, and each makes its executable
  absolute before changing directory.
- 2026-10-20 Changed: Lucifer builds against the Bmad release `20261018-0`, commit `2b4db998d`, the
  first carrying the two Bmad changes it needs, the `fel_method` element attribute and openPMD
  particle patches in beam files, both merged upstream from this branch. The branch's own copies of
  those changes and every other edit to a Bmad file go, upstream's versions taking their place, so
  the branch changes nothing outside `lucifer/` but its two workflows, which GitHub reads at the
  repository root. The FEL element loop reads the switch from `ele%value(fel_method$)` as upstream
  stores it, `fel_h5_mod` writes its rank-4 dataset through the HDF5 Lite API, and
  `convert_genesis.py` marks its patch group with `patchesAreBunches = 1` and pads each extent as
  upstream's writer does, since upstream's reader takes an unmarked patch group as one bunch.
  Lucifer is now built as a Bmad user program, after the distribution, through `Master.cmake`, by
  `lucifer/util/conda_compile`, and the harness takes its four locations, the Lucifer source, the
  Bmad source, and the two binary directories, from the layout or from `BMAD_DIR`,
  `LUCIFER_DEBUG_BIN` and `LUCIFER_PRODUCTION_BIN`, so a Lucifer tree outside the Bmad checkout
  builds and passes the keystone. Every recorded digit held through the merge.
- 2026-09-15 Changed: a particle frame holds the coordinates the selected tracking method produced,
  written through the openPMD path as every dump is, inside an averaged undulator as anywhere else,
  with nothing reconstructed. Period-averaged tracking omits the fast undulator oscillation and
  unaveraged tracking resolves it, and `felMethod` on the frame says which. The `.gc.h5`, its format
  string and its readers are gone, and so are `fel_restore_quiver`, `global%dump_orbit` and
  `beamio.unquiver`: a frame between periods is the map's own state, as a dump between the periods
  of a wiggler split into elements would be, and the statistics file is the cross-check, the
  per-slice bunching from a frame agreeing with its row at 2e-12 with no conversion. `frameFormat`
  moves to `lucifer-frames 3.0` since an interior record's content changed. The location refusal
  keeps its text's fragment and now says a run needs the segment's own state, which no file holds,
  and nothing of momenta or orbits. Files of the earlier layout are unsupported and are regenerated
  when needed.
- 2026-09-15 Changed: everything this program adds to a file of its own now sits under the root
  group `lucifer`, in a subgroup named for its role. `lucifer/frame` carries the frame attributes
  that had been on the file root, 17 of them beside the writer's seven, with `frameFormat` at
  `lucifer-frames 2.0`. `lucifer/field` carries `slippageResidual` on every field file.
  `lucifer/checkpoint` carries the checkpoint's members as they were, with `checkpointFormat` at
  `lucifer-checkpoint 2.0`. openPMD keeps all it governs under `basePath`, so a reader following the
  standard never looks there, and the file root now carries the standard's declarations alone. A
  file is a checkpoint when `lucifer/checkpoint` exists with its string, and for no other reason.
  Every reader takes the new locations and strings and nothing else, the continuation's validations
  unchanged, and `beamio.unquiver` raises at any other `frameFormat` in place of the representation
  argument it took for frames at 1.0. Files of the earlier layout are unsupported and are
  regenerated when needed. No record or value moved: the layouts page shows the attributes leaving
  the root and every dataset line standing.
- 2026-09-15 Added: a generated page, HDF5 file layouts (`doc/generated/layouts.md`), prints the
  hierarchy of eight representative files the program writes: an averaged interior frame's `.gc.h5`
  and its exported `.beam.h5`, an unaveraged interior frame, a frame at an undulator's end and the
  final dump at the zero-length marker after it, the checkpoint pair, a two-polarization field frame
  over three slices of six, and a keep-mode dump with two empty patches. `report_layouts.py` runs
  four decks with the production executable inside the keystone's regeneration test, as its fourth
  generator, and prints every group, dataset, link and attribute with its datatype, shape and value,
  a floating value at six significant figures, dataset values never, and the values of `date` and
  `softwareVersion` left out by name. A moved line on that page is a change to the files to review
  and regenerate, under the rule doc/validation.md states beside the tiers'. The generator ran in
  0.6 s.
- 2026-09-14 Changed: inside an averaged undulator a frame's particles go to
  `<out_root>-<record>.gc.h5`, the coordinates the map evolves in a file of their own with no
  openPMD particle record, and the frame's `.beam.h5` is written there only with
  `global%dump_orbit = T`, its records the orbit `fel_restore_quiver` rebuilds. The reconstruction
  had gone into every interior frame by default, and that put the quiver's phase between a frame and
  its statistics row (4.4e-4 in the bunching until inverted), supplied a device model the averaged
  state does not carry, and left every openPMD reader taking a guiding centre as kinetic had the
  default been the other way. Now a reduction over the `.gc.h5` matches its row to 1.8e-17 with no
  inverse, every `.beam.h5` this program writes is kinetic with no label to say so, and
  `frameFormat` moves to `lucifer-frames 1.1` so a reader can tell a frame of this vintage from one
  written when an interior `.beam.h5` held either representation: `beamio.unquiver` inverts a frame
  at 1.1 and refuses to guess at one at 1.0 unless the caller states its representation.
  `beamio.read_slices` reads a `.gc.h5`. A `.gc.h5` is refused as a starting point by location, in
  that refusal's own text, and as a continuation for the checkpoint it lacks, before either is told
  it is not openPMD.
- 2026-09-14 Added: a frame written inside an undulator is refused as a run's initial beam, on both
  loading paths. Its records are standard and its momenta are the orbit's, and what a run would need
  beside them is the segment's own state, which no file holds. `fel_assert_not_interior_frame` reads
  where the frame says it was written, `sElement` against `elementLength`, and never its momenta:
  the quiver crosses zero twice a period, and the check refuses a frame at that phase, one at the
  crest, and one with the quiver taken back off by the reader's inverse, whose recovery of the chart
  restores no segment state. `beam_file` refuses before it reads the file and
  `beam_init%position_file` before the bunch is sliced, which a steady-state frame of one patch
  reaches. A frame at an element face still initializes a run, its records identical through the
  load but the four that place a beam, a file with no such record is an external bunch and loads as
  before, and a continuation keeps its own refusal on the checkpoint it needs. The flat-namelist
  helper the checks use gains `continuation`.
- 2026-09-14 Added: the quiver an interior frame carries. An openPMD momentum record is the
  instantaneous kinetic momentum, and the averaged map stores the guiding centre, so
  `fel_restore_quiver` restores the quiver to a beam frame written inside an averaged undulator, on
  the writer's own copy: the local vector potential into the momentum, its integral from the
  element's upstream face into the position, and the lag that transverse momentum pays for, every
  term derived in the manual. The device is the ramped one the unaveraged mode models, one envelope
  authority for both (`fel_und_envelope`), so each term vanishes at an element face and the frames a
  continuation reads are untouched. The unaveraged mode is the reference: on a dark undulator
  tracked both ways from one beam, the part of the residual that oscillates with the undulator phase
  is 8e-8 of the quiver planar, 1.6e-5 tilted and 9.5e-5 helical, where a missing sqrt(2) would
  leave 0.29 of it. The reader's inverse returns the guiding centre to 1.1e-20 m planar on a 2.5e-7
  m quiver. A frame gains `sElement`, `elementLength` and `rampPeriods` beside `aw`, `ku`, `tilt`
  and `helical`, so a reader has the device's geometry from the frames alone, and `beamio.unquiver`
  takes the quiver back off a frame with them, leaving a frame the writer did not convert unchanged.
  That inverse returns the guiding centre to 1.1e-20 m on a 2.5e-7 m quiver, taking its pass twice
  so a helical device's roll-off, which moves with the quiver, costs fourth order rather than
  second. The diagnostics check compares the two modes' frames by their centroid momentum, which now
  agree to 3.5e-6 where the old check asserted they differ, and takes the quiver off before reading
  a frame's bunching against the stats row's, which is the guiding centre's: with it left on the two
  are of different quantities and differ by 4.4e-4. `doc/reading-output.md` states the convention
  and drops the recipe it used to give a reader.
- 2026-09-14 Added: checkpoints, and the two loading modes. A dump or element-end frame written at
  an eligible boundary, an element end outside every undulator or the physical end of one with the
  beam in the averaged chart, carries the group `lucifer` on both files: the reference phase and
  every particle's z as the tracker holds them, in the records' order with the ids and slice counts,
  and the position and element the frames were written at, beside the standard openPMD records and
  changing none of them. `global%continuation` declares what `beam_file` and `field_file` are for.
  Off, an initialization as before, except that the slippage residual now starts at zero whatever
  the field file carries, and a group or residual present is reported and ignored. On, a
  continuation: the reader requires the group on both files, its format string, every member, slice
  counts matching the patches, ids in the records' order, each z agreeing with its folded time
  within a billionth of a wavelength, the residual, one position for the pair, and a `track_start`
  opening at the element after the one the checkpoint completed, and refuses anything less before
  tracking, naming the condition. The continuation before an unaveraged segment, which the folded
  records alone carried to 6.5e-8, rebuilds phi0, every z and the residual to the bit before any
  advance and holds at 1.5e-14 in the field, energies and phases equal to the bit, over 82 frames.
  `momentumChart`, added earlier the same day, is withdrawn: it labelled the tracker's internal
  convention onto a standard record whose momenta are kinetic, and the interior-frame refusal now
  rests on the group's absence. The program-structure check loads one checkpoint both ways, refuses
  nine malformed or misplaced continuations, and every restart it runs declares itself. An undulator
  a superimposed element has cut is refused at setup with a message naming the slave, where it was
  called a fieldmap before.
- 2026-09-14 Added: a restart across an unaveraged segment boundary, and a refusal of a restart from
  inside one. A beam file gains `momentumChart`, the chart its momenta are in, `averaged` at an
  element boundary and `quiver` for a frame inside an unaveraged segment, since `felMethod` names
  the element's method and cannot tell the two apart. `fel_read_openpmd_beam` refuses a `quiver`
  file, an absent attribute read as `averaged` for legacy dumps. The program-structure check
  restarts a sandwich line at the segment's end, holding at the floor, 2.6e-12 over 42 frames
  through the trailing averaged segment, and refuses a restart from an interior frame. A restart at
  the boundary before the segment is not yet at the floor: its entry field and beam are
  bit-identical by id, yet it diverges to 6.5e-8 because the phi0 fold rebuilds the reference phase
  at a different magnitude and the segment's gain amplifies the phi0 times epsilon difference. That
  is the fold's cost, recorded as a demonstration and not a relaxed tolerance. Carrying the phase
  and the local lag losslessly is separate work.
- 2026-09-14 Added: a restart across a Bmad short-range element wake holds, on the element and
  through a wake a superimposed marker has split onto a lord. The program-structure check takes both
  sides of the kick, a checkpoint before the wake element and one at its end, reading the passage
  that applies it from the runs as the first frame that departs from a wake-off history. That
  history runs from the same initial state, never from a wake-on dump, and the wake's own effect is
  the scale: it moves the energies by 4.0e-4 and each restart reproduces that to 1.3e-9 of it on the
  element and 3.3e-13 through the lord, ids, populations and membership identical at every frame. A
  continuation that applies the kick twice, or omits it, reproduces 1.00 of the effect and fails.
  Long-range wakes stay refused.
- 2026-09-14 Added: a restart across migration and the chamber wake holds. Each row of the migration
  file gains the smallest distance in phase any examined particle had to a slice boundary at that
  event, the dropped particles included, and the footer prints the escaped energy at full precision.
  The program-structure check runs a beam that migrates and drops through three undulators,
  checkpoints at the first pipe after 1569 moves, and requires every later decision to clear its
  margin by 100 times the phase error the continuation propagated (measured 1.5e9 times and more),
  then exact identity of ids, populations and membership at 62 frames, every later event matched by
  position and moves, and the moves, dropped charge and escaped energy since the checkpoint equal at
  full precision. With the chamber wake on, the loss table in force at the checkpoint is rebuilt
  from the surviving charge and refreshed at every later event, to the digit. A phase shift of 0.9
  of the smallest margin flips no decision and 1.1 of it flips one. Bmad element wakes across a
  restart are not covered.
- 2026-09-13 Changed: no file this program ships references the design repository's numbered
  findings. Seventy-three references stood in twenty-seven files, in routine headers, comments,
  check scripts, the manual pages and this changelog's own entries, and the repository they point at
  is not distributed with this program, so each one dangled for a reader of this tree. Every
  sentence keeps the fact it stated and loses the pointer, three now name `doc/performance.md`,
  which prices the hoist they cited, and past entries here lose the citation while keeping their
  text. The program-structure check walks the shipped tree and fails on a reference, so the decision
  of 2026-08-30 now holds by measurement rather than by habit.

- 2026-09-13 Fixed: a restart started the field's slippage accumulator at zero, so its rotations
  fell on a different schedule from the run it continued, from the first threshold crossing after
  the boundary. No dump carried the residual, and the one restart check ran steady state, where
  slippage is a no-op. Every field file now carries `slippageResidual`, the signed slip in
  fundamental wavelengths not yet rotated, and the reader restores it. A file without it continues
  from zero and says so, and a value whose magnitude reaches `n_wavelength` is refused. The
  program-structure check gains a time-dependent restart across half a slice of residual, held to
  1e-10 and measured 1.8e-12 in the field, with a stripped copy differing by 0.59 at the second step
  after the boundary. No recorded digit moved: the tiers import converted Genesis4 fields, which
  carry no residual and never did.
- 2026-09-13 Changed: the two benchmark passes of a keystone no longer run their tier blocks at the
  same moment. `run_fel_benchmark.sh` takes `--tiers-marker` and `--wait-tiers`, and
  `tests/test_keystone.py` sends the debug pass through the block first while the production pass
  holds at its own and runs its setup meanwhile. Eleven single-thread trackers hold the machine at
  that moment rather than twenty-two. The keystone took 523, 525 and 529 s against 573, 579 and 575
  s on three runs each, the debug block 168 to 172 s against 216 to 225 s, mean CPU 1278 to 1319% of
  1600% against 1210 to 1218%, and peak resident memory 3.4 to 3.5 GB against 4.3 GB. Every printed
  check line and every results row is unchanged, and so are the recorded digits. Giving the
  spontaneous section half the pass's cores was measured and rejected: the section fell to 230 to
  245 s from 326 s and the keystone rose to 626 to 640 s, since the sections of a pass already
  reserve 3984 core-seconds of the 3996 their phase can hold.
- 2026-09-13 Changed: `tests/run_fel_benchmark.sh` runs its check sections several at once after the
  tiers, each in its own directory with its inputs copied in, and prints them afterwards in the
  listed order with their own times. Its `--cpus` is one allocation the sections spend between them,
  handed on to the pools inside the check scripts through `LUCIFER_CPU_BUDGET` (`scripts/pool.py`).
  The two passes' device sections take turns under one lock (`scripts/with_lock.py`). The examples
  section generates its pages into its own directory and compares them with the committed ones, so
  no pass writes into the tree. A section with no record fails the pass by name and leaves no
  results row. The keystone takes 573, 579 and 575 s on three runs against 689 to 696 s, and the
  suite hands the examples two workers.
- 2026-09-13 Changed: `examples/run_examples.sh` runs three example directories at once. A directory
  is the unit, so the import example's second deck still reads the openPMD file its first deck
  wrote. Each deck's return code, elapsed time and exit line are collected in its worker, and the
  table is printed afterwards in the order a one-worker run prints it. A deck that left no outcome
  is printed by name and fails the job, the case a schedule that skipped a directory would otherwise
  pass. The job takes 262 s at three workers against 390 s in sequence, measured alone on 12
  performance cores, and the directory, deck, exit status and exit line columns are identical from
  one worker to six. `--jobs` sets the count, and the keystone passes one: the examples are not its
  critical path, and at three workers they slowed the debug pass from 694 s to 748 s and the
  keystone from 11.6 to 12.5 minutes.
- 2026-09-13 Changed: `doc/validation.md` states what the regenerate-then-diff step catches and what
  it does not, that the Linux CI job (`lucifer-keystone.yml`) is a different check whose green run
  is not a completed keystone, and records the pytest suite's 11.2 to 11.6 minutes as a separate
  observation beside the shell recipe's timings.
- 2026-09-13 Added: the keystone runs as one pytest suite, `lucifer/tests/test_keystone.py`. Its
  session fixture launches the five jobs at once through a thread pool, each from an absolute
  working directory into its own log under a fresh artifact directory, and keeps every outcome, a
  failed launch and a timeout included. Five tests read those outcomes and a sixth regenerates the
  three page sets and requires the Markdown diff to be empty, verifying for itself that all five
  passed first. The five check scripts are unchanged. A retyped recipe had twice launched a
  benchmark from a directory an earlier command had moved into and reported a complete keystone from
  a one-line log. xdist is refused, a job past its hour is killed as a process group, and
  `doc/validation.md` states the invocation.
- 2026-09-13 Changed: a frame written inside an unaveraged segment is carried onto its plane on a
  scratch copy. The carry added the day before diffracted the live record back for the write and
  forward again after it, and the two transform pairs left 5e-15 of the field's rounding in the
  continuing run, measured by an independent review across 48 mixed-line cases with frames on
  against off; no particle moved. The copy leaves the live record untouched, the whole-window frame
  of an averaged element keeps its exact in-place rotation, and the checks hold the final beam and
  field identical to the bit with frames on against off on the mixed line, on the device and the
  CPU, and with two planes.
- 2026-09-13 Fixed: the unaveraged segment carries its field record onto the substep midpoint at
  entry and back onto the plane at exit. The step advances the midpoint field, M(n+1) = D(M(n) +
  2S), which is the symmetric split with the half diffractions merged, and second order only with a
  half-step carry at each end. The record had kept its plane's name and not its plane, so the
  particles worked against a field half a substep from where they stood and every handoff, dump and
  downstream element was handed a field half a substep past its plane: a fixed-grid refinement of a
  diffracting seed converged at first order in the field and the particle energies, found by an
  independent review. With the carries the observed orders between 20 and 40 substeps a period are
  2.8 for the complex field and 4.0 for the particle energies, and 2.1 and 4.0 between 40 and 80. A
  frame written inside the segment is carried back for the write. The carries run on the host for
  the device path too, around its upload and readback, and the device's rows sit where they sat. One
  recorded digit moves, the tier the exit field reaches: `tier1_unavg`, the priced model difference
  against Genesis4, goes from 7.032578e-02 to 6.984497e-02 on the debug tree and from 7.032919e-02
  to 6.984652e-02 on production, inside its level. The mode's ledger levels re-measure at 9.4e-6 for
  the broad seed, 3.7e-6 and 2.4e-6 for the 100 um seed, and 1.5e-4 on the sandwich line's middle
  segment. Every other tier is unmoved.
- 2026-09-13 Fixed: the short-range space-charge solve reports what it cannot do. Its radial grid
  needs a scale, and a slice whose charge sits at one transverse point offers none: with
  `space_charge%rmax` at its default of zero, such a slice crashed the run on a zero cell width. The
  field there has no limit, since the cell volumes go as the cell width squared, and it is not zero
  either, since particles at one transverse point and different ponderomotive phases push each other
  and only a lone particle feels nothing. The solve refuses at the slice, naming `rmax`, and the
  refusal now travels out through `fel_advance` and the interlude advance to the walk, so the run
  stops rather than integrating from a force it did not compute. A slice with no charge returns zero
  before a grid is built. `space_charge%ngrid` below two and `space_charge%nphi` below zero each ran
  and returned an exact zero with nothing said, a deck asking for space charge and getting none;
  both are refused at setup with `nz` and `rmax`, whose domains are checked with them. The check
  holds all five states: no charge and a lone particle take exactly zero from the solve, a colocated
  pair opens a 1.1e6 eV spread with its mean a percent of that, and the three refusals fire.
- 2026-09-12 Fixed: the long-range space-charge term keeps the field of a slice of vanishing width.
  Its kernel, (1 - |d|/sqrt(d^2 + A)) / A over the boosted separation d and the source slice's
  transverse area A, has the finite limit 1 / 2 d^2 as A goes to zero, where the whole term becomes
  the point charge's own q / 4 pi eps0 d^2. Written with the subtraction it loses every digit once A
  is small against d^2 and divides by a zero A, and a guard assigned a square metre of area in that
  case, so a slice whose charge sits at one transverse point radiated orders too little. Migration
  reaches that state by moving particles out of a slice until one is left. The kernel is now
  evaluated as 1 / (sqrt(d^2+A) (sqrt(d^2+A) + |d|)), and the self term and a slice with no charge
  are skipped before it is formed rather than multiplied by zero after. The check leaves one
  particle in a slice and holds its field on the three nearest slices to the closed form at 9.9e-4,
  where the old form reads 9.5e-1. No recorded digit moved: every harness slice is populated and
  wide, where the two forms agree to rounding.
- 2026-09-12 Fixed: the short-range space-charge solve centers on the slice's charge-weighted
  centroid. Its radial bins and azimuthal basis came from an unweighted mean of the particle
  positions where every source term it carries is charge weighted, so two descriptions of one
  physical beam gave different fields: replacing a particle by sixteen colocated copies of a
  sixteenth its charge moved the unweighted centroid and changed the field at every point, worth
  2.1e-5 of the diagnostics on a seeded segment. Genesis gives every macroparticle the same charge
  and does not distinguish the two means; this port's weights differ within a slice, through a
  loaded beam's own charges, a beamlet's copies and migration. A slice carrying no charge keeps the
  origin at zero, where it has no source either. The check splits one particle sixteen ways and
  holds every physical diagnostic at 1.4e-14, with the space-charge-off and all-particle-split
  controls that pass either way. No recorded digit moved: every harness deck loads equal weights
  within a slice, where the two means agree exactly.
- 2026-09-12 Added: the Metal backend runs the unaveraged mode with two live polarization planes.
  The kernels were written to the mode's scalar fold when the device took that mode, so the kick
  read one plane and filled one source, and the combination was refused at setup. The mode needs no
  polarization vector: the kick now gathers both planes with the same four weights, works each real
  kinetic momentum against its own component, and fills a source plane for each, and each plane
  meets the diffraction with its own source. On the crossed line every twin row sits inside the
  one-plane ceilings, the x plane agrees with the CPU at 2.0e-4 in the production role and the y
  plane, which carries 1.3e-4 of it, at 3.0e-2 of its own value. The seeded handedness control runs
  on the device too: the pair (1, +i) reproduces the scalar seed's energy modulation at 1.8e-7 and
  the pair (1, -i) leaves 1.0e-3 of it, the CPU's own residue. The transform pair costs the set what
  it costs one plane, 1.3e-7 a pair, and the second plane costs 18% of device time and 14% of the
  walk on the same deck.
- 2026-09-12 Fixed: the unaveraged substep lands the source on the record the kick read and
  diffracts the pair together, E' = D(E + 2S). The source was added after the diffraction, so the
  beam paid the cross term against E while the record gained it against DE, a first-order splitting
  error the broad-seed ledger check could not see: a 100 um seed left 1.2 percent of the
  field-energy turnover in the ledger at 20 substeps a period and half that at 40. The same order
  runs on the CPU, in the FP32 twin and in the device's solve, whose first pass now lands the
  fixed-point source as it reads. The 100 um seed closes at 3.5e-6 and 2.1e-6 at 20 and 40 substeps
  a period, the broad seed at 3.7e-6 where it closed at 1.0e-5, and the sandwich line's middle
  segment at 1.3e-4 where it closed at 3.3e-4. One recorded digit moves, and it is the one the
  scheme reaches: `tier1_unavg`, the priced model difference against Genesis4 that the final-field
  phase dominates, goes from 6.934613e-02 to 7.032578e-02 on the debug tree and from 6.934017e-02 to
  7.032919e-02 on production, inside its level. Every other tier is unmoved, and the device's
  unaveraged rows sit where they sat.
- 2026-09-12 Fixed: the averaged helical element couples to the circular polarization its electrons
  radiate. Its polarization vector was (1, -i)/sqrt2, the counter-rotating pair in this code's
  convention, where the unaveraged mode's Lorentz force selects (1, +i)/sqrt2 with no vector at all:
  the helical potential turns the velocity counterclockwise along s, as Bmad's helical_model field
  does, and with a component's physical field Re[-i E e^(i Psi)] and the carrier decreasing in time
  that is the pair that rotates with the electron. A circular seed that drove the averaged element
  left the unaveraged one unmodulated, and a mixed two-plane helical line radiated its elements into
  opposite polarizations. The vector is (1, +i)/sqrt2, the manual's statement of the helical scalar
  field is corrected with it, and the check drives both modes with seeds of both handedness: the
  co-rotating pair reproduces the scalar seed's energy modulation at 1e-6 and the counter-rotating
  pair leaves it below 1e-2 of that.
- 2026-09-12 Fixed: a field imported with both polarization planes sets the run to two planes. The
  state was decided at lattice setup from the seed's polarization and the elements' tilts, and a
  file carrying Ey under a deck that stated no seed polarization left it at one plane: the stats and
  the device allocated one, and the first record wrote past it, an array bound in the debug build
  and a bus error in the production one, on a valid restart from this program's own dump. An
  imported field now decides its planes, the refusals that depend on the state are made again after
  the import, and the check restarts a y-seeded helical run with and without the seed's polarization
  and holds the two byte identical.
- 2026-09-12 Fixed: a displaced element gives its `z_offset` phase back before the migration at its
  last step. Migration reads each particle's phase against its slice's window, and the assignment
  was made while the displaced phase was still applied and undone after: at a full carrier turn of
  offset every particle moved one slice, an eighth of the charge fell off the window, and the
  survivors sat outside their new slices, on the CPU and the device alike, with the run reporting
  success. The check runs offset on and off against migration on and off and holds every particle
  kept and inside its window, with the offset run's phases against the zero-offset run's at 1e-9
  rad.
- 2026-09-12 Fixed: the device's slippage counts a harmonic's escaped energy in full. The device
  routine formed the transmitted slice's light time from the member's wavelength alone, where
  `sample` counts fundamental wavelengths, so a third harmonic's escaped energy came out a third of
  what left the record; the CPU routine carried the harmonic factor and the device's did not. The
  surviving field and the window power were right, and nothing the averaged path writes read the
  value. The routine takes the harmonic number as the CPU's does, the footer now states the escaped
  energy per member, and the check holds the device's to the CPU's on the time-dependent harmonic
  deck, the third harmonic at 1.2e-5.
- 2026-09-12 Fixed: a field file's `y` component must be shaped as its `x` is. The reader allocated
  both buffers from `x` and read `y` into one of them with no bound, so a `y` twice as wide wrote
  past the buffer's end: the debug build stopped on the trap and the production build reported
  success and wrote a `y` of `x`'s shape. The reader now refuses a `y` shaped unlike `x`, naming
  both shapes, before anything is read.
- 2026-09-12 Fixed: the source filter acts on an imported field whether or not the deck repeats the
  grid. The conversion from the filter's angle to a cutoff in grid units came from the deck's grid
  keys, which a deck that imports its field need not state, and the cutoff was then infinite: every
  mode passed while the header named the angle asked for, and angles of 1e-6 and 1e-5 rad gave
  identical fields. The conversion comes from the field's own spacing on the import path, and the
  check holds a deck without the grid keys to one with them at 1e-9.
- 2026-09-12 Fixed: the field reader applies `unitSI` and `gridUnitSI`. Samples and spacing were
  taken as written whatever the factors beside them said, so a file stating its samples at
  `unitSI = 0.5` loaded four times the power. Both factors are applied and must be positive, and a
  file without them is refused, since openPMD requires them.
- 2026-09-12 Fixed: space charge on a Bmad-seam interlude is refused rather than tracked with
  nothing applied. The seam tracks one slice's bunch at a time through `track1_bunch`, whose own
  space-charge and CSR paths want the centroid orbit of the whole beam, and without it Bmad printed
  that the centroid must be supplied and returned the bunch untracked with no error set: a 0.1 m
  drift carrying `space_charge_method = slice` under the master switch left every position and
  momentum record unchanged, and the run reported success. Setup now refuses an interlude element
  with a space-charge or CSR method under the master switch and the `bmad` interlude model, and
  names why. The transcribed Genesis interlude still applies the slice solve itself.
- 2026-09-12 Fixed: the chamber wake follows a migration stride that only drops. The recompute keyed
  on particles moved between slices, and a stride that dropped charge off the window's ends and
  moved nothing left the wake computed from charge no longer there: on an eight-slice window losing
  its head slice, the next 0.1 m at a 10 um chamber radius lost 12.7 keV more than a restart from
  the same state. The recompute now keys on moves or drops, and the check builds a drop-only stride
  and holds one refreshed block per stride.
- 2026-09-12 Fixed: a field frame cut to a slice range keeps its longitudinal origin. The writer put
  zero in `gridGlobalOffset` along z whatever the range, so a frame of slices 4 to 6 started at 0 m
  where the whole window's would have put those slices at 3e-10 m, and a standard reader placed the
  cut field and the cut beam apart. The mesh now starts at the first slice's z, and the check holds
  it there against the whole window's frame.
- 2026-09-12 Fixed: a zero-length element that can act is tracked. The walk skipped every
  zero-length element without a wake that could act, and a thin kicker, a multipole, a patch or a
  zero-length cavity went with the markers: an hkicker of zero length and kick 1e-5 rad left the
  beam exactly as a kicker with no kick did, and the run reported success. The skip is now
  `fel_element_inert`, which keeps only what Bmad tracks as the identity, a marker, drift, pipe,
  instrument or monitor with no kick, no multipole, no aperture and no acting wake. The check holds
  the zero-length kicker to the same kick through a kicker of 1e-6 m at 1e-3.
- 2026-09-12 Fixed: with `bmad_com%sr_wakes_on` off, a wake-carrying element and
  `global%interlude_ds_step` stopped the run at the stats writer with more records than the
  precomputed count. The walk dropped the wake with the switch and cut the element, and the setup's
  record-count precompute resolved the wake without the switch and counted the element whole. Both
  now read `fel_interlude_wake` in `fel_struct`, the one authority for which element's wake acts,
  and the check cuts a wake-carrying pipe with the switch off.
- 2026-09-12 Fixed: a frame's particle records say where the frame is. The beam writer initialized
  every particle at the containing element's upstream face, so a frame taken inside an element
  carried the element's start in `sPosition` and its entry time in `timeOffset` while the file's own
  attributes and the iteration's `time` said the frame's position: 0.045 m against 0.145 m, and a
  reference time behind by the light travel time through 0.1 m. The element-end and final dumps had
  the same face: a dump written at an element's end placed its particles at that element's start.
  The writers now take the position the beam is at, and the particle `sPosition` and `timeOffset`
  land on the file's attributes at 1e-12 m and 1e-18 s on every frame of the check's series. The
  initial dump, at the first element's upstream face, is unchanged.
- 2026-09-11 Added: the run header projects what the device's FP32 transform pair will cost a deck.
  The pair loses about 0.17 of an FP32 quantum of the field's energy a butterfly stage, in one
  direction, and how much a deck loses is set by how often the pair runs, once a record step in an
  averaged element and nsub times in an unaveraged one. The header counts the pairs a field record
  sees over the line and states the projected loss, 6.5e-4 on the one-segment unaveraged deck and
  1.1e-5 on the averaged one. The check holds the count to the deck's and the projection within a
  factor of two of what the same run measured.
- 2026-09-11 Added: the frame series with the device resident in the unaveraged mode is checked.
  That combination became supported when the Metal backend took that mode and nothing in the harness
  held it, which is the shape a producer and a consumer written to the same feature take when
  neither is exercised. A device run writes the same nine beam and nine field frames the CPU run
  writes at the same s exactly, a frame taken inside the segment names its chart through felMethod,
  and its mean px carries the undulator quiver at 4.2e5 eV/c where the averaged chart sits near 1e2.
  The comparison is the mean and not the spread, an rms being blind to the common offset the quiver
  is, and the device's mean tracks the CPU's to 1.9e-7.

- 2026-09-10 Added: global%interlude_ds_step cuts an interlude element into pieces, so statistics
  rows and openPMD frames land along a drift or a quadrupole the way they already land along a
  wiggler. A frame series had particles through an undulator and one frame through the break after
  it, and no comb setting changed that. comb_ds_save is the selecting half of Tao's comb,
  save_a_bunch_step's, which chooses among the positions a tracker already reaches. Tao's beam-track
  loop carries a second half that cuts an element the tracker would otherwise cross in one map, and
  this is it. An FEL element reaches one position per ds_step, so the comb was already fine-grained
  inside a wiggler. An interlude was one track1_bunch call over the whole element, so it reached one
  position, at its end.

  Each piece tracks the beam through its own sliced element, drifts the field by its own length,
  advances the common phase over it and takes its share of the element's slippage, which is an
  accumulator in whole slices and therefore sums to the element's own. The pieces come from Bmad's
  element_slice_iterator, the routine Tao's comb uses, so an element's fringes stay at its ends
  rather than appearing at every cut. On a wiggler, quadrupole, pipe, wiggler line a cut run's exit
  power agrees with the whole-element run's at 1.2e-13 and its exit sigma_x at 6.0e-16. Zero, the
  default, tracks the element whole: a deck naming zero reproduces a deck that never names it byte
  for byte in the diag stream and on every array of the statistics file but the input echo and the
  timestamp, which is what leaves the recorded tier digits alone.

  Two configurations decline the cut, both in the shape Tao declines where CSR or space charge would
  see one. An element carrying a Bmad short-range wake is tracked whole, that wake being a
  once-per-passage kick of the element's length. interlude_model = "genesis" refuses the setting,
  that model being a transcription whose step is Genesis's own element. The chamber wake needs no
  refusal: it is an energy loss proportional to the length applied additively in gamma, so the
  pieces sum to the element's kick.

  The price is the field's drift rather than the beam's tracking, since a piece drifts every slice
  of the window where it tracks one bunch per slice. On 32 slices of 512 macroparticles at ngrid 128
  the walk goes from 0.285 s whole to 0.325 s at ten pieces an element and 0.427 s at thirty, and
  the drift goes from 1.3 percent of the walk to 24 percent while the FEL step is unmoved.
  doc/performance.md carries the table.

- 2026-09-10 Changed: doc/input-reference.md said comb_ds_save carries Bmad's
  bunch_track_struct%ds_save name and semantics. It carries the selecting half of them. The entry
  now says which half and points at interlude_ds_step for the other, and says what the setting does
  and does not do inside an interlude.

- 2026-09-10 Added: the Metal backend runs the unaveraged mode. device = "metal" refused that mode
  until now, so the only way to resolve the undulator quiver was the CPU path, whose parallelism is
  over slices and gives a steady-state deck one core of twelve. Three kernels are the mode's own,
  the quiver-resolving Strang push, the radiation kick with its deposit from the resolved motion,
  and the ledger's spontaneous reduction. The rest of a substep is the kernels the averaged path
  already had: the four-pass solve, the accumulator's clear and the fixed-point scatter. On one
  Aramis segment the device runs 9.0x a twelve-thread CPU at 32 slices of 512 particles and 10.6x at
  4096, and 10.1x and 27.7x on a single slice where the CPU has no parallelism to use. The backend
  is busy for three quarters to nine tenths of the walk, so the mode is device-bound.

  The lag rides the 64-bit tick accumulator rather than a single-precision residual. dtau/ds depends
  on gamma, ux and uy alone, so the push integrates it from zero over a substep and adds the
  increment exactly, and no arithmetic differences the increment against a lag that grew. The phase
  row reads 3.4e-6 rad against the CPU twin's 9.9e-6 and the phasor row 6.5e-8 against 7.7e-8. The
  three per-substep quantities that do not depend on the particle are built in FP64 on the host and
  uploaded once a substep: the envelope and the undulator phase at the four RK stage positions, the
  optical carrier's base rotator, and the propagator at the substep.

  The instrument judges it. The device takes the twin's role in the unaveraged lockstep, the nine
  rows land inside recorded ceilings on a steady deck and an 8-slice window, the FP64 diag and
  ledger are byte identical with the twin on against off, and the mutation takes the phase row from
  3.4e-6 to 9.8e-5 and the field row from 6.4e-6 to 7.7e-4. Two device runs of one unaveraged deck
  agree on their diag and ledger bit for bit at 4 threads against 8: the deposit accumulates in
  fixed point and the ledger's spontaneous term reduces with one threadgroup owning one slot and no
  atomic at all. Two live polarizations inside the mode is refused, which the CPU carries and the
  device does not.

  One measurement sets those ceilings and it predates the mode. An FP32 forward transform,
  propagator multiply and inverse transform lose about 1.3e-7 of the field's energy every time they
  run, systematically, where the FP64 pair drifts 1.6e-12 over 5340 applications. The averaged mode
  runs the pair once a record step and a 12-segment line loses 1.4e-4 of the field energy, under
  every ceiling it records. This mode runs it nsub times, so an 89-step segment of 60 substeps loses
  7.2e-4, which is the whole of a weakly seeded deck's 1.7e-3 exit-power divergence from the CPU.
  The unaveraged energy ledger therefore does not close on the device at the 4.2e-6 of turnover it
  closes at on the CPU, and doc/validation.md says so with the numbers.

- 2026-09-10 Fixed: the device deposit's residual-coarsening mutation hook returned its argument
  unchanged. The step was written as fabs(d) * 3.05175781e-5, a fixed fraction of the value, and
  that constant is exactly 2^-15, so d/step is exactly 32768 for every d and rounding it to the
  nearest integer is the identity. The Fortran it transcribes uses 256 * spacing(d), whose step
  comes from the exponent alone and really quantizes. check_device's mutation assertions passed
  throughout on the other hook, the coarsening of the uploaded phase accumulator, which covers the
  lockstep path but not freerun's deposit. The shader now takes the step from frexp and ldexp. The
  mutated levels move further than they did and the straight levels are unchanged.

- 2026-09-10 Added: the unaveraged twin carries a ledger row and a field row, and the stream's
  source and field columns hold them. The ledger row is the energy the twin's own kicks took from
  the beam against the FP64 step's, scaled by the energy the step moved rather than by the energy it
  netted. Over a record step the gains and the losses very nearly cancel, so the net is a small
  difference of large exchanges, and against it the ratio reaches 3, which says something about the
  cancellation and nothing about precision. Scaled by the turnover the row reads 1.56e-5. The field
  row is the twin's own single-precision record, advanced on every substep by a single-precision
  transform pair against a rounded propagator with the step's source added, compared with the FP64
  field in the L2 norm. Sixty substeps stand behind one row on the benchmark segment and it reads
  6.0e-6. check_unaveraged holds the two under 1e-4 and 5e-5, and doc/validation.md carries the
  levels beside the six that were already there.

  The field row runs the single-precision transform inside the slice loop, so fel_fp32_mod's FFTW
  plan cache moved from routine-local save variables to module scope under threadprivate, with a
  warm-up that fills every thread's cache before the loops start. That is wavefront_mod's
  arrangement and its reason: the axis of parallelism is the slice and not the transform, and FFTW's
  new-array execute rule makes a plan on a differently aligned array undefined, so each thread owns
  its plans and its aligned buffer. The build holds a named lock, the planner and the allocator
  carrying global state where the executor carries none. Four threads planning at once segfault
  inside the library, and a single-threaded run never shows it.

  The instrument is 1.75 times the walk of the same run without it on that segment, 6.1 s against
  3.5 s at one slice, which doc/performance.md records. Nothing in a production run turns it on.

- 2026-09-10 Added: the unaveraged advance has a single-precision twin, so fp32_check no longer
  refuses that mode. Apple GPUs carry no FP64 and this tree's rule is that a single-precision form
  of an advance exists with its divergence from FP64 measured before a kernel is written for it. The
  averaged advance has had one since fel_fp32_mod; the unaveraged advance had none, so nothing could
  have judged a device port of it.

  The twin advances every substep of a record step from the state that step received and is compared
  where the record step ends, a substep being internal to the integrator where a record step is
  where the FP64 path and a port would synchronize. Four quantities single precision destroys there,
  each measured on a real mid-segment state: the slippage rate gamma/u_s - 1/beta0, whose two terms
  are both one to within 1.3e-8 and whose difference is 0.016 of the quantum of one, so the naive
  form returns exactly zero and the slippage disappears; gamma, whose per-substep change is a
  thousandth of its quantum; the lag, resolved at 4.4e5 quanta on one slice and 0.84 on a 351-slice
  window; and the phase carried whole, at 2.7e-5 rad by a segment's end. The replacements are the
  offset charts the averaged twin already uses, a base phase held in FP64 one number a slice a
  substep, and for the slippage the exact identity that moves the cancellation into a difference of
  two small like quantities. u_s needs no reformulation, which measurement settled against
  expectation: the terms it loses are 6.7e-9 of the result.

  Two are mutation records rather than arguments. The naive slippage takes the phase row from 9.9e-6
  rad to 1.7 rad, which is comparable to pi and leaves the bunching phase meaningless, and an
  absolute gamma takes the energy row from 2.1e-6 to 2.0e-4. check_unaveraged asserts five rows, the
  guard on the lag residual, and that the FP64 diag and ledger are byte identical with the twin on
  against off. The field is not reached: this mode diffracts sixty times a record step where the
  averaged one diffracts once, so its single-precision field accumulation is a separate quantity and
  the stream's source and field columns are zero in the mode to say so. freerun stays refused, that
  mode compounding a state this twin does not carry.

- 2026-09-09 Fixed: an unaveraged run can write a frame series. global%dump_at_comb died at the
  first comb position inside a segment, so the mode could produce no particle frames at all and
  dump_at_comb = F was the only way to finish, which writes the final beam and nothing else. The
  chart assertion sat at the top of fel_slice_to_bunch, which converts a slice into a Bmad bunch,
  and quiver_in_px is true for the whole interior of an unaveraged segment. That refused every
  caller, the frame writer among them.

  The conversion is the same six numbers whichever chart the beam is in, so the assertion belongs to
  what the caller does next rather than to the conversion. A caller handing the bunch to Bmad's
  tracking needs the averaged convention and gets the refusal by default. The frame writer states
  that its file names the chart, since fel_frame_attributes writes felMethod beside the element and
  the undulator, and is allowed the chart the beam is in. The beam dump of fel_dump_beam writes no
  felMethod and keeps the refusal, which costs nothing: dump_beam_at resolves through Bmad's locator
  and lands on element boundaries, where the ramps have handed back the averaged convention.

  Measured on the one-segment unaveraged example at a 0.5 m comb: nine frames where there were none,
  each carrying felMethod Unaveraged, and the quiver is in them. The mean px swings over 2.9e5,
  -5.4e4, -3.6e5 and -4.2e5 eV/c across successive frames, which is the aw/gamma amplitude of 4.3e5
  the chart implies, where the averaged run holds -6.5e2 throughout. The rms is unmoved at 1.46e4
  either way, the quiver being a common offset at a position along the undulator rather than a
  spread.

- 2026-09-09 Fixed: the device deposit's overflow bound is now checked where it was assumed, and its
  clear costs a quarter of what it did. The bound took the reference gamma over a fixed floor, where
  a contribution carries w/gamma and so needs the lowest gamma the run will ever deposit at: setup
  measures that over the loaded beam, every readback checks the beam has not fallen under an eighth
  of it, and a particle that has refuses the run. The roll-off took the box half width with no axis
  offset and no rotation, where the kernel offsets and rotates before forming it, which was short by
  up to four and a half in the roll-off term. And the scale is now required to be finite and normal
  in the kernel's single precision: the headroom refusal beside it cannot see that, the scale being
  chosen against the same bound the headroom is measured against, so a bound below about 5e-20 V/m
  or above 4e56 would have deposited through an infinity while the headroom read a healthy 37 bits.
  No deck reaches either edge, the tested ones sitting thirty orders inside the nearer.

  What the quantum costs is now measured. global%device_dep_mutate shifts the scale by whole bits
  and moves nothing else, so the source row's composition can be read off: on the cancelling-phase
  deck it is 1.4673e-05 at the derived scale and the same to every digit with the quantum sixteen
  million times coarser, first moves at 26 bits coarser and reaches 1.05x at 29, one short of the
  refusal. The level the precision cases record is therefore phase and FP32 arithmetic, not
  quantization.

  The clear writes four words a thread where it wrote one. It is a memory fill, it was the largest
  single pass on a many-slice window at 0.0863 s of 0.328 s busy, and widening the store halves it.
  The same widening on the float deposit is worth nothing, 0.99x and 1.01x, since that clear writes
  half the words and was never the bottleneck, so the saving belongs to the fixed point's own bytes.
  On a 96-slice window at ngrid 256 the deposit's price falls from 1.17x to 1.09x of the float walk
  at 1024 particles a slice and from 1.31x to 1.11x at 8192, measured six pairs alternating between
  the two builds. Output is unchanged: two runs still agree on all 127 arrays and every recorded
  precision level holds to its printed digits.

  The gamma the bound assumes is checked in the kernel rather than at a readback. A readback sees an
  element's last step, so a particle can cross the floor and return before anything looks, and a
  breach found there is found after that element's deposits have used the bound. The kernel tests
  every particle before its contribution is converted, drops one that fails, and records a fault the
  host reads at the next drain and stops the run on, ahead of any stats row or dump drawn from the
  step. It costs nothing the walk can resolve. Guarding there also covers the twin, which is never
  resident and whose readback a host check never reaches.

- 2026-09-09 Fixed: the field solver's transverse propagator carried the wrong wavenumbers on an
  even grid. The table was built as an offset index, which lands on whole multiples of the
  fundamental only when the point count is odd. On an even count every mode was propagated half a
  step out and the constant mode at half a step rather than at zero, an error that grows with the
  mode. The kernel now builds the wavenumbers the transform carries. On an odd grid the two tables
  are the same one, so the change is bit-identical there, verified by building both and running one
  deck in one directory, and all eleven tier digits are unmoved. On an even grid it is a correction
  of 1.4e-1 peak normalized on the 57 m line at 256 points. Genesis4 builds the same table the same
  way, so the transcription was faithful and the defect is upstream, and the two codes agreed with
  each other at 1.4e-6 on an even grid while both were wrong. What found it was the tier comparing
  the Bmad seam against the transcribed interlude, the seam moving the field with wavefront_drift,
  whose wavenumbers were right at both parities.

- 2026-09-09 Changed: every deck in the tests and examples runs a power-of-two transverse grid, and
  the derived count rounds up to one instead of only doing so for the device. A deck now runs on the
  CPU and on the Metal field solver unchanged: the LCLS example at 300 slices of 4096 macroparticles
  and grid 128 lands at 7.407 TW against 7.404 TW on exit power, a relative 4.1e-4 inside the
  device's 5.1e-4 band, where before it derived 127 points on the CPU and 128 on the device and the
  two could not be compared. Six replacements in check_device that existed only to patch an odd deck
  to an even one are gone with it. The cost is CPU time and it is priced in doc/performance.md: 256
  points take 1.17x the walk of 255 on the Aramis line, FFTW taking 3 x 5 x 17 better than it takes
  2^8. Four places hold an odd grid on purpose and say why, the five Genesis reference decks, the
  harmonic and phasing checks, the saturation demo, and the smoke test with its namelist twin, which
  keeps the odd-grid path under test.

- 2026-09-09 Fixed: two device runs of one deck now agree bit for bit. The source deposit
  accumulated with atomic float adds, four corners a macroparticle and two a corner, and float
  addition is neither associative nor commutative, so the order threads reached a cell set the bits.
  On the time-dependent window with shot noise, 54 of the 127 arrays of the statistics file differed
  between two runs, the field power by 2.0e-7 and the exit power by 1.6e-8. That sat far inside the
  5.1e-4 band against the CPU and was never an accuracy problem, but it cost every device output the
  right to be compared exactly, and check_device measured the migration no-op against the device's
  own spread between two identical runs for want of one.

  The deposit accumulates in fixed point instead. Integers do not depend on arrival order, so the
  answer does not either. Sixty-four bits are carried as two 32-bit words because this hardware has
  no 64-bit atomic of any kind, atomic_ulong existing as a type with store, load, fetch_add,
  fetch_min, fetch_or and compare_exchange all invalid for it: every low addend is unsigned, so the
  number of carries is a property of the sum rather than of the order. Thirty-two bits were tried
  and rejected on measurement, a scale that keeps the worst case inside an int leaving a quantum
  that loses to the float accumulation by a factor of seven where sixty-four bits beat it by the
  same factor. The scale is a power of two, so it and its reciprocal are exact and the conversion
  costs one rounding where the float deposit paid one per contribution. It is bounded by every
  macroparticle in one cell in phase at a gamma floored an eighth of the reference. The run's charge
  gives the bound at setup, the element's source scale and the grid's roll-off complete it at the
  first step, and the run prints the scale with its origin and its headroom there: 2^24 ticks per
  volt per metre against a bound of 2.7e11 V/m on the Aramis segment, the quantum 37 bits below the
  FP32 spacing of that bound. A headroom too small to beat the float accumulation refuses the run
  before anything converts.

  The conversion adds no dispatch: it rides the first of the filter's four source passes with the
  filter on, and the solve's last pass when it is off, since nothing transforms the source then. The
  instrument's source readback decodes the accumulator for the same reason. Accuracy is unchanged,
  measured against the CPU's FP64 deposit on cancelling phases, unequal weights, charge in few cells
  and the largest load: 1.46e-5, 1.46e-5, 6.95e-6 and 2.51e-6 against the float deposit's 1.46e-5,
  1.47e-5, 6.89e-6 and 2.51e-6. The cost depends on how much of a walk the backend holds. On a
  single slice, where the host's dispatch dominates, it is a quarter to a third more device time and
  six to seven percent more wall clock. On a 96-slice window at ngrid 256, where the backend is busy
  for about 68 percent of the walk, it is a quarter to two fifths more device time and 17 to 31
  percent more wall clock. Both are in doc/performance.md, with the per-pass table repeated after
  the change: the clear and the deposit carry all of it and every other pass is unmoved.
  check_device gained the two-run comparison over every array, on both filter settings, and its
  no-op check is equality with its floor deleted.

- 2026-09-09 Added: global%device_timing times each pass of a device step separately, so the
  deposit's share step is a measured number rather than an inference. The backend's busy seconds
  come from one command buffer, and a command buffer holds every step between two host touches, so
  they price a step, not a pass. On, each pass is encoded into its own compute encoder carrying a
  timestamp counter attachment, still inside the one command buffer the step batching rests on, and
  the run reports seconds and encoder counts for the transverse map, the push, the source clear, the
  deposit, the filter and the solve. Stage-boundary counter sampling is what an Apple GPU carries
  and it times an encoder rather than a dispatch, which is why a pass gets its own; the M3 Max
  reports dispatch-boundary sampling absent, and a device that samples nothing at an encoder
  boundary refuses rather than reporting zeros.

  Measured on the full Aramis line, 12 segments and 1068 steps, one slice, ngrid 256, the filter on,
  best complete run of five: the deposit is 7.7 percent of the six passes at 1024 and at 8192
  particles a slice and 26.8 percent at 131072, and the filter and the solve together are two thirds
  of a step at production loads. The instrument costs 2.61, 2.08 and 1.16 times the device busy
  seconds at those three loads, so its absolute seconds are its own rather than a run's and
  doc/performance.md says so beside the table. It is off by default for that reason. The sample
  buffer holds 2048 passes, about 157 steps, and a command buffer needing more is committed early
  with a warning naming how often, since that batching was the instrument's.

- 2026-09-08 Added: global%source_filter_tolerance places the source filter's edge relative to the
  angle it protects rather than on that angle. The derived edge was the larger of the mode and rho
  angles, which puts the sigmoid's half-amplitude point on it and so keeps a quarter of the source
  intensity at the angle setup had just derived as physical. The tolerance is the largest fraction
  of source intensity the filter may take anywhere inside the protected angle, and the edge moves
  out by 1/(1 - width*log(t/(1-t))) with t = sqrt(1 - tolerance) to hold it. doc/startup-noise.md
  records what the old placement costs the in-cone startup power, 14 percent where the derived edge
  sits well inside the cone and 28 to 30 percent where the two nearly coincide, and the on-axis
  width guard cannot see any of it because it constrains one angle.

  The default of 0.75 is the loss the old placement implies rather than a number chosen for it, and
  its margin is exactly one, so the derived edge is bitwise what it was and no recorded digit moves.
  At a width of 0.05 a tolerance of 0.2 moves the edge out by 1.12 and 0.01 by 1.36. The statistics
  split stays on the protected angle, so power_inside_angle answers one question across a tolerance
  scan. A stated source_filter_angle or the grid-relative cuts place the edge directly and bypass
  the tolerance, and setup says which happened.

  Swept on the four machines of doc/startup-noise.md at 0.75, 0.2, 0.1 and 0.01, one seed a row, the
  accepted power at the first segment rises by 9 to 13 percent at 0.2 and by 12 to 22 percent at
  0.01, while the wide-angle power rises by 4.9 to 6.2 times and then by 19 to 28 times. The
  saturation point does not move on any machine at any tolerance, and the fitted gain length and the
  pulse energy stay inside 4 percent. The sweep is experiment h of tests/scripts/startup_noise.py.
  The default is unchanged, since one seed a row cannot select one.

  A tolerance outside the open interval from 0 to 1 is refused before anything takes a logarithm,
  since at one the margin runs to positive infinity and the edge collapses onto the axis, which a
  test on the margin's sign would take. A width too large for the tolerance is refused with the
  width that would meet it. The logarithm is taken as log t + log(1+t) - log(tolerance), which never
  forms 1 - t: that difference is exactly zero for any tolerance below about 2.2e-16, and at a width
  of 0.01 such a tolerance still has a margin of 0.60 and is an edge the run can build.
  check_source_filter gained thirteen checks, and three of them fail against a run that reads the
  input and derives the old edge anyway.

- 2026-09-07 Fixed: a beam dump places its slices in the bunch, so a reader that knows openPMD and
  nothing about this program gets the whole thing. The per-particle time record was the lag inside a
  particle's own slice and timeOffset was a constant reference, so the slice's own position lived
  only in particlePatches. Measured with ParticleGroup on a four-slice frame: a bunch 1.00 slices
  long, every slice on top of the others. The slice's offset now rides p%t and so timeOffset, which
  openPMD sums with time, and the same frame reads 4.00 slices long. vec(5) is untouched, so the
  time record is byte for byte what it was and the windowed composition still restarts mid-line at
  3.7e-14. The two numbers stay apart on purpose: the lag is a part in 1e8 of the arrival time and a
  single global time would lose it, entirely so in single precision. The cost is eight bytes a
  macroparticle, 60.2 to 68.2 measured, and doc/performance.md says so. convert_genesis.py carries
  the placement too, so a converted file and a native one mean the same thing.

  The harness restarted a run mid-line from its own dumps at 3.9e-14 throughout and could not have
  caught this, since this program wrote and read both ends and re-supplied the offset from the
  patches. The file comparison beside it collected only shaped datasets, so a constant record was
  invisible and timeOffset was the one record it never compared. check_beam_format now expands
  constant records and gains a section that reads a dump with openPMD-beamphysics, which shares none
  of this program's conventions: the slices sit one spacing apart, the bunch spans its window, the
  reader sees every particle and the whole charge, and a frame cut to a slice range places those
  slices exactly where the whole window does. The round trip now also names the three records a
  restart may move, the element, the path length and the arrival time, and holds the placement
  across it. The placement lives inside an absolute time, so a double carries it to 6.5e-6 of a
  slice spacing and particlePatches stays the exact partition.

- 2026-09-07 Added: the frame series can be cut to a slice range, and the field's reductions are
  written per record. global%dump_slice_first and dump_slice_last name the slices a frame carries,
  in window order, with -1 as the last meaning the last slice. The beam file's patch count is then
  the range and the field file carries that many slices, both stating sliceFirst and sliceLast. A
  run at one wavelength per slice has thousands of slices and a whole-window field frame at ngrid
  255 is 95 MB, so a view that wants the core of the bunch asks for it rather than reading it out
  afterwards. The dumps a run restarts from stay whole, and a range outside the window is refused.

  global%dump_reduced writes the field's intensity projections into the statistics file at every
  record, one set per member and plane: the transverse intensity summed over the window, the
  intensity against slice and x summed over y, the same against slice and y, and the complex field
  on axis. They are BMAD-STATS-EXT-FEL's F16, with coords/grid_x and coords/grid_y as their axes,
  and they integrate back to the record's power to 5e-15. Two hundred times smaller than the frames
  they replace, so a picture of a run needs no field frame.

  Every frame now states frameFormat, sliceFirst and sliceLast, the floor position and angles at its
  own s rather than the element's end, and the iteration time as Bmad's reference time there, since
  openPMD orders a series by time and has no notion of s. The Frames line prices the beam, the field
  and the reductions with the range's slice count, at 60 bytes a macroparticle measured rather than
  assumed.

  Three identities are checked, and they pin the phase convention, the time-order rotation and the
  slice indexing end to end. Per-slice bunching from a frame's own particles agrees with the
  statistics row to 4.2e-15, per-slice power from a raw field frame to 7.4e-16, and the projections
  integrate to the row's power to 5.5e-15. doc/performance.md gains the frame measurements. A field
  frame compresses 1.30 times under gzip with shuffle for sixteen times the read, and stores as
  float32 at half the size for 5.9e-8 of relative error, neither of which is taken here. A beam
  frame carries no overhead to trim. At a comb of a tenth of a metre with frames on, writing them is
  69 percent of the walk and the device readback is a sixth, so a series that costs too much is
  answered by writing fewer slices rather than by moving reductions onto the device. examples/frames
  runs the whole of it in 0.4 s.

- 2026-09-07 Added: global%dump_at_comb writes the beam and the field at every comb position as an
  openPMD fileBased series, <out_root>-<record>.beam.h5 and <out_root>-<record>.wf.h5 with the
  record zero padded to six digits. The index is the stats record's, so a frame and the row
  describing it are read on one axis, and comb_ds_save sets the frame spacing. The writers are the
  element-end dumps' own, so a frame taken at an element end is byte for byte the file that
  element's dump_beam_at entry writes. The header's Frames line states the count and the bytes
  before the run tracks, since a comb of zero on a long line is tens of gigabytes. Writing frames
  does not change the run: the field's records are rotated to time order to be written and rotated
  back, so a run with frames is dataset-identical to the same run without them, which the harness
  measures.

  Every macroparticle now carries a label, assigned at load, unique over the window, and unchanged
  by migration, so a series reads as trajectories rather than as unrelated snapshots. It is written
  as openPMD's own id record through coord_struct%ix_user, which Bmad's beam writer and reader
  gained, and a beam read from a dump keeps the labels the file carried. On a migrating deck 419 of
  2048 labels changed slice between the first frame and the last and none appeared that the first
  frame did not carry.

  Both files say where they were taken: sPosition, elementName, elementIndex and phi0, and inside an
  FEL element felMethod with aw, ku, tilt and helical. The averaged mode integrates the quiver away,
  so a reader that wants the physical orbit rebuilds it from aw, ku and s, which
  doc/reading-output.md states along with which mode it applies to. The diagnostics section gains
  nine checks over the series.

- 2026-09-07 Changed: doc/performance.md is re-measured with the source filter at its default, and
  the cost estimate's rates are re-fitted to it. One phase moved. The field solve is up 40 percent
  at 96 slices and 44 percent at 504, and the walk with it, from 23.917 to 30.333 s and from 127.370
  to 164.650 s. The filter is the whole of it: measured on one deck both ways, it costs 42 percent
  of the field solve, 27 percent of the walk, and nothing of the particle push, which is the
  arithmetic of a third transform per field per step against two. The filter-off walk of 23.392 s
  reproduces the 23.917 s recorded before the default changed, so nothing else moved between the two
  measurements. Thread scaling improved, 9.59x at twelve threads against 9.16x and 80 percent
  efficiency against 76, since the filter lengthens the parallel region and leaves the serial part
  alone. The sampling split puts the transform at 68.8 percent of the run against 61.3, and the
  thread wait at 5.1 against 10.0. The estimate's five constants are re-fitted by
  tests/scripts/fit_cost_rates.py, which reads the logs the runs wrote, so the next re-measurement
  is a command: the transform rate rises 58 percent, the push and the deposit stay where they were,
  the serial fraction falls from 2.8 to 2.1 percent and the walk share rises from 0.83 to 0.878,
  with a worst residual of 4.0 percent over thirteen runs. Against the clock the four examples now
  read 0.82 to 0.97 where all four read 0.80, and the eleven tiers read 1.13 to 1.87 because every
  one of them turns the filter off to compare against a code that carries none, so their solve is
  the cheaper two-transform one priced at the filtered default's rate. Every row is inside the
  factor of two the estimate is held to. The phases mode of run_perf_benchmark.sh states
  slicing%n_wavelength and checks the slice count the run built: an unstated spacing is derived from
  the beam and the gain, which on this line is 38 wavelengths rather than 3, so the profile had been
  measuring 8 slices where it reports 96.

- 2026-09-07 Added: a run states its cost and its convergence standing before it tracks. The header
  gains three lines. Work counts the integration steps over the line, the macroparticles in the
  window, their product in particle-steps and the transverse grid points the field solve touches per
  step, all of them known before the first step. Estimate turns that into wall clock from rates
  fitted to the eight configurations of doc/performance.md, one for the particle push and two for
  the field solve, which the fit reproduces to within 2 percent. The line names the machine the
  rates are for, and the footer prints the measured walk beside the estimate on every run. Load
  states the macroparticles in the thinnest slice, the beamlet size and the beamlet count, then
  where that stands against the 1024 macroparticles in 128 beamlets the source filter's convergence
  was measured at, and what the beamlet size buys, which is the harmonics the shot noise is imposed
  at. A harmonic field above (beamlet_size - 1)/2 is refused with the beamlet size that would carry
  it, since it would otherwise start from a load with no noise at its own frequency. The convergence
  footer names the thin slices by index and position, those carrying charge whose beamlet count is
  under 128 or whose power outside the split angle is over a tenth of the power inside it, up to
  eight with a count of the rest, and names sample mode as the remedy: on the import example that is
  12 slices of 34. global%load_only prints the header and stops, which is the pre-run, and the user
  guide and the input reference describe it as one. Against the comparison tiers and the examples
  the estimate reads 20 to 40 percent low, inside the factor of two it is held to, and part of that
  is the source filter, which became the default after the performance page was measured.

- 2026-09-07 Changed: global%source_filter is on by default. The filter is measured on four
  machines, two of them real, over angle ratios of 1.14 to 1.86, and at a converged load it removes
  about a hundred times the wide-angle power while moving the mode power a few percent and the
  saturation point not at all. On the Aramis benchmark at the derived grid, 1024 macroparticles per
  slice with the filter and 8192 in beamlets of four without it are both converged, at 7 and 12 s,
  and the filter's own cost is 8 percent of wall clock there and 14 at the fine grid. fel-physics.md
  gains sec-convergence, one section carrying the whole story, and every other mention points to it.
  The filter reaches the elements that build a source to filter: an unaveraged element is left alone
  and the coherent source turns it off for the run, each with a line at setup, where both were
  refused before, since a deck that asks for the unaveraged mode has not asked for the filter.
  Nothing recorded moves: the tier template and every deck a check writes state the filter, off
  where a level was recorded without it and on where the filter is what is tested, 25 templates in
  16 scripts, and the library twin states it in Fortran as it states the transport. Three of those
  were silent off cases that the new default would have turned on, in the device check, the load
  check and the startup-noise instrument, and each would have passed while measuring something else.
  The examples take the default and their exit lines move where the filter reaches. The unseeded
  SASE decks fall by up to a factor of ninety, sase from 3.02 GW to 33.6 MW and import from 3.5 MW
  to 42 kW, since at 128 beamlets on a 96-slice window almost all of the reported power was the
  artifact, and their READMEs say so. The seeded and steady-state decks move by one to five percent.
  The two real machines move inside their seed spread, FLASH1 from 46.35 to 46.72 uJ and LCLS from
  255.3 to 252.8 uJ, and their four-seed tables stand as measured. Three decks state the filter off
  because they compare against Genesis4, which carries none, and three because they compare the two
  FEL methods like for like. The coherent-source example's trap shrinks with the filter on, a low
  load costing 39 percent rather than a factor of 7.6. The migration example measures its comparison
  over four seeds instead of one: the exit power ratio between migration on and off runs from 0.30
  to 1.54 and settles nothing, while the exit bunching is higher with migration in all four seeds,
  by a factor of 1.41 +- 0.30. The source-filter section gains a check on where the filter reaches,
  run rather than read off the line the run prints, and it found a coherent-source run arming the
  per-element filter with no edge set and moving its exit power by 3.3e-9.

- 2026-09-07 Fixed: the FP32 lockstep instrument allocated its field record on first use inside the
  per-slice loop, which carries an OpenMP parallel do, so two threads could pass the allocation test
  together and both allocate the same array. A bounds-checked build stops there, on about one run in
  five of the eight-slice deck under load, and a one-slice window never raced at all. The record
  spans the window rather than a slice, so fel_fp32_field_prep now allocates it before the loop and
  the per-slice routine writes only its own page. The FP32 check prints a failed run's stderr beside
  its stdout, since a compiler runtime error is written there and two keystones reported a run that
  stopped after its banner with nothing to read.

- 2026-09-06 Added: the slice spacing and the integration step are derived from the gain, and the
  default window holds the line's slippage. A deck that states no slicing%n_wavelength gets the
  whole number of wavelengths in a quarter of the cooperation length, four slices per cooperation
  length, which is where FLASH1's pulse energy converged. On FLASH1's own beam that derives 10
  wavelengths against the 12 its example states by hand, and over four seeds the two give 50.0 +-
  4.2 and 50.8 +- 6.8 uJ, 1.4 percent apart inside a seed spread of 8 to 14 percent. Two
  descriptions are not resolutions and keep one wavelength: the steady state, where the whole charge
  sits in the one slice so the spacing states the current, and a run whose beam is loaded rather
  than described. An element that states neither ds_step nor num_steps gets a twentieth of the
  one-dimensional gain length in whole periods. What that replaces is not silence but Bmad's own
  default for a wiggler, a twentieth of a period, which resolves the wiggle the averaged model has
  already averaged over: the FLASH-scale probe of doc/startup-noise.md ran at 3300 steps a segment
  against FLASH1's 55 for that reason, and at the derived 165 its two instrument runs take 8 and 9 s
  rather than 67 and 85. Against half the derived step at matched seeds the pulse energy moves 1.8
  and 2.1 percent. The default window holds every particle of the bunch and one wavelength per
  undulator period ahead of the window head, so radiation that slips forward has somewhere to go. A
  Gaussian has no last particle, so it spans the length beyond which a slice would hold less than
  one electron of the charge, a rule that scales with the charge where a fixed number of sigmas does
  not. A loaded bunch spans its own particles and gets no slippage added, a loaded window being data
  rather than a choice. No example moves, since every time-dependent deck states its own window and
  spacing. The second machine's numbers are re-recorded at the derived step.

- 2026-09-06 Changed: an FEL segment is a wiggler or undulator carrying Bmad's fel_method attribute,
  which replaces the two FEL tracking methods. tracking_method names how one particle crosses an
  element, and multiparticle physics riding on it has its own per-element attribute in Bmad, as
  space_charge_method and csr_method do. Encoding the FEL step as a tracking method made every
  lattice here unloadable in Tao: the released Tao refused the switch at parse and this tree's Tao
  parsed it and then died in track1 on an unset custom pointer. All twenty-five lattices now carry
  fel_method and leave tracking_method at bmad_standard, and a new benchmark section runs Tao over
  every committed lattice and requires a zero exit with no error line. Twenty-one load. The
  unaveraged mode's two numbers stop being attributes this program registered, which the released
  Tao also refused, and become global%unaveraged_steps_per_period, 20 and refused below 10, and
  global%unaveraged_ramp_periods, 2 with -1 the explicit hard edge. Averaged and unaveraged elements
  still mix per element. Two refusal checks changed with the encoding, since an ordinary Bmad
  wiggler meets Bmad's own sanity checks first: a missing l_period is now Bmad's refusal naming the
  attribute, and the field-map case carries a real cartesian map, because Bmad accepts only the two
  analytic field models without one and a map-free element would be refused for lacking a map rather
  than for having one. All eleven tier digits are unchanged, since only recognition and plumbing
  moved.

- 2026-09-06 Fixed: tests/bmad/flash.bmad holds the beta function its header claims. The probe
  stated beta = 10 m with zero alpha, which is not the matched periodic solution of its own cell,
  and at quadrupole strengths of plus and minus 2.5 m^-2 the cell held a mean beta of 8.19 m rather
  than the 10 m the header named. The beam beat through the line at a mismatch of 2.3, its rms size
  swinging from 27 to 256 um. The strengths are now plus and minus 1.185 m^-2, which hold a mean of
  10.0 m in both planes with beta between 6.74 and 13.91 m, and the beginning statement is that
  cell's matched solution. A helical undulator focuses both planes alike and the cell's two halves
  differ only in which quadrupole they carry, so one strength sets both means. The run confirms the
  match: the beam returns to the stated Twiss at every cell end and its rms size holds 78 to 116 um.
  Nothing else in the tree reads this lattice, so no recorded digit moves. doc/startup-noise.md
  re-records the second machine on the matched beam. Its geometry barely moves, the mode angle going
  from 65.2 to 64.5 urad and the ratio of the two angles from 1.87 to 1.86, while its dynamics move
  a great deal: the power inside the mode at the exit goes from 1.23 to 1.88 GW, the bunching at 43
  m from 0.062 to 0.127, and the saturation point from 27.1 to 21.6 m. The filter's default holds as
  it did, removing 171 times the wide-angle power rather than 165 and raising the mode power 19
  percent rather than 6. The four-machine tables take the new rows, the range of ratios the default
  is measured over becomes 1.14 to 1.86, and the coefficient of the angle rule is unchanged at 6.8
  with its threshold at 46.

- 2026-09-06 Changed: the branch takes Bmad main at 20260904-1, 158 commits since the last common
  point. The two FEL tracking methods, the wiggler-averaged and the unaveraged, and the openPMD
  wavefront work in the HDF5 layer merged without conflict, and the parser hook that gives an FEL
  element its custom pointers merged with them. Nothing under the wiggler, the undulator, the Twiss
  or the field solver moved upstream, and all eleven tier digits and the 27 check sections land
  where they were recorded. The regression suite reports 53 passed and 3 skipped, one more than
  before: upstream added exact_bend_edge_test, which passes. One upstream change reaches a path this
  branch runs, the multipole conversion, which now recomputes rather than reading its cache, and no
  lattice here carries a multipole.

- 2026-09-06 Added: examples/lcls, the LCLS undulator line at SLAC at 1.5 Angstrom from its
  published parameters, and with it the fourth machine the filter's derived default is measured on.
  The lattice is thirty-three planar segments of 114 periods at 3.0 cm and 1.25 T with a quadrupole
  in each break, and the beam is a flat 3.0 kA slab at 0.4 mm mrad and 13.6 GeV, all from P. Emma,
  PAC09 TH3PBI01, and Emma et al., Nature Photonics 4, 641 (2010). The field and K agree to 0.04
  percent and the resonance that follows is 1.5099 Angstrom against the published 1.5. The paper
  gives the maximum quadrupole gradient and not the operating one, so the strengths are chosen to
  hold the published 30 m mean beta, and they land at 96 percent of that maximum. Over four seeds
  the run gives a power gain length of 3.81 +- 0.04 m against the measured 3.3 m and the design 4.5
  m, saturation at 64.7 +- 1.9 m against about 60 m, and a peak power of 14.1 +- 1.0 GW in one slice
  against 15 GW, which at the published 75 fs pulse duration is 1.06 mJ against 1.1 mJ. The deck
  states no grid and takes the derived one, 127 points over 191 um. The page gains the fourth
  machine's section and two tables over the four machines. The default holds a fourth time and at a
  converged load is nearly free, removing 105 times the wide-angle power while moving the mode power
  4 percent and the saturation point not at all. The ratio of the two angles the default is built
  from goes as 1/sqrt(z_R/L_g) to 4 percent over the four, so the rho angle wins only above z_R/L_g
  of about 46, which none of the four reaches and no hard X-ray line is built to: the default is
  measured over the range machines occupy. The condition on the in-cone startup comparison is
  settled with it, since over the four the measured ratio rises with the first segment's length in
  gain lengths, from 0.81 at 1.2 to 2.6 at 5.8. tests/scripts/startup_noise.py gains --machine lcls
  and a per-machine long window, since twelve wavelengths per slice do not reach the slippage at 1.5
  Angstrom.

- 2026-09-06 Added: every run reports the split between the mode and the wide-angle emission of the
  point macroparticle beamlets, and derives its transverse grid from the beam when the deck states
  none. The split costs nothing new: each element end that takes the field angle moments already
  stores the power inside `field/total/split_angle` beside the total, and the footer reads it back
  at the record where the mode peaked and at the last record. Above a tenth the run warns that a
  total power quoted from it is mostly representation and names the two remedies, more
  macroparticles per slice at the same `beamlet_size` or `global%source_filter = T`, and below a
  hundredth it says the total is converged. The same numbers go to `run/` in the statistics file.
  Eleven of the sixteen examples exceed a tenth, the dark starts worst at 21 to 86, and every README
  that quotes a power now says what share of it is that emission. Where the comparison an example
  exists for survives the split, the README states it in the mode as well: migration is worth 1.75
  there against 1.73 in the total, and the mixed line costs 3.6e-2 in ln P against 7.4e-3.
  `wavefront_init%grid_n_pts` and `%grid_half_width` now default to zero and derive from the rms
  beam size, cells of a seventh of it and a half width of nine of it, which fixes the point count at
  127 since the beam size cancels, rounded up to a power of two on the device. Both are printed with
  their origin. The derivation reproduces the grids chosen by hand on the FLASH probe and on FLASH1,
  and on the Aramis benchmark it gives 127 points over 192 um against the examples' 255 over 200,
  which lowers the wide-angle ratio of the `sase` deck from 21 to 5.4. The header's Radiation line
  now reports the grid the run built rather than the one the deck stated, which a run starting from
  a field file did not have.

- 2026-09-06 Added: examples/flash1, the FLASH1 undulator line at DESY at 13.7 nm from its published
  parameters, and with it a third machine for every numerical default. The lattice is six planar
  segments of 165 periods at 27.3 mm and 0.47 T with a quadrupole doublet in each intersection, and
  the beam is 2.5 kA over a 30 fs spike at 1.5 mm mrad, all from Ackermann et al., Nature Photonics
  1, 336 (2007) and Schreiber and Faatz, High Power Laser Science and Engineering 3, e20 (2015). The
  two published numbers for the undulator disagree by 2.7 percent, since 0.47 T at 27.3 mm gives K =
  1.19807 against the stated 1.23, so the field is taken and the resonance at 13.7 nm sets 668.494
  MeV against the machine's stated 700. The lattice header marks that and the three numbers the file
  chose, which are the whole-period segment length, the intersection length and the doublet
  strengths. Over four seeds the run gives a field gain length of 2.05 +- 0.16 m against the
  measured 2.5 +- 0.3 m, an exit pulse energy of 50.3 +- 3.1 uJ against 40 uJ characterized and 70
  uJ demonstrated, and the end of exponential growth at 20.9 +- 1.1 m inside the 27 m line. The
  README carries one row per numerical setting with the Aramis value, the value this machine needs
  and the measurement behind it. Two of the SASE convergence page's numbers do not carry to it: the
  estimate of the wide-angle share is 40 times low, and the agreement of the in-cone startup power
  with the spontaneous emission holds only where the first segment is short in gain lengths, 2.2 on
  Aramis against 5.8 here. The page gains the third machine's table, tests/scripts/startup_noise.py
  gains --machine flash1 and the undulator coupling factor that a planar device needs, and
  tests/bmad/flash.bmad says in its header that it is a probe at FLASH's scales and not FLASH.

- 2026-09-06 Changed: one path loads the beam. A bunch comes from `beam_init`, generated or read
  through `beam_init%position_file`, and `load_mode` says what becomes of the particles in a slice:
  `"sample"` loads `beam_init%n_particle` macroparticles into every slice with weights from the
  slice's charge, and `"keep"` keeps every particle as a beamlet of `beamlet_size` copies at weight
  over `beamlet_size`, so every charge-weighted moment of the bunch is the load's, measured at
  1.5e-11 over the slices. `dist_file` and `use_beam_init` are retired and refused with the names
  that replaced them, `beam_init%position_file` and `resample%use_beam_init`, the latter the
  resampler's validation route. Two switches act on every load. `quiet_start`, default true, makes
  beamlets of copies with their phases spread over 2 pi. `shot_noise` imposes Fawley's noise on
  whatever load there is, by one phasor per group of macroparticles sharing their transverse
  coordinates: the beamlets when the loader made them, else particles sharing their coordinates
  exactly, else the occupants of a deposit cell, and the message says which. The loader measures the
  quiet floor first and refuses noise above 0.01 in |b|^2 N_lambda with the value in the message, so
  a bunch that carries its own noise is never given a second dose: the unquiet generator sits at
  0.28 and a quiet bunch made elsewhere at 3e-28. The resampler honors `shot_noise` where it applied
  the noise unconditionally before, so its decks now say `shot_noise = T`. `beamlet_size` is a
  loading quantity: the coherent source counts the slice's distinct transverse positions instead, so
  a dump loads without it. A generated Gaussian bunch in sample mode radiates 1.385e5 W per 3 kA
  slice inside 3 urad at the end of the first Aramis undulator, against the 1.33e5 W of the flat
  window's interior. The `import` example moves to the path, the keystone's eleven tier digits hold
  since the tiers load dumps, and check_load.py joins the harness.

- 2026-09-05 Changed: the time window moved out of `wavefront_init` into `slicing`, a struct of its
  own in `&fel_params`, and the wavelengths per slice are carried as the integer they are. A
  wavefront is an optical object with a longitudinal spacing and no slices; the rule that the
  spacing is a whole number of wavelengths belongs to the FEL interaction, since it is what lets the
  field record rotate by one index with no interpolation. `slicing%n_wavelength` replaces
  `wavefront_init%window_sample` and `slicing%window_length` replaces
  `wavefront_init%window_length`, both retired names refused with the name that replaced them.
  `slicing%n_slice` states the window as a count instead, and `slicing%current` states a flat
  current directly, which needs no z description: with a window it is a flat time-dependent run and
  with none the steady state of one slice, so a steady-state deck no longer computes a bunch charge
  and a z grid to say what a current says. The integer reaches every consumer from the deck rather
  than being recovered by dividing a spacing in metres by a wavelength, which returns 12 to the last
  bit rather than 12 and which the device refused: a 10 nm deck that ran 35 minutes on twelve CPU
  threads now runs on the device. A beam or field from a dump is the one place the integer is
  recovered, and a spacing that is not whole is refused there.

- 2026-09-05 Added: doc/startup-noise.md, the dependence of SASE power on the transverse cell size
  and the macroparticle count, with tests/scripts/startup_noise.py producing every number and figure
  on demand. The field power of an unseeded run has two parts. The power inside the mode, taken from
  the far field of dumps at five undulator ends inside 3 urad, is the same for cells of 6.35 to 0.78
  µm and loads of 1024 to 65536 particles per slice within the SASE fluctuation, 1.8e9 to 3.9e9 W
  per interior slice at z = 37 m, saturating at 28 to 33 m beside Saldin, Schneidmiller and Yurkov's
  30.5 m, and at the end of the first segment it equals the beam's physical spontaneous power inside
  that cone, 1.3e5 W per slice. The power outside the mode is the point beamlets' own emission:
  independent of the particle count at first and between 1/dx and 1/dx^2 in the cell size, then
  growing with the bunching as one over the beamlet count and independent of the particle count at a
  fixed beamlet count. At 1.57 µm cells and 1024 particles it is 4.2e9 W per slice at the exit
  against 8e8 W inside the mode. The examples' 96-slice window is 1.9 cooperation lengths long and
  its power is that emission at every particle count measured, 7.3 GW at 1024 particles and 0.17 GW
  at 65536 at 1.57 µm, so the SASE examples' recorded powers are numbers of that kind and their
  ratios stand. Genesis4 4.6.15 on the SASE tier input reports 2.26e7, 1.17e8 and 8.16e8 W at 151,
  255 and 511 points, and Lucifer from its dumps lands on it at 1.9e-6 at each. The page states what
  the codes model, what converged, and how to choose the grid, the window and the particle count.
  The index gains a row, validation.md's SASE tier paragraph a sentence, and the sase, migration and
  sase_wake examples one sentence each. No setting or recorded number moved.

- 2026-09-04 Added: slice migration runs with the device. The pass is fel_migrate_slices unchanged,
  serial on the host at an FEL element's last step, and it touches no field, so no kernel is
  involved: with the beam resident at that step the pass reads the beam and the field set back first
  and then releases residency through a new fel_device_release, since the host is now authoritative
  and the field came back with it. The comb readback and the element end that follow find nothing
  resident, so the readback moves rather than doubles, and the next element uploads the re-sliced
  beam. The device's particle buffers are a rectangle sized at setup to the largest fill, and
  migration grows fills, so the seam gains luc_dev_resize_particles: growth only, no shader
  recompile since the kernels take the count at dispatch, called from the element entry and the
  twin's staging when the largest fill exceeds the capacity, and reported in the run's output. The
  device's refusal of migration leaves fel_setup_mod. Fluctuations with migration stays refused, the
  CPU's own rule. Measured on the debug build with check_migration's decks at grid 64: the
  heavy-migration run bites past 73,000 moves on the device with charge conservation at 1.6e-14,
  phase continuity at 5.2e-15 and every survivor inside its window, its exit power 4.0e-4 from the
  CPU's, and the capacity grows under it. The lockstep instrument on the migrating deck, the twin
  re-staging every step across the changed fills, holds x..py at 2.9e-7, theta at 7.4e-6, the phasor
  at 2.0e-7 and source and field at 7.9e-6, with the FP64 diag byte-identical, twin on against off.
  The no-op is self-referenced, since the deposit's atomics rule out byte identity on the device:
  zero moves, and the final beam 1.7e-14 slice spacings from the migrate = F device run. One
  instrument property surfaced and is recorded in validation.md: on a quiet-start deck without shot
  noise every slippage feeds the tail slice a field at FP64 roundoff, and the source and field rows,
  normalized by the slice's own field, read 0.4 there on a deposit whose end-to-end power agreed at
  4e-4, so the check's deck carries a seed and shot noise. examples/migration runs on the device at
  grid 256, agreeing with the CPU at 2.8e-4 on exit power, 148,654 moves against 148,652 with the
  dropped charge identical, the capacity grown from 1024 to 1215 per slice along the line.

- 2026-09-04 Added: harmonic field sets and two polarizations run on the device. The resident field
  is now the run's whole set, every harmonic member and both polarization planes, stored
  member-major with one propagator per member. The step's constants carry each member's harmonic
  number, coupling fc(h) and deposit scale plus the element's polarization pair. The push gathers
  every member at h*theta into every RK stage, fel_ode_multi's structure in the FP32 reformulation,
  the deposit writes every member's source at exp(-i h theta), and the transform runs over every
  plane with its member's propagator, the polarization factors applied at the field add as
  fel_field_step writes them. Every member rides the one fixed-point phase at h times it and every
  plane slips together. With one member and one plane every kernel is the single-field arithmetic it
  was, and the eleven tier digits are byte-identical on both builds. Harmonics together with two
  polarizations stays refused, for the device as for the CPU. The field-set types moved to
  fel_field_mod so the device seam can take the set as ff(:): passing ffield(:)%wf, a component
  section of a pointer array whose elements hold allocatable arrays, made the compiler pack a
  temporary and deep-free it on return, a heap abort with no Fortran message. The device twin judges
  every member: phasor, source and field rows are the worst over members, the footer adds each
  member's own worst, and every member's source and field rows are normalized by the fundamental's
  field, since a quiet-start harmonic's own norm is FP64 roundoff on the CPU. Measured on the debug
  build: harmonic lockstep phasor_h3 6.6e-8 steady and 2.0e-7 time dependent, three times the
  fundamental's phase error as h = 3 predicts; production P3 against the CPU 6.0e-4 on a strongly
  bunched beam and 3.4e-6 on a shot-noise window. The one-step Bessel identity P3/P1 is 4.4e-6 in
  FP32 against 2.7e-14 on the CPU. Against one time-dependent Genesis reference with shot noise at
  grid 64, imported by CPU and device alike, the device lands at 1.5e-5 on P1 and 2.3e-5 on P3 where
  the CPU lands at 8.4e-7 and 1.1e-6. The crossed undulator on the device: Px 1.4e-4 and Py 4.3e-3
  against the CPU steady, 4.1e-6 both with slippage live, x-field isolation through the y set
  4.3e-6, Py/Px 8.8e-3 above the 5e-3 floor. One limitation is recorded rather than hidden: the
  device resolves harmonic bunching to about 2e-7 of the charge, and a quiet-start dark harmonic
  whose true bunching is 1e-8 radiates that floor instead, 137 times the CPU's P3 on the planar
  steady-state tier deck while P1 holds its band. On the production build, the 96 x 8192 SASE window
  at ngrid 256 on the planar segment runs 12.4x faster than twelve CPU cores with the fundamental
  alone, 10.4x with harmonics 1 and 3, and 10.8x with two polarizations. examples/harmonics and
  examples/crossed_undulator run on the device at grid 256, agreeing with the CPU at 4.7e-4 on P3
  and 9.5e-4 on Py.

- 2026-09-03 Added: the checks run on a second platform, in CI. `lucifer-keystone.yml` builds the
  debug tree on Ubuntu against a conda environment and runs the benchmark harness and the wavefront
  validation there, on demand and on a weekly schedule. The job takes 37.5 minutes on a four-core
  runner, of which the harness is 30 and the build 6.4, against the local keystone's 7.7 minutes on
  sixteen cores with its references cached. The defect class it reaches is one platform hiding what
  another shows, and this project has paid for an instance: five wake cases failed on Linux because
  a steady-state run read past the end of a one-element vector, and the macOS allocator had been
  answering with a number that happened to work. The debug build is the point, since
  `-fbounds-check` turns that read into a failure rather than a wrong number. The run asserts the
  tolerances and not the digits, because a different FFTW and HDF5 give different last digits by
  construction. It varies the operating system, the C library, the allocator and every dependency
  build, and not the compiler project, which is conda-forge gfortran on both sides. Two changes made
  it possible. `lucifer` run with no arguments now names the device backend the build carries,
  either the device it found or the reason there is none, and the harness reads that line to decide
  whether the device section can run, so the skip keys on the build and the machine rather than on
  the platform and a machine that has a backend cannot skip. And `report_validation.py` refuses a
  results file whose sections did not all run, since the table it writes lists every section that
  ran and a file recording the skip is one short. The reference pin is what unblocked the rest:
  `genesis4` 4.6.15 is on conda-forge for linux-64, so a runner installs the same reference the
  levels were recorded against. The first green run is the demonstration of what the job does and
  does not hold: all eleven tiers passed their tolerances, four of them on digits identical to the
  recorded ones and seven moved in their last places, and the device section skipped with its reason
  recorded, on a build whose banner reported no backend.

- 2026-09-03 Changed: the everyday keystone runs in 7.7 minutes rather than 25, with nothing behind
  a flag and every section still running in every run. Three measured changes, in order of what they
  bought. The Genesis references are cached: they are a pure function of the reference binary and
  the decks that make them, so they sit under a content-hash key naming both and the pinned version
  besides, and each run reports hit or miss. A set is staged privately and moved into place with its
  completion marker written last, since the two build passes now run at once and a reader must never
  find a half-filled directory. Everything independent runs concurrently, which is the two benchmark
  passes in separate work directories plus the regression suite, the wavefront validation and the
  examples: they share only a source tree they read, with nothing persisting FFTW wisdom or writing
  outside its own directory. And the spontaneous section's acceptance scan moved an octave down to
  ngrid (63, 127, 255), keeping 255 as the reference point so its fraction check is untouched and
  the shape test still spans the same 16x solid-angle range; that section goes from 114 s to 77 s on
  the debug tree, and the scaling test is better centred than before (measured against predicted
  1.07, where the old bracket's top point sat at 1.31 because the dipole model it compares to is
  furthest from valid there). The per-job thread count and the job pool's width moved together, from
  eight threads two wide to four threads four wide, which is the same subscription with more
  overlap. Every tier digit is unchanged on both builds, and the deliberately single-threaded job in
  that section was left alone on purpose: it also feeds the energy-ledger closure, whose recorded
  level is a grid quantity, so a cheaper deck there would move a measured number rather than only
  the clock.

- 2026-09-03 Changed: the reference is the Genesis4 4.6.15 release, and six of the eleven tiers are
  re-recorded. 4.6.15 is the first release carrying the CODATA electron rest energy, which is what
  the retired `$GENESIS4` variable existed to pin, so the reference is now `genesis4` from
  conda-forge in `bmad-fel-validate` and no export is needed. It also carries this project's
  rank-independent seeding, and that moves noise realizations: `ShotNoise` is re-keyed from the
  global slice index rather than drawn continuously per rank, `Incoherent` holds one generator per
  slice, and `RandomU::set`, which had an empty body, now re-keys as the surrounding code always
  intended. The digits move exactly where that reaches, which is the attribution: the four
  steady-state tiers (`shotnoise = 0`) and `weight_split` (Fortran against Fortran) are
  bit-identical, and the six loading from a shot-noise deck moved. td1 8.467690e-07 -> 8.362073e-07,
  td2_genesis 2.398226e-06 -> 2.376734e-06, td2_bmad 4.127587e-02 -> 3.442186e-02, tdsase
  2.292496e-06 -> 2.349627e-06, tdsc 2.440477e-04 -> 2.868371e-04, tdwk 8.708129e-07 ->
  8.917019e-07, all on the debug tree, with tier1 1.825899e-06, tier1_unavg 6.934613e-02,
  tier2_genesis 1.771890e-05, tier2_bmad 5.001254e-02 and weight_split 3.532394e-13 unchanged. The
  production tree lands at the same digits except where the build reaches: tier1_unavg 6.934017e-02,
  td2_genesis 2.376736e-06, tdsase 2.349843e-06, weight_split 3.536001e-13. Every tolerance is
  unchanged and every level stayed in its own order, between 0.83 and 1.18 of itself. The harness
  now refuses a reference reporting any other version, printing what it found and wanted, since the
  old failure mode was a silent re-baseline.

- 2026-09-03 Changed: the device readback runs parallel over slices. At the finest stats comb
  (`comb_ds_save = 0`) every row paid ~4.3 ms of serial FP32-to-FP64 conversion on the 96 x 8192
  case, half the row's cost. The conversions are elementwise per slice, so the loops now run under
  OMP with block-local staging, after one serial drain of the device: the seam's transfers are then
  pure disjoint copies, a contract `lucifer_device.h` now states. Measured: the fine-comb walk goes
  from 1.231 s to 0.897 s, and the readback share from 0.409 s to 0.181 s. The share did not return
  to noise, and the thread scan says why: it plateaus by four threads at the memory-bandwidth floor
  of the bytes themselves, ~70 MB of transfers per record. That finding is recorded in
  `doc/performance.md` as the input to the separate device-side moments decision, which is the only
  route under the plateau and is not taken here. Bit-identical by construction (no accumulation,
  per-slice writes), and every tier digit holds.

- 2026-09-03 Fixed: two build-time capabilities are detected rather than assumed, so builds whose
  toolchains lack them compile and refuse the knob instead of failing to build. The single-precision
  FFTW the FP32 field twin transforms with is present in the conda environment and absent from the
  off-site distribution, whose FFTW is built from source in double precision only, where an
  unconditional `-lfftw3f` does not link; the build now looks for the library and `fp32_check`
  refuses without it, since transforming in another precision would measure something other than
  what it reports. The Metal backend is ARC-managed Objective-C++, so it needs a Clang-family
  Objective-C++ compiler and not merely macOS: a build that hands `OBJCXX` to a GNU compiler
  rejected `-fobjc-arc` outright, and such a build now takes the refusing stub like any other.
  Configure output names both outcomes. A capability-free build was measured to produce
  byte-identical physics, and every tier digit holds.

- 2026-09-02 Added: the Metal device backend. `global%device = "metal"` runs the averaged FEL step
  on an Apple Silicon GPU: the beam and the field upload at each FEL element's entry and stay
  resident through it, every integration step is one command buffer (transverse maps, the RK4 push,
  the deposit and the FFT field solve, all FP32), and the state returns at the stats comb's
  positions and the element end. The seam is one C interface behind `iso_c_binding` with one
  Objective-C++ file behind it and a refusing stub on every other platform, shaped as the GPUEngine
  design of this project's own prior Genesis 1.3 v4 backends (branch `gpu/metal-engine`, 4919b01,
  unmerged upstream); the transform transcribes that backend and the physics kernels transcribe
  `fel_fp32_mod`'s priced reformulations. One divergence, stated at the citation: the longitudinal
  state is a 64-bit fixed-point phase in ticks of two pi over 2^32 off a static FP64 per-slice
  reference, so bucket wraps are exact integer arithmetic and are asserted exactly on the device at
  every setup. Acceptance is the lockstep instrument with the device in the twin's role: with
  `fp32_check` set the FP64 run is untouched and the device's rows land in the same stream, inside
  ceilings at three times the recorded CPU-twin levels (measured: theta 6.8e-6 rad, source 1.5e-5,
  guard 6.8e6 ticks), with `fp32_mutate` perturbing a kernel constant so a wrong shader moves a
  recorded level (710x on theta). End to end the freerun twin and the resident production run land
  at the same 5.1e-4 on exit power against the CPU. Everything the kernels do not cover is refused:
  harmonics, two polarizations, the coherent source, wakes, space charge, radiation, migration, the
  unaveraged mode, the escaped-field bank, and any grid that is not a power of two from 64 to 1024
  (the message names the nearest size). Measured on an M3 Max against 12 CPU cores: 7.3x steady,
  8.2x to 12.4x time-dependent, with the 0.31 ms per-step dispatch floor stated and the deck below
  it left to the CPU. The harness gains a device section of thirty-six assertions, and every tier
  digit holds with the knob off.

- 2026-09-02 Added: the FP32 field solve joins the lockstep instrument, and the end-to-end single-
  precision run has its number. The field twin scatters the deposit into an FP32 source grid,
  transforms it with FFTW's single-precision interface (FFTW_ESTIMATE, the determinism decision the
  FP64 solver already records), multiplies the propagator rounded from the FP64 kernel, and two rows
  join `.fp32.txt`: the source grid and the post-solve field, both against the FP64 field's norm.
  Measured through saturation the field step costs under 1e-4, with the deposit's phase noise
  dominating and the transform beneath it. In freerun the FP32 field carries across steps, fed and
  read by the twin itself, so the end-to-end divergence of the exit observables is recorded: 1.0e-3
  on power over a gain segment (the published backends' comparable figure is 6.7e-4) and 2.7e-1 in
  deep saturation, where an FP32 trajectory ends at a different phase of the synchrotron oscillation
  and the number says so. Freerun covers a single-slice window and refuses more, since the twin
  keeps no slippage rotation. The harness section grows to twenty-one assertions including field-row
  falsifiability, and every tier digit holds.

- 2026-09-02 Added: the FP32 lockstep instrument. `global%fp32_check = "lockstep"` steps a single-
  precision twin of the averaged FEL advance beside the FP64 path from a shared state and records
  per-quantity divergence to `<out_root>.fp32.txt` ("freerun" carries the FP32 state so the
  compounding rate is measured too). The twin carries the reformulations FP32 forces: energy as an
  offset (the FP32 quantum of absolute gamma exceeds the per-step change), phase as a residual off
  an FP64 per-slice reference with the base rotator evaluated once per slice, and the ODE detuning
  as a difference of like small quantities (the FP64 form's square-root argument rounds to exactly 1
  in FP32). A runtime guard refuses a run whose residual cannot resolve the per-step increment, the
  silent failure mode, and it fired on the instrument's own first run: a static reference let the
  beam's secular z drift grow the residual until step 514 of 1068, so the reference now follows the
  slice mean. Measured on the way to saturation, FP32 costs about 4e-7 on the energy chart, 5e-5 rad
  on the phase and under 1e-5 on the source phasor per step. The FP64 path is untouched: the
  instrumented run's outputs are byte-identical to the uninstrumented run's, and every tier digit
  holds. Harness section `fp32-lockstep` records the levels and proves the check can fail.
  doc/validation.md carries the tables.
- 2026-09-02 Changed: the unaveraged push runs stage-major. Each RK4 stage is one loop over the
  slice's particles into per-particle stage arrays, with the combination a last loop, instead of
  four stages walked inside each particle through a call tree. Per particle the arithmetic is the
  same operations in the same order, so every result is byte-identical, and the unaveraged step is
  7.9% faster at 2048 particles per slice and 17.9% at 16384. Inlining the field into the stage loop
  was tried for vectorization and refused: the fused arithmetic differs from the called form in the
  last bits, and bit-identity is the contract. The stage loops therefore still carry a call and
  still do not vectorize, which doc/performance.md records with the reason.

- 2026-09-02 Added: `tests/scripts/sincos_audit.c` records why `code/fel_sincos.c` still calls libm.
  Replacing that call with a Cody-Waite reduction and the fdlibm kernel polynomials, which is what a
  hand-written double-precision sincos looks like, lands 6 ulp from libm on 34% of arguments where
  the shim it would replace was admitted at one ulp on 2e-6 of them. It also degrades with the
  argument, 10 ulp at 1e5 and 2681 at 1e8, and the argument carries the common phase accumulating
  along the line, so a longer line moves toward that with nothing to detect it. Measured gain 3.2%
  of an averaged run at 2048 particles per slice. Refused, and the audit is committed so the next
  reader starts from the number.

- 2026-09-02 Changed: the unaveraged mode's undulator field no longer evaluates transcendentals per
  particle. `fel_unavg_bfield` took a position `s` and computed the ramp envelope, its slope,
  `cos(ku s)` and `sin(ku s)` from it, once per particle per RK4 stage, when all four depend only on
  the substep position and are therefore the same for every particle in the loop. They now arrive as
  arguments built once per push by `unavg_field_quartet`, and the routine no longer takes `s`. The
  unaveraged step is 14.8% faster at 2048 particles per slice and 27.6% at 16384, libm samples fall
  from 6936 to 1221, and every result is bit-identical: the stage positions are the expressions
  `unavg_push` evaluated inline, in the same order, so every value is the same bits it was.

- 2026-09-02 Fixed: `doc/performance.md` labelled a profile category "libm sin and cos" where it had
  summed every libm transcendental, `exp` and `cexp` and the shared reduction helper included. `sin`
  and `cos` proper were 13.9% of the unaveraged mode rather than the 53.6% the table implied. The
  category is now named for what it sums and the sub-split is stated.

- 2026-09-01 Added: every run's footer prints where its time went. `code/fel_timer_mod.f90`
  accumulates wall clock per phase at region boundaries, always on, and the phases partition the
  walk so the fractions sum to it and the remainder is a row named `unaccounted` (measured, 0.02%).
  `tests/run_perf_benchmark.sh --phases` runs the profile at two slice counts and sweeps the thread
  count, needing neither genesis4 nor MPI. `tests/scripts/vec_audit.sh` reports what the vectorizer
  did to the hot files, taking its compile command from the production build's own makefile.
  `doc/performance.md` carries the measured tables, attributed to the machine and the build that
  produced them. No physics changed and no recorded digit moved.

- 2026-09-01 Changed: `doc/validation.md` no longer names the slippage rotation as part of the
  serial cost that caps thread scaling. Measured, slippage is 0.4% of the walk at 96 slices and 0.1%
  at 504, and the per-slice diagnostics reduction it named beside slippage runs slice-parallel. Its
  claim that the 32-slice curve is the floor of the scaling holds: at 96 slices in a production
  build, 8 threads give 6.76x against the recorded 3.97x, and 12 threads give 9.16x.

- 2026-08-31 Changed: the last of the prose-style debt in the Fortran. 203 single-word stress
  capitals in comments are lowercased per prose 1.4, and the 12 remaining `deliverable N` citations
  are gone, so nothing in the tree cites a document outside the repository. Untouched by design:
  `out_io` message text, which 6.3 sanctions as capitals and which refusal checks match; `!$OMP`
  directives, which are not prose; Bmad attribute registration strings; acronyms and units; and
  `SUM` where it transliterates a sum.

- 2026-08-31 Fixed: no machine-local paths in the harness. The genesis4 binary, the Python
  interpreter and the openPMD-beamphysics checkout were defaulted to paths under one developer's
  home directory, in nine files. Each now resolves through an explicit flag, then an environment
  variable (`$GENESIS4`, `$LUCIFER_PYTHON`, `$OPENPMD_BEAMPHYSICS`), then a portable search, and the
  refusal says how to fix it. `convert_genesis.py` lost its home-directory default and states its
  import contract: installed, or a checkout named explicitly.

- 2026-08-31 Added: `tests/scripts/genesis_constants.py` reports which electron rest energy a
  genesis4 binary carries, and the harness prints it beside the binary's path. Genesis releases to
  v4.6.14 use a value 2.14e-7 above CODATA; master carries the CODATA value, which is also Bmad's
  `m_electron`. Comparing against a release loosens the transcription tiers by several percent of
  their own value while still passing every tolerance, so the reference is now identified rather
  than assumed.

- 2026-08-31 Fixed: two check scripts ran genesis4 with a stripped environment, which a
  conda-provided MPI build cannot initialize in. They inherit the environment now.

- 2026-08-31 Changed: The documentation cites published work rather than code this port never used.
  MINERVA's papers informed the unaveraged mode, its source was not read, and no run of it was
  compared against, so the claim that it served as a statistical reference is gone along with a
  parenthetical naming one of its source variables. The ten-substep floor rests on this tree's own
  coupling-factor convergence, measured at ten, twenty and thirty steps per period, and both refusal
  texts say so. Puffin is removed: it was named once and nothing here traces to it.
  openPMD-beamphysics is described as what it is, a library this code calls.

- 2026-08-31 Fixed: three datasets under `params/resample` were still written as `npart`, `nslice`
  and `slicewidth`. The rename had changed the Fortran accessors but not the strings naming the
  datasets, so a stats file read back in the old vocabulary. The conformance check gained a third
  assertion, mutation tested like the others: a dataset written under `params/<family>` must name a
  component of that family's struct.

- 2026-08-31 Changed: The input names say what they are. `imp%` is `resample%`, with
  `n_particle_per_slice` (which is what it always was), `n_slice`, `slice_width` and `beamlet_size`.
  `wake%` is `chamber_wake%` and `sc%` is `space_charge%`, so neither collides with Bmad's own
  element wakes or `space_charge_com`. Bare `nbins` is `beamlet_size`, `shotnoise` is `shot_noise`,
  `write_opmd_file` is `write_openpmd_file`, `write_dist_file` is `write_genesis_dist`, and
  `imp_split_weights` is `resample_split_weights`. The stats file's `params/` subgroups follow, so a
  file reads with the vocabulary its input was written in. Genesis4's own names live in the
  translation table of `genesis4.md`.

- 2026-08-31 Added: `chamber_wake%model` and `space_charge%model`, both `"genesis"`, both refusing
  any other value. Each names the transcribed solver that runs at slice granularity, so a second
  implementation can arrive as a value rather than a rework.

- 2026-08-31 Fixed: `chamber_wake%write_kernels` works as written. The bare `write_wake_kernels` and
  the unconditional assignment that silently overwrote the struct path are both gone.

- 2026-08-31 Removed: the 104-line mapping of retired flat-group parameters to their new homes. The
  group name is still refused, since Fortran ignores an unknown namelist group in silence and a
  stale deck must fail loudly.

- 2026-08-31 Changed: The input reference reads as a reference. One section per namelist group with
  a subsection per family, each opening with a table of parameter, default and one-line meaning, and
  the long descriptions as anchored paragraphs below so another page can link a single parameter.
  The comment-laden namelist fences are gone, each group keeping one short uncommented example.

- 2026-08-31 Added: `tests/scripts/check_input_reference.py` holds the page to the struct
  declarations in both directions: every stated default must match the code, and every component of
  the six fel-owned input structs must be named on the page. It found 23 parameters the reference
  had never documented, the whole of `wake%` and `sc%` among them, and one name that does not exist.
  Wired into the harness as its own check section.

- 2026-08-30 Added: The measured levels and the API reference are generated. The benchmark writes a
  results file under `--results`, `tests/scripts/report_validation.py` turns the debug and
  production results into `doc/generated/validation-measured.md`, and `validation.md` includes it in
  place of a hand-maintained tier table. `tests/scripts/report_api.py` reads the 217 `!+ ... !-`
  headers the source already carries, the convention `util/getf` reads, into `doc/generated/api.md`.
  Both are deterministic, so the keystone regenerates them and requires an empty diff: a moved digit
  is now a failing command.

- 2026-08-30 Changed: Development history leaves the user documentation. The user guide's units
  paragraph stated the convention and the comparison floor instead of narrating how the code got
  there, and "retired", "formerly" and "used to be" go with it. The mutation records in
  `validation.md` stay: what was broken deliberately and how loudly a check noticed is evidence
  about the check. Incidental Genesis4 source references leave the user guide and the input
  reference, and the manual's move into its Provenance notes. Every provenance citation is kept.

- 2026-08-30 Added: `genesis4.md`, one page for everything about Genesis 1.3 Version 4 (Genesis4).
  Shared physics, what each code has that the other does not, a settings translation table, the
  conventions that differ, and file exchange. It pins the Genesis4 release it was checked against,
  so it is the only page to revisit when Genesis4 changes. The "Facts about Genesis this work pinned
  down" section moved here from `validation.md`.

- 2026-08-30 Changed: The documentation presents Lucifer as its own code. Genesis4 is named in full
  at first mention on each page and `Genesis4` after, in place of five spellings. The introduction
  replaces its "In:"/"Not in:" paragraphs with Features and Known missing features. The claim of
  being faster than Genesis4 leaves the introduction, the user guide and the README: it was one
  configuration on one machine, and it now appears only in the two places that carry the
  measurement, each naming the machine.

- 2026-08-30 Changed: The physics manual no longer carries measured levels. Its 17 Validation
  admonitions are removed and each section links to the measured record instead. The 12 Provenance
  admonitions stay, since transcription provenance is not comparison. Seven levels that lived only
  in the manual moved to `validation.md` and `reading-output.md` with their stories.

- 2026-08-30 Changed: The LaTeX manual is removed. `fel-physics.md` is the manual now, and
  `fel-physics.tex`, its `Makefile` and every reference to either are gone. The Markdown was kept
  beside the LaTeX for one commit so the two could be compared, and the comparison is done.

- 2026-08-30 Added: An introduction page and a references page. `index.md` is the site's front page:
  what Lucifer is, the three tracking methods, where to start for each kind of question, and what is
  in and out. `references.md` collects what the code implements and where each thing came from,
  every entry naming both the source and the routine that carries it. The manual keeps its citations
  in place beside the equations.

- 2026-08-30 Changed: The unaveraged mode is documented as a peer of the averaged one, not as a
  probe. The manual section retitles from "The unaveraged verification mode" and its opening states
  what the cost per step buys: the full quiver dynamics, the energy accounting the beam actually
  pays, polarization-agnostic coupling and arbitrary harmonic content. Its role as an independent
  check on the averaged path is still there, as a second paragraph rather than as the mode's name.
  The physics of the section is unchanged, and "verification mode" is swept from all eleven places
  it survived.

- 2026-08-30 Changed: The manual sheds the file format and the program. `fel-physics.tex` goes from
  1580 lines to 1384. The diagnostic-output section was 213 lines of layout, attribute vocabulary
  and reader rules that `BMAD-STATS-SPEC.md` and `reading-output.md` own normatively; it is 117
  lines of what the tracker computes and how each quantity is defined. The program, comb and
  tracking-window sections are dissolved into `user-guide.md`, which already held that content, and
  the fourteen pointers that named the deleted section now name the user guide. Two things filed
  under the program were physics and stayed: the pooled-covariance identity that builds the
  whole-window row is now a subsection of the diagnostic output, and the coherent source is a
  top-level section. Number conservation over the restructure: 103 distinct numeric values in the
  old manual, none lost.

- 2026-08-30 Changed: The README is a front door. It was 1467 lines and 26 sections, and it is now
  60: what Lucifer is, the three tracking methods, how to build and run, where it stands, and a
  table of links. Its content moved rather than being rewritten, into four new documents under
  `lucifer/doc/`. `user-guide.md` holds building, the source map, the architecture, the FEL
  element's lattice attributes, the program structure and the output inventory. `reading-output.md`
  holds the statistics file, the particle dumps and the Python side for a reader who never runs the
  program. `input-reference.md` is the normative parameter reference. `validation.md` holds the
  keystone rule, the tier table, the check sections and the measured record subsystem by subsystem.
  The saturation demo's measured story moved to the demo's own directory, where its inputs already
  lived. Every scientific-notation value in the old README was checked into its new home: none was
  lost.

- 2026-08-30 Changed: The tier digits have one home, `doc/validation.md`. The README now states the
  shape of the validation and links, rather than carrying a second copy of the numbers that could
  drift from the first.

- 2026-08-30 Changed: `program/lucifer.f90`'s input documentation went from 234 lines to 36: a group
  summary and a pointer to `doc/input-reference.md`, which is now normative. The refusal text that
  named the honored-fields table retargets in the same commit, since a refusal must be recognizable
  from its message and this one told the user where to look.

- 2026-08-30 Added: The format specifications join the tree as `lucifer/doc/BMAD-STATS-SPEC.md` and
  `lucifer/doc/BMAD-STATS-EXT-FEL.md`. The tree already shipped files claiming
  `@file_format = 'bmad-stats'`, a reader refusing other versions, and a validator citing rule
  numbers, so the definition of those bytes belongs beside them rather than in a working document a
  repository reader cannot see. The manual's stats section names the specification as the normative
  home, and the validator's docstring cites it by its path in the tree.

- 2026-08-30 Changed: Committed prose cites committed artifacts only. Every numbered finding and
  design-brief reference is gone from the manual, the README, the code comments and the scripts,
  with the load-bearing lesson inlined where it earned its line and the pointer dropped otherwise.
  `changelog.md` is append-only history, so past entries stand as written. The manual's
  citation-convention paragraph, which announced that those references pointed outside the
  repository, goes with them.

- 2026-08-30 Changed: Committed prose no longer shouts. Multi-word capital phrases used for emphasis
  are a house-style violation and are swept from the manual, the README, the scripts' docstrings and
  check names, and the `@description`, `@long_name` and `@units_note` strings the writers emit into
  every statistics file. What stays capital is what the style guide sanctions: `out_io` message
  text, the refusal strings the checks match against it, machine-parsed banners such as the
  wavefront suite's `LARGEST RELATIVE DIFFERENCE`, acronyms and code identifiers.

- 2026-08-29 Changed: The statistics file is `bmad-stats` 1.0 with the `fel` extension, the PLANNED
  VERSION RESET from the development format `lucifer-stats` 2.x. The layout was never FEL-specific,
  so the general contract now carries a general name: the root states `@file_format`,
  `@file_format_version`, `@writer`, `@extensions` and `@kinds` (an array), and the reader refuses
  an unknown version by name. The acceptance test is the format's own conformance checker,
  `tests/scripts/validate_bmad_stats.py`, program-blind, numpy and h5py only, run by the harness on
  the diagnostics file and required to report zero failures. The join key and the mask are
  machine-readable: `coords/ix_ele` carries `@indexes = 'ele'` and `coords/at_element_end` carries
  `@selects = 'element_end'`, the last two relationships a reader had to learn from prose.

- 2026-08-29 Changed: `params/` is the INPUT TREE: one subgroup per input structure the program
  honors (`global`, `beam_init` as the quiet start's honored set, `beam_param`, `imp`,
  `wavefront_init`, `wake`, `sc`, and `bmad_com` and `space_charge_com` whole), each carrying
  `@struct` naming the Fortran type, every honored component resolved after defaults as a true HDF5
  scalar. Two runs diff by their inputs and no reader needs a defaults table. `out_root` alone is
  left out: it is the run's own name, and as data it made two otherwise identical runs compare
  different, which the thread-identity check caught immediately. What the run PRODUCED is the new
  `run/` group: `p0c`, the species, `slice_spacing` and the axis lengths. Everything that is a pure
  function of other datasets declares `@derived_from`: the twiss and modes groups, `current`,
  `energy`, `sigma_energy`, the field emittances, and `beam/bunch`, which is pooled from the slice
  moments.

- 2026-08-29 Added: The per-slice envelope extremes, at every record. `rel_max` and `rel_min` are
  bunch_params_struct's per-coordinate extremes RELATIVE TO THE CENTROID over the new seven-entry
  `bmad_t` axis (the six phase-space names plus t), order statistics no moment can reconstruct,
  accumulated in the per-record sweep that already visits every particle. NaN for an empty slice.
  `plot_fel`'s beam-size panel draws the envelope band, centroid plus rel, which is what they are
  for. Checked against numpy extremes over a `dump_beam_at` file's particles at the same plane: the
  position entries match EXACTLY (same particles, and IEEE subtraction of the stored centroid is
  deterministic), the momentum entries at 2.9e-16 across the dump's unit round trip, and the t entry
  is the z entry through -dz/(beta0 c) exactly.

- 2026-08-28 Fixed: `coords/t_slice` carried a spurious factor of `beta0`, and the statistics file
  is at `@file_format_version` 2.3. The slice grid is uniform in TIME, which is provable from the
  tracker's own code: the migration invariant carries each PARTICLE's beta, and with
  `z = -beta*c*(t - t_ref)` that beta cancels at a grid point, leaving an arrival-time separation of
  `slice_spacing/c` with no beta in it. So `t_slice` is `-ct_slice/c` exactly, where it read
  `-s_slice/(beta0*c)` and was wrong by 3.9e-9. Nothing read `coords/` back, which is why nothing
  caught it, and no tier digit can move.

- 2026-08-28 Changed: The slice axis is the slice NUMBER, with three positions as variables on it,
  which is the treatment `coords/record` already had. `ct_slice` is the light-travel distance ahead
  of the reference and `t_slice` the arrival time, both exact and free of beta. `z_slice` is Bmad's
  z AT THE REFERENCE beta and says so in its description, because a particle's own offset uses its
  own beta, which is why the slice-to-bunch concatenation stores every entry beta rather than one
  number. `slice_spacing` is documented as a light-travel distance: one slice is exactly
  `window_sample` wavelengths of slippage, which is what makes the field record's rotation an
  integer index shift with no interpolation, and uniformity in `ct` is the reason it works.

- 2026-08-28 Changed: `coords/z` is `coords/s`. It holds path length along the lattice, which Bmad
  calls s, while `coords/s_element_end` held the same quantity under an `s` name with a `@long_name`
  that said "z at element end", and `lattice/s_start` and `s_end` said s all along. So one quantity
  had two names, and z was already taken twice over as the fifth entry of `coords/bmad` and the
  third of `coords/plane`. z now means only the phase-space coordinate and the longitudinal twiss
  plane.

- 2026-08-28 Changed: A zero-length element whose wake CANNOT act is skipped like any other
  zero-length element. Bmad's `scale_with_length` defaults true and `wake_mod` scales the kick by
  the element length, so at zero length it is identically zero. This is not refused, since a wake
  assigned over an element range or a class lands on zero-length members as a matter of course. But
  honoring one cost the serial interlude path, a record, an element end and a repeated `coords/s`,
  all for a kick of zero. Measured: such a run is now dataset-identical to one whose zero-length
  pipes carry no wake at all. A long-range wake has no `scale_with_length` and would act, so it
  keeps the element.

- 2026-08-28 Added: The harness tracks a lattice with zero-length wake pipes in BOTH polarities. The
  check that every repeated `coords/s` straddles an element boundary had only ever seen zero
  repeats, so it was untested. It now meets a real duplicate, at the plane where a kicking
  zero-length pipe follows an undulator.

- 2026-08-28 Fixed: Attribute shape expresses arity. `@unit_power` and a harmonic group's
  `@harmonic` are true HDF5 scalars, where the high-level Fortran layer had made them shape-(1,)
  arrays that a reader had to unwrap. `@components` and `@derived_from` are arrays of length one or
  more, so a one-component file parses exactly like a two-component one. `units_note` also states
  that a coordinate variable may repeat, and names the case.

- 2026-08-27 Fixed: `stats.h5`'s `meta/` group was three ways wrong at once, and is rebuilt at
  `@file_format_version` 2.2. **The 64 kB attribute cap.** HDF5 caps a single attribute at 64 kB
  (measured: the largest that writes is 65495 bytes, where a scalar string dataset took 3 MB), the
  echoed namelist is already 12 kB and a real lattice text 37 kB, and a failure only warned. A
  lattice under twice a real one's size would have written a file whose provenance was SILENTLY
  absent. Every text in `meta/` is a scalar string dataset now. The cost is that `meta/` no longer
  sits outside dataset-level identity comparisons for free, since `input_echo` carries `out_root`,
  so the harness excludes it by name with the reason on the line. **Completeness.** `file_text`
  reads ONE file, so `lattice_text` never was the reproducibility record it claimed to be: every
  wrapper lattice in the tree recorded a call statement while the lattice it called was absent, 91
  bytes of the diagnostics wrapper and 485 of the tier wrapper against the 2569-byte lattice. It is
  now `lattice_source`, described as the top-level file only, beside a new `n_lattice_files` from
  the parser's own tally, and the claim is withdrawn from the manual and the README: reproduction
  rests on the `lattice/` table and the input echo. Serializing the lattice was examined and
  rejected, `write_bmad_lattice_file` inlining a `grid_field` as ASCII under `one_file$` and writing
  sibling binary files otherwise, so no `output_form` is both complete and bounded. **Privacy.** A
  stats file is meant to travel, so `user` and `cwd` leave the default file behind the new
  `global%record_environment`, and `lattice_file` records a base name. Genesis records user and cwd
  unconditionally. Parity is not a reason to leak.

- 2026-08-27 Changed: The twiss planes and the normal modes are SEPARATE axes. `coords/plane` keeps
  the projected x, y and z, the new `coords/mode` takes a, b and c, and `beam/bunch/` and
  `beam/slice_twiss/` each hold nine datasets in `twiss/` and nine in `modes/`. One axis carrying
  both was one axis carrying two decompositions of one beam: `beta` read 16.65, 8.99, 2.5e-6 beside
  11.67, 6.47, 2.5e-6, a mean over the axis was meaningless, and a reader plotting all planes got
  six curves where it wanted three. `coords/mode` also states that its labels are
  eigenvector-identified rather than magnitude-sorted, which is why the harness compares mode
  emittances as a set.

- 2026-08-27 Added: The per-entry units of a centroid and a sigma live on their axis.
  `coords/bmad_unit` and `coords/wavefront_unit` are variables on those axes, and a dataset over one
  of them carries `@unit_of_axis` and `@unit_power` (1 for a centroid, 2 for a second moment) beside
  the human `@unit` string, which is a comma list nothing can parse. Also: a root `@kinds`
  enumerating the group vocabulary, `@dtype_hint = bool` on every int8 flag so the boolean
  convention is something a dataset says rather than a rule to pattern-match, and `@plot_against` on
  `coords/record` and `coords/element_end` naming `z` and `s_element_end`, which is information only
  the writer has.

- 2026-08-27 Added: Four provenance checks in `check_diagnostics.py`. No attribute anywhere near the
  64 kB cap. Every text in `meta/` a dataset. `n_lattice_files` reporting the wrapper lattice's
  second file, which is the case that was broken. And no machine-local value in a default run, with
  `global%record_environment` restoring them.

- 2026-08-26 Changed: The statistics file's axis vocabulary is complete, at `@file_format_version`
  2.1, so a reader guesses nothing. EVERY NAME IN `@axes` NOW RESOLVES TO A `coords/` DATASET, the
  trailing label axes included: `bmad` and `bmad_col` for the six phase-space coordinates,
  `wavefront` and `wavefront_col` for the four field moments, `plane` for the six twiss planes. The
  two sides of a square matrix are named apart on purpose, so selecting the (x, pz) entry needs no
  rule rather than a dedupe. THE RECORD NUMBER IS THE AXIS, `coords/record`, with `z` demoted to a
  variable on it: `z` repeats wherever two records land on one plane, and a selection on a repeating
  index answers silently wrong. The element-end axis gains its own coordinates, `coords/element_end`
  and `coords/s_element_end`, and the lattice table's axis is now `ele` with `coords/ele` beside it,
  which ends the collision where `ix_ele` named two axes of different length. `coords/ix_ele` stays
  the per-record join key. Every dataset also carries `@long_name`, since `@description` is a
  sentence and an axis label wants three words, and every group carries `@kind` and `@description`.
  `params/` holds true HDF5 scalars rather than shape-(1,) arrays. `t_slice` carries
  `@head_direction` too, and a `sigma` matrix carries `@unit_of_axis` and `@unit_power` beside the
  human unit string, which no reader could parse. The version is a development marker and is refused
  outright, with no compatibility machinery for older files. It resets to 1.0 at the first external
  release.

- 2026-08-26 Changed: The six twiss planes of `beam/slice_twiss/` and `beam/bunch/` are an AXIS
  rather than six groups. One `twiss/` subgroup per set holds nine datasets over `coords/plane`, so
  108 datasets became 18 and no group is named after a coordinate. A group named `z` beside a `z`
  coordinate is something xarray and netCDF both refuse. The names stay `bunch_params_struct`'s, as
  labels now, so the mapping to Bmad's struct is exact and machine-readable. They sit in a subgroup
  because one of them is `sigma`, and the covariance matrix beside them is `sigma` too.

- 2026-08-26 Added: `field/@components` and `field/@harmonics` name what the children of `field/`
  are, and `total/@derived_from` names what it sums, so a reader adding up the children cannot take
  the always-written derived sibling for a component and double-count. `@components` was specified
  when 2.0 landed and never written.

- 2026-08-26 Added: Two structural checks in `check_diagnostics.py`. The acceptance test is a
  GENERIC LOAD: label every dimension of every dataset from `@axes` alone, failing if a name does
  not resolve to a coordinate, if a dimension has no name, if a length disagrees with its
  coordinate, or if one dataset names an axis twice. Nothing in it knows a dataset name, which is
  the property being checked. The second holds the record axis: `z` non-decreasing, and every
  repeated `z` straddling an element boundary, since a repeat inside one element would be a defect
  in the walk that demoting `z` to a variable would otherwise hide. The same check runs on the
  three-element line in `check_program.py`, where every comb comparison matches rows by `z`.

- 2026-08-25 Changed: The statistics file `<out_root>.stats.h5` describes itself, at
  `@file_format_version` 2.0. Every dataset carries `@unit`, `@description` and `@axes`, the last
  naming the `coords/` datasets its dimensions run over, so a reader needs no table of names:
  `lucifer/tests/scripts/read_stats.py` is the one reader the tree uses and it hard-codes nothing.
  Units stay DOCUMENTATION, never a factor to apply. Five groups replace the old flat layout:
  `coords/` holds every axis once (including the SLICE axis, which the file never had, with
  `@head_direction` publishing which end of the index is the window head), `params/` holds every
  scalar as data so nothing is scraped out of the echoed namelist, `beam/slice/` the per-record
  sufficient statistics with `sigma` at its natural `(nz, ns, 6, 6)` rank, `beam/slice_twiss/` and
  `beam/bunch/` the evaluated Bmad bunch_params on the element-end grid, and `field/` one group per
  component and per harmonic, each with its own always-written `total/`. No dataset's meaning now
  depends on what else the file holds: `field/power` used to become a sum when a second polarization
  was live. Not-computed is NaN rather than a zero that reads as an answer. `element_end/` is gone:
  an element end is always a record, and `coords/at_element_end` marks it, which removes a
  duplicated copy of every element-end quantity. `charge_tot`, `n_particle_tot` and `beam/s` are
  gone too, being other datasets under second names. The provenance group is `meta/`, lower case
  with the rest.

- 2026-08-25 Added: The statistics file carries a `lattice/` table, one row per tracked element
  indexed by `coords/ix_ele`, so a layout plot needs nothing but the file: name, key, s_start,
  s_end, l, ds_step, is_fel, fel_tracking, b_max, aw as the physics used it, l_period, ku, helical,
  k1, tilt, z_offset. Genesis writes its lattice as per-step arrays; a table joined through the
  element index says the same thing without a second copy of the record axis. `beam/slice/` also
  gains `current`, `energy` in eV and `sigma_energy`, which every consumer used to re-derive.

- 2026-08-25 Changed: An element end is always a stats record, whatever `global%comb_ds_save` says.
  Bmad's comb semantics drop the comb entirely at a negative value; here that leaves the element
  ends, because the file now carries one record axis with a mask rather than a second axis. A
  `comb < 0` run therefore writes a file whose every record is an element end, at the positions an
  every-record run puts them.

- 2026-08-25 Fixed: The first stats record of a run said it sat in an uninitialized element rather
  than at the entry face. The debug build zeroed the stack, which is the right answer by accident,
  so only the production build showed it, and only the new join check between `coords/ix_ele` and
  the `lattice/` table could see it at all.

- 2026-08-25 Fixed: `hdf5_write_dataset_int_rank0` and `hdf5_write_dataset_real_rank0` wrote an
  uninitialized local to the file and then copied it back over the CALLER's variable, a reader's
  body in a writer. Neither had a caller in the tree until the stats file grew a group of scalars,
  and the symptom was memory corruption in the caller rather than a wrong number in the file. Both
  now write the value they were given, and `intent(in)` makes the direction structural.

- 2026-08-25 Changed: Lucifer reads and writes openPMD and nothing else. A particle dump is
  `<out_root>-final.beam.h5` and a field dump `<out_root>-final.wf.h5`, and the format knobs
  `beam_formats` and `wavefront_formats` are gone with no alias. A file that is not openPMD is
  refused on import, with the conversion command in the message.
  `lucifer/tests/scripts/convert_genesis.py` converts particles and fields between the Genesis
  format and openPMD in either direction, and the validation harness converts the Genesis reference
  dumps once per chain at its boundary, so both codes still start from the same state (measured: the
  field bit-identical, the particles at 3e-16 steady state and 8e-15 over 32 slices). The slice
  partition is now the standard's own `particlePatches`, one patch per slice with an empty slice as
  a patch of no particles, so the seven `fel*` root attributes are gone: the patch count is the
  window, `one4one` is what the weights say, and the wavelength, the slice spacing and the beamlet
  size come from the deck. Reading a dump with no `lambda0` is refused rather than defaulted, since
  a wrong wavelength rescales every phase in the run.

- 2026-08-25 Fixed: A particle dump now carries the whole ponderomotive phase. The chart splits it
  into a per-beam reference phase and a per-particle lag, and no dump format has anywhere to put the
  reference, so every reader restarts it at zero. The writer folds the reference into the lag it
  writes, which makes the file's time coordinate `-theta/(ks c)` and a restart exact. Without the
  fold a mid-line restart placed the beam at a different phase against the same dumped field, which
  the windowed-composition check measured at 2.1e-2 and now measures at 3.7e-14.

- 2026-08-25 Fixed: `hdf5_write_beam` writes its `particlePatches` records as datasets even where
  every patch holds the same particle count. Bmad's dataset writer collapses an all-equal array to a
  constant-value group, which is a legal openPMD record component and not a legal patch list, so a
  single-patch file, or any file whose patches held equal counts, came back with no partition at
  all. `hdf5_read_beam` names that form rather than reading zero particles from it.

- 2026-08-25 Changed: The eleven benchmark tiers are re-recorded. Both codes still start from the
  same state, but the tracker now reads it through a conversion, which costs a multiply and a
  divide: the initial field is bit-identical and the initial particles move in their last digits
  (3e-16 steady state, 8e-15 over 32 slices). Each tier's digits then move by that times its own
  sensitivity, measured here by perturbing the input by 1e-15 and rerunning: 2.6e4 for the averaged
  FEL core, and saturating at ~1e-5 for the unaveraged mode, whose final-field phase is chaotic and
  whose recorded digits are therefore only reproducible on a bit-identical input. tier1 1.825901e-06
  -> 1.825899e-06, tier1_unavg 6.933979e-02 -> 6.934613e-02, tier2_genesis 1.771895e-05 ->
  1.771890e-05, tier2_bmad 5.001254e-02, td1 8.467690e-07, td2_genesis 2.398226e-06, td2_bmad
  4.127587e-02, tdsase 2.292906e-06 -> 2.292496e-06, tdsc 2.440477e-04, tdwk 8.708129e-07,
  weight_split 3.508953e-13 -> 3.532394e-13, all on the debug tree. The production tree lands at the
  same digits except where the build reaches: tier1_unavg 6.934017e-02, td2_genesis 2.397983e-06,
  tdwk 8.708128e-07, weight_split 3.536001e-13. Every tolerance is unchanged.

- 2026-08-25 Changed: A Lucifer run's particle dumps are openPMD by default
  (`<out_root>-final.beam.h5`), so a beam with per-particle weights now survives a dump and a
  restart. Genesis `.par.h5` holds one current per slice, and writing a nonuniform-weight beam to it
  is refused rather than silently returning a uniform beam on read. Both dump kinds now take a LIST
  of formats instead of an enum, `beam_formats` and `wavefront_formats`, so a third code costs a
  token rather than another combination. `wavefront_format = 'both'` is retired with no alias, and
  `beam_file` accepts either format by signature.

- 2026-08-24 Changed: Running Lucifer's validation harness now needs an openPMD-beamphysics checkout
  carrying `beamphysics/wavefront/openpmd.py` (`../openPMD-beamphysics` by default), and the
  harmonics section refuses without it. The Python side of the wavefront round trip was a patch
  carried in `lucifer/openpmd/`. It has landed upstream, so the patch is removed and the checks
  exercise `Wavefront.from_openpmd` and `write_openpmd` directly. The Fortran reader is now also
  checked against Python-written files.

- 2026-08-23 Changed: Lucifer's terminal output is formatted for humans: a framed configuration
  header, a progress table with SI-prefixed values and fixed numeric columns, and a completion block
  listing the files written with their sizes. The progress row now carries power, energy and
  bunching in every comb mode. Do not parse stdout. Machine-readable output goes to files, with the
  ALL-CAPS refusal texts the one documented exception.

- 2026-08-23 Added: Lucifer writes the distribution-import moments and per-slice current profile to
  `<out_root>.import.txt`, and one row per slice-migration event to `<out_root>.migration.txt`. Both
  data streams previously went to stdout.

- 2026-08-23 Added: Radiation power, energy, on-axis intensity and bunching per slice are now in
  Lucifer's `element_end/` stats group, so a run with `comb_ds_save < 0` (no per-record rows kept)
  still has these quantities at element ends. Bmad's comb semantics are unchanged.

- 2026-08-23 Changed: A 131-slice Lucifer run finishes in 126.9 s instead of 137.7 s, with
  utilization up from 931% to 1048%. The element-end whole-window bunch statistics are now assembled
  from the per-slice moments by the pooled-covariance identity instead of concatenating every
  particle in the time window into one bunch and running the full 6D moments and Twiss on it. That
  removes 110 million single-threaded particle visits, 16.5% of the run's wall clock. Agreement with
  the particle sum measured at 4.0e-12 / 5.0e-11 on two physical configurations.

- 2026-08-22 Fixed: `util/searchf.py` (getf/listf/create_searchf_namelist): the interface-end regex
  was `end\s+ interface` (a stray space requiring two whitespace characters), so a bare `interface`
  block made the scanner swallow the rest of the file. Every routine after such a block was missing
  from `searchf.namelist` and invisible to getf/listf wherever an index file existed. Directories
  with tracked index files may want to regenerate them with `util/create_searchf_namelist`.

- 2026-08-22 Changed: Lucifer messages appear as routine-tagged, severity-tagged blocks, and the old
  `fel_track_test:` stdout prefixes are gone. The messages go through `out_io` (Bmad's standard
  message system). Data lines that scripts parse (import moments/currents, progress, file listings)
  stay bare and full-precision.

- 2026-08-22 Added: Lucifer, an FEL tracker validated against Genesis 1.3 Version 4, as a top-level
  program directory (`lucifer/`, executable `lucifer`, library `liblucifer`). Time-dependent SASE
  and seeded tracking with slippage on Bmad lattices (wiggler/undulator elements), wakes and space
  charge, distribution import, harmonic fields, an unaveraged verification mode, openPMD wavefront
  I/O, and a validation harness (`lucifer/tests/run_fel_benchmark.sh`). Physics manual in
  `lucifer/doc/fel-physics.tex`.
