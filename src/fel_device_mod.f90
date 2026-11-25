!+
! Module fel_device_mod
!
! Fortran side of the device seam. This is the only module that calls the C interface of
! lucifer_device.h. One backend file sits behind that interface per build: the Metal
! backend where the toolchain can carry it, and a stub that refuses in every other build.
! A macOS build whose Objective-C++ compiler is a GNU one also gets the stub.
!
! The chart conversions, the residency bookkeeping, the device role in the lockstep
! instrument and the refusals all live here. No Metal type or call appears outside
! device/lucifer_metal.mm, and no luc_dev call appears outside this module.
!
! The FP64 quantities the instrument's rows compare against (the roll-off, the source
! deposit, the median) are fel_fp32_mod's module procedures, called from here. They
! transcribe fel_field_step's conventions. A second copy here would have to be found and
! changed whenever a convention changes.
!
! The device chart: Transverse coordinates and the energy offset are FP32. The
! longitudinal state is a 64-bit fixed-point phase in ticks of 2 pi / 2^32, held off a
! static FP64 per-slice reference z_ref. The conversions are exact FP64 both ways:
!
!   up:    goff = gamma - gamma0,  uphase = nint((ks z / beta - ks z_ref) * ticks)
!   down:  gamma = gamma0 + goff, pz = (sqrt(gamma^2-1) - p0_mc)/p0_mc,
!          z = beta (z_ref + delta / ks) with delta = uphase / ticks
!
! The down form is fel_advance's own exit chart z = -beta (phi0 - theta)/ks with
! theta = phi0 + ks z_ref + delta. So the boundary is the CPU chart evaluated in FP64.
! Bucket wraps in the accumulator are exact integer arithmetic. fel_device_setup asserts
! that exactly on the device itself, not to a tolerance.
!
! The kernels reformulate the energy offset, the detuning difference and the base rotator
! times a small angle as fel_fp32_mod does. The fixed-point phase replaces that module's
! FP32 residual dzr, whose ulp floor forces a moving reference there. With a uniform
! 1.5e-9 rad quantum the reference stays static for a whole element.
!
! Two modes: The averaged FEL step uses the chart above. The unaveraged step uses the same
! buffers in its own chart. There px and py carry the kinetic transverse momenta ux and uy
! instead of Bmad's. The phase accumulator carries ks (tau - tau_ref) instead of the
! whole theta. dev%unavg says which chart the staging and the readback use. The
! fel_device_unavg_* routines carry the rest. docs/validation.md (val-device-unaveraged)
! records what that mode's kernels transcribe and what they cost.
!
! Two roles: With fp32_check off, the device is the run inside averaged FEL elements. Beam
! and field upload at element entry, stay resident through the element, and come back at
! the comb's stats positions and at the element end. fel_track_line_mod owns that schedule.
! With fp32_check = 'lockstep' or 'freerun', the device takes the CPU twin's role in the
! instrument. The FP64 path runs untouched and the device advances the same step from the
! shared state. The rows, guard, stream and ceilings are fel_fp32_mod's own, with the
! device's arithmetic under test. The guard column is then the median per-step phase
! increment in ticks of the fixed-point quantum instead of in FP32 ulps. The same floor
! applies.
!
! The device deposit accumulates in fixed point, so two runs of one input file agree bit for
! bit. Integer addition is associative and commutative and float addition is neither. So
! the order threads reach a cell cannot change the answer. Both reference backends deposit
! in floats and are not reproducible (manual/GPU.md, gpu/metal-engine 4919b01). A float
! deposit here gave two runs 2.0e-7 apart on a field power (docs/validation.md, val-device).
! That is far inside the ceilings, but no device output could then be asserted exactly.
!
! The field set: The resident field holds every member of the run's set (the fundamental
! and its harmonics, on one grid). Each member has one plane (Ex), or two (Ex, Ey) when two
! polarizations are live. The routines here take the set as ff(:), the fel_field_struct of
! each member in set order. The step's constants carry each member's harmonic, coupling
! and deposit scale, and the element's polarization pair (fel_device_par_struct). Every
! member rides the one fixed-point phase, at h times it, and every plane slips together,
! as on the CPU. With one member and one plane this is the single-field path.
!-

module fel_device_mod

use fel_beam_mod
use fel_field_mod
use fel_fp32_mod
use fel_record_mod
use wavefront_mod

use, intrinsic :: iso_c_binding
use, intrinsic :: ieee_exceptions, only: ieee_usual, ieee_get_flag, ieee_set_flag

implicit none

! Ticks of phase: 2^32 per radiation period, the fixed-point quantum. The FP64 forms here
! are exact. The kernels carry their own FP32 roundings of the same constants, and the
! instrument's rows include them.

real(rp), parameter :: fel_dev_ticks_per_rad$ = 4294967296.0_rp / twopi
real(rp), parameter :: fel_dev_rad_per_tick$ = twopi / 4294967296.0_rp

! The field set's size bound, LUC_DEV_MAX_FIELD in lucifer_device.h and the
! harmonics(9) list's length. The two mirrors move together.

integer, parameter :: fel_dev_max_field$ = 9

! The deposit's fixed-point constants. The accumulator is a signed 64-bit integer built
! from two 32-bit atomic words. The scale is a power of two, so it and its reciprocal are
! exact. fel_dev_dep_room$ leaves two bits above the sign for the modular head.
! fel_dev_gamma_floor$ is the divisor on the lowest loaded gamma that gives the gamma the
! bound assumes a particle can fall to. An FEL extracts of order rho, a part in a
! thousand, so a factor of eight is conservative and costs three of the bound's spare bits.

real(rp), parameter :: fel_dev_dep_room$ = 4.611686018427388e18_rp   ! 2^62
real(rp), parameter :: fel_dev_gamma_floor$ = 8.0_rp

! Below this many bits between the quantum and the FP32 spacing of the bound, the fixed
! point is no finer than the float accumulation it replaces. The run is then refused at
! the first step, before anything converts (fill_device_par in fel_track_mod).

integer, parameter :: fel_dev_dep_bits_min$ = 8

! Fraction of the field's energy the FP32 transform pair loses each time it runs, always
! in one direction: about 0.17 of an FP32 quantum a butterfly stage, over the
! 2 log2(ngrid) stages of a forward and an inverse transform. docs/validation.md
! (val-device-unaveraged) holds the fit over grids 64 to 512. The run header projects an
! input file's loss from it.

real(rp), parameter :: fel_dev_stage_loss$ = 0.17_rp / 16777216.0_rp   ! 0.17 * 2^-24

! The pass slots of lucifer_device.h, and their names for the report. The two mirrors
! move together, as the parameter struct's do.

integer, parameter :: fel_dev_pass_n$ = 10
character(10), parameter :: fel_dev_pass_name$(fel_dev_pass_n$) = &
        [character(10):: 'transverse', 'push', 'zero', 'deposit', 'filter', 'solve', &
                         'quiver', 'kick', 'spont', 'tau']

! The bank slots the spectral propagator's crossed planes wait in on the device,
! LUC_DEV_BANK_SLOTS in lucifer_device.h. The two mirrors move together.

integer, parameter :: fel_dev_bank_slots$ = 8

!+
! Struct fel_device_par_struct
!
! One step's constants for luc_dev_step, mirroring luc_dev_step_par of
! lucifer_device.h field for field (all doubles, then the 32-bit ints).
!
! Note: Editing either mirror alone skews the layout silently. Edit both together.
!-

type, bind(c) :: fel_device_par_struct
  real(c_double) :: dz, ks, ku, aw, qres, e0, gam0, p0_mc
  real(c_double) :: kx, ky, ax, ay, cos_t, sin_t
  real(c_double) :: k1x, k1y, gridmax, dgrid
  real(c_double) :: harm(fel_dev_max_field$)    ! Per member: the harmonic number as a factor.
  real(c_double) :: rtmp(fel_dev_max_field$)    ! Per member: fc(h) / (sqrt(2) m_e).
  real(c_double) :: scl_w(fel_dev_max_field$)   ! Per member: fel_field_step's scl_w at h.
  real(c_double) :: pol_re(2), pol_im(2)        ! The element's polarization pair.
  real(c_double) :: dep_scale                   ! Deposit's fixed-point scale [ticks per V/m].
  real(c_double) :: dep_gam_floor               ! The gamma the deposit's bound assumes.
  integer(c_int) :: first, helical, mutate, source_filter, nfield, npol
  integer(c_int) :: wake                        ! The push adds the chamber wake's decrement.
  integer(c_int) :: spectral                    ! The spectral propagator's kernel pass (fel_spectral_mod).
  integer(c_int) :: n_per                       ! Beam slices a field plane spans (fel_field_sample).
  integer(c_int) :: pad2
end type

!+
! Struct fel_device_slip_par_struct
!
! One slip pass of the spectral propagator for luc_dev_tau_slip, mirroring
! luc_dev_slip_par of lucifer_device.h field for field: the ramp's two shifts in field
! planes, the crossing count, 0 or 1, and the bank slot the crossed plane goes to.
! Editing either mirror alone skews the layout silently.
!-

type, bind(c) :: fel_device_slip_par_struct
  real(c_double) :: s_a = 0, s_b = 0
  integer(c_int) :: n_cross = 0, slot = 0
end type

!+
! Struct fel_device_unavg_par_struct
!
! One unaveraged record step's constants for luc_dev_unavg_step, mirroring
! luc_dev_unavg_par of lucifer_device.h field for field (all doubles, then the
! 32-bit ints). Editing either mirror alone skews the layout silently.
!-

type, bind(c) :: fel_device_unavg_par_struct
  real(c_double) :: dsub, ks, ku, aw
  real(c_double) :: gam0, beta0, g0inv2
  real(c_double) :: cos_t, sin_t, gridmax, dgrid
  real(c_double) :: ax, ay                      ! The element's offset [m].
  real(c_double) :: kxb, kyb                    ! Bmad's kx and the field's ky [1/m].
  real(c_double) :: kick_bx, kick_by            ! The kicks as a uniform field [1/m].
  real(c_double) :: scl_u                       ! fel_unavg_step's own source scale.
  real(c_double) :: m_electron                  ! The kick's divisor [eV].
  real(c_double) :: dep_scale
  real(c_double) :: dep_u_bound                 ! The largest |j|/u_s the bound assumes.
  real(c_double) :: spont_fac                   ! Joules per unit sum|src|^2.
  integer(c_int) :: nsub, first, helical, mutate
  integer(c_int) :: pstride                     ! Planes a polarization block spans, pad included.
  integer(c_int) :: field_general               ! An offset, a kx or a kick: the general field.
end type

!+
! Struct fel_device_struct
!
! The device run state: the knob's answer, the residency flag the walk consults, the
! static per-slice references, the kernel-upload key (fp32_kernel_cache's key), and
! the staging arrays the transfers reuse. su0 holds the previous step's phase
! accumulators for the instrument's guard statistic.
!-

type fel_device_struct
  logical :: on = .false.               ! A backend is armed for this run.
  ! resident means the device state is the run. Only the production role sets it, and the
  ! walk's readbacks key on it. The twin's carried freerun state has its own flag,
  ! twin_live. A readback of twin state into the FP64 arrays would make the instrument
  ! steer the run it observes.
  logical :: resident = .false.         ! Production role: beam and field live on the device.
  ! The unaveraged mode's residency reads the same seven particle buffers in its own
  ! chart, so the flag says which chart the staging and the readback use. z_ref then
  ! holds the slice's mean lag tau [m] rather than its mean z.
  logical :: unavg = .false.            ! The resident element is an unaveraged segment.
  integer :: nsub = 0                   ! Substeps a record step, this segment's.
  real(rp) :: spont_prev = 0            ! The element's banked spontaneous energy, last read.
  logical :: twin_live = .false.        ! Instrument role: the freerun twin state carries.
  integer :: nslice = 0, npart = 0, ngrid = 0
  integer :: nfield = 1, npol = 1       ! The set: members, and planes per member.
  ! The record along tau: the window's planes and, under the spectral propagator
  ! (fel_spectral_mod), the pad's free and sponge planes after them, n_t in all.
  logical :: spectral = .false.         ! The spectral propagator runs on the device.
  integer :: nplane = 0, nfree = 0, nsponge = 0, n_t = 0
  real(rp), allocatable :: tau_key(:,:) ! Factor-table upload key along tau, (5, nfield): the
                                        !   step, the length, k0, dk and 0 for the kernel's
                                        !   table or 1 for the remainder's.
  complex(c_float_complex), allocatable :: sax(:)   ! Staging for one member's factors along tau.
  type (fel_device_par_struct) :: par_last   ! The last step's constants and its entry phase,
  real(rp) :: phi0_last = 0                  !   for the twin's rows after the walk's spectral step.
  integer, allocatable :: harm(:)       ! Each member's harmonic number.
  real(rp), allocatable :: z_ref(:)     ! Static FP64 longitudinal reference per slice [m].
  real(rp), allocatable :: k_key(:,:)   ! Propagator upload key, (4, nfield).
  character(64) :: name = ''            ! The device, for the log line.
  logical :: wrap_exact = .false.       ! The exact-wrap assertion's verdict.
  logical :: timing = .false.           ! Per-pass timing is on, one encoder a pass.
  integer :: dep_mutate = 0             ! Deposit scale shift in bits, a check's hook.
  ! The deposit's fixed-point bound: the whole beam's charge over the gamma floor,
  ! which is every particle landing in one cell of one slice after migration has
  ! concentrated it. Everything but the step's own scl_w and roll-off, which are the
  ! element's and are applied per step.
  real(rp) :: dep_qbound = 0
  logical :: dep_told = .false.       ! The deposit scale's origin line is out.
  real(rp) :: dep_gam_floor = 0       ! The gamma the deposit bound was built on.
  logical :: dep_breach = .false.     ! A readback found a particle under it.
  integer :: nstep = 0                  ! Device steps encoded this run.
  ! The instrument's per-member record: the worst phasor, source and field divergence of
  ! each member over the run. The footer prints it when the set has more than one member,
  ! since the ten-column stream carries only the worst over members.
  real(rp), allocatable :: worst_h(:,:) ! (3, nfield).
  ! Staging, sized once: per-slice particle arrays padded to npart with zero-weight
  ! entries, one field plane, and the per-slice phase rotators per member. The device
  ! takes a rectangular array. The padding radiates nothing and is never read back.
  real(c_float), allocatable :: sx(:), spx(:), sy(:), spy(:), sg(:), sw(:)
  integer(c_int64_t), allocatable :: su(:)
  integer(c_int64_t), allocatable :: su0(:,:)
  complex(c_float_complex), allocatable :: se(:,:), sbase(:), sbdep(:)
end type

! The C interface, lucifer_device.h. One implementation per build sits behind it.

interface

  function luc_dev_available (name, name_len, reason, reason_len) &
                              bind(c, name = 'luc_dev_available') result (ok)
    import c_char, c_int
    character(kind=c_char) :: name(*), reason(*)
    integer(c_int), value :: name_len, reason_len
    integer(c_int) ok
  end function

  subroutine luc_dev_backend (kind, kind_len) bind(c, name = 'luc_dev_backend')
    import c_char, c_int
    character(kind=c_char) :: kind(*)
    integer(c_int), value :: kind_len
  end subroutine

  function luc_dev_init (nslice, npart, ngrid, nfield, npol, nplane, nfree, nsponge, spectral, &
                         reason, reason_len) bind(c, name = 'luc_dev_init') result (ierr)
    import c_char, c_int
    integer(c_int), value :: nslice, npart, ngrid, nfield, npol, nplane, nfree, nsponge, spectral
    integer(c_int), value :: reason_len
    character(kind=c_char) :: reason(*)
    integer(c_int) ierr
  end function

  subroutine luc_dev_close () bind(c, name = 'luc_dev_close')
  end subroutine

  subroutine luc_dev_resize_particles (npart) bind(c, name = 'luc_dev_resize_particles')
    import c_int
    integer(c_int), value :: npart
  end subroutine

  subroutine luc_dev_upload_slice (is, n, x, px, y, py, goff, uphase, w) &
                                   bind(c, name = 'luc_dev_upload_slice')
    import c_int, c_float, c_int64_t
    integer(c_int), value :: is, n
    real(c_float) :: x(*), px(*), y(*), py(*), goff(*), w(*)
    integer(c_int64_t) :: uphase(*)
  end subroutine

  subroutine luc_dev_download_slice (is, n, x, px, y, py, goff, uphase) &
                                     bind(c, name = 'luc_dev_download_slice')
    import c_int, c_float, c_int64_t
    integer(c_int), value :: is, n
    real(c_float) :: x(*), px(*), y(*), py(*), goff(*)
    integer(c_int64_t) :: uphase(*)
  end subroutine

  subroutine luc_dev_upload_field_slice (im, ip, is, e) bind(c, name = 'luc_dev_upload_field_slice')
    import c_int, c_float_complex
    integer(c_int), value :: im, ip, is
    complex(c_float_complex) :: e(*)
  end subroutine

  subroutine luc_dev_download_field_slice (im, ip, is, e) bind(c, name = 'luc_dev_download_field_slice')
    import c_int, c_float_complex
    integer(c_int), value :: im, ip, is
    complex(c_float_complex) :: e(*)
  end subroutine

  subroutine luc_dev_zero_field_slice (im, ip, is) bind(c, name = 'luc_dev_zero_field_slice')
    import c_int
    integer(c_int), value :: im, ip, is
  end subroutine

  subroutine luc_dev_download_source_slice (im, is, s) bind(c, name = 'luc_dev_download_source_slice')
    import c_int, c_float_complex
    integer(c_int), value :: im, is
    complex(c_float_complex) :: s(*)
  end subroutine

  subroutine luc_dev_set_kernel (im, expk) bind(c, name = 'luc_dev_set_kernel')
    import c_int, c_float_complex
    integer(c_int), value :: im
    complex(c_float_complex) :: expk(*)
  end subroutine

  subroutine luc_dev_set_filter (im, sig) bind(c, name = 'luc_dev_set_filter')
    import c_int, c_float_complex
    integer(c_int), value :: im
    complex(c_float_complex) :: sig(*)
  end subroutine

  subroutine luc_dev_set_tau_kernel (im, ax) bind(c, name = 'luc_dev_set_tau_kernel')
    import c_int, c_float_complex
    integer(c_int), value :: im
    complex(c_float_complex) :: ax(*)
  end subroutine

  function luc_dev_tau_slip (sp, reason, reason_len) bind(c, name = 'luc_dev_tau_slip') result (ierr)
    import c_char, c_int
    import fel_device_slip_par_struct
    type (fel_device_slip_par_struct) :: sp
    character(kind=c_char) :: reason(*)
    integer(c_int), value :: reason_len
    integer(c_int) ierr
  end function

  subroutine luc_dev_download_bank (im, ip, slot, e) bind(c, name = 'luc_dev_download_bank')
    import c_int, c_float_complex
    integer(c_int), value :: im, ip, slot
    complex(c_float_complex) :: e(*)
  end subroutine

  subroutine luc_dev_set_slice_phases (base, base_dep) bind(c, name = 'luc_dev_set_slice_phases')
    import c_float_complex
    complex(c_float_complex) :: base(*), base_dep(*)
  end subroutine

  subroutine luc_dev_set_wake (dg) bind(c, name = 'luc_dev_set_wake')
    import c_float
    real(c_float) :: dg(*)
  end subroutine

  function luc_dev_step (par, cret_ticks, reason, reason_len) &
                         bind(c, name = 'luc_dev_step') result (ierr)
    import c_char, c_int, c_int64_t
    import fel_device_par_struct
    type (fel_device_par_struct) :: par
    integer(c_int64_t), value :: cret_ticks
    character(kind=c_char) :: reason(*)
    integer(c_int), value :: reason_len
    integer(c_int) ierr
  end function

  subroutine luc_dev_sync () bind(c, name = 'luc_dev_sync')
  end subroutine

  function luc_dev_unavg_begin (nsub, reason, reason_len) &
                                bind(c, name = 'luc_dev_unavg_begin') result (ierr)
    import c_char, c_int
    integer(c_int), value :: nsub, reason_len
    character(kind=c_char) :: reason(*)
    integer(c_int) ierr
  end function

  function luc_dev_unavg_step (par, fq, cbase, reason, reason_len) &
                               bind(c, name = 'luc_dev_unavg_step') result (ierr)
    import c_char, c_int, c_float, c_float_complex
    import fel_device_unavg_par_struct
    type (fel_device_unavg_par_struct) :: par
    real(c_float) :: fq(*)
    complex(c_float_complex) :: cbase(*)
    character(kind=c_char) :: reason(*)
    integer(c_int), value :: reason_len
    integer(c_int) ierr
  end function

  function luc_dev_unavg_spont () bind(c, name = 'luc_dev_unavg_spont') result (u)
    import c_double
    real(c_double) u
  end function

  function luc_dev_unavg_remainder (first, reason, reason_len) bind(c, name = 'luc_dev_unavg_remainder') &
                                   result (ierr)
    import c_int, c_char
    integer(c_int), value :: first, reason_len
    character(kind=c_char) :: reason(*)
    integer(c_int) ierr
  end function

  function luc_dev_field_energy_mark (which, reason, reason_len) bind(c, name = 'luc_dev_field_energy_mark') &
                                     result (ierr)
    import c_int, c_char
    integer(c_int), value :: which, reason_len
    character(kind=c_char) :: reason(*)
    integer(c_int) ierr
  end function

  subroutine luc_dev_field_energy (which, u_window, u_pad) bind(c, name = 'luc_dev_field_energy')
    import c_int, c_double
    integer(c_int), value :: which
    real(c_double) u_window, u_pad
  end subroutine

  subroutine luc_dev_download_g0 (is, n, g0) bind(c, name = 'luc_dev_download_g0')
    import c_int, c_float
    integer(c_int), value :: is, n
    real(c_float) :: g0(*)
  end subroutine

  function luc_dev_dep_fault () bind(c, name = 'luc_dev_dep_fault') result (ierr)
    import c_int
    integer(c_int) ierr
  end function

  function luc_dev_wrap_check (bucket_ticks) bind(c, name = 'luc_dev_wrap_check') result (ierr)
    import c_int, c_int64_t
    integer(c_int64_t), value :: bucket_ticks
    integer(c_int) ierr
  end function

  function luc_dev_seconds () bind(c, name = 'luc_dev_seconds') result (s)
    import c_double
    real(c_double) s
  end function

  function luc_dev_bytes () bind(c, name = 'luc_dev_bytes') result (b)
    import c_int64_t
    integer(c_int64_t) b
  end function

  function luc_dev_tau_lines () bind(c, name = 'luc_dev_tau_lines') result (n)
    import c_int
    integer(c_int) n
  end function

  function luc_dev_timing (on, reason, reason_len) bind(c, name = 'luc_dev_timing') result (ierr)
    import c_int, c_char
    integer(c_int), value :: on, reason_len
    character(c_char) reason(*)
    integer(c_int) ierr
  end function

  function luc_dev_pass_seconds (sec, count, n) bind(c, name = 'luc_dev_pass_seconds') result (early)
    import c_int, c_double, c_int64_t
    real(c_double) sec(*)
    integer(c_int64_t) count(*)
    integer(c_int), value :: n
    integer(c_int) early
  end function

end interface

! from_c is private. Every caller is in this module.

private from_c

contains

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_query (usable, device, reason, backend)
!
! Routine to report what device backend this build carries, without arming anything.
! luc_dev_available is the one call a stub build answers. It allocates nothing, so this
! routine is safe in every build. The usage banner reports its answer, and a caller reads
! it to decide whether to ask for a device, and by which name.
!
! Two things make a backend unusable. A build compiled against the stub carries none.
! A build carrying the Metal backend can still run on a machine with no Metal device or
! no unified memory. The reason distinguishes the two.
!
! Note: Key on this answer and not on the platform. A platform test skips the device on a
! machine that has one.
!
! The floating-point exception flags are saved and restored across the call. Metal's
! device enumeration can raise the overflow flag. A program whose last act is this query
! would then report a signalling overflow at exit, charging the framework's arithmetic
! to the run.
!
! Output:
!   usable  -- logical: True if run.device = backend would be accepted here.
!   device  -- character(*): The device's own name, or 'none' when there is no backend.
!   reason  -- character(*): Why it is unusable. Blank when usable is True.
!   backend -- character(*), optional: The backend the build carries, as run.device
!                names it: 'metal', 'webgpu', or 'none' for the stub.
!-

subroutine fel_device_query (usable, device, reason, backend)

logical usable
character(*) device, reason
character(*), optional :: backend
character(kind=c_char) c_name(64), c_reason(256), c_kind(16)
logical flag_was(size(ieee_usual))

!

call ieee_get_flag (ieee_usual, flag_was)
usable = (luc_dev_available(c_name, 64, c_reason, 256) /= 0)
call ieee_set_flag (ieee_usual, flag_was)

call from_c (c_name, device)
call from_c (c_reason, reason)
if (usable) reason = ''
if (present(backend)) then
  call luc_dev_backend (c_kind, 16)
  call from_c (c_kind, backend)
endif

end subroutine fel_device_query

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine from_c (c_str, f_str)
!
! Routine to copy a null-terminated C string into a Fortran one, truncating at the
! Fortran length. Every reason and name the seam returns arrives this way.
!
! Input:
!   c_str -- character(kind=c_char)(*): The C string.
!
! Output:
!   f_str -- character(*): The Fortran string, blank padded.
!-

subroutine from_c (c_str, f_str)

character(kind=c_char) c_str(*)
character(*) f_str
integer i

!

f_str = ''
do i = 1, len(f_str)
  if (c_str(i) == c_null_char) exit
  f_str(i:i) = c_str(i)
enddo

end subroutine from_c

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_setup (dev, device_req, beam, ngrid, sample, harm, npol, nplane, nfree,
!                                          nsponge, spectral, fp32_iu, timing, dep_mutate, err_flag)
!
! Routine to arm the device from the input knob. '' or 'off' leaves it dark. 'metal' and
! 'webgpu' each ask for that backend. A build carries one, so a build without any (the
! stub) refuses with the stub's own reason and a build with the other refuses by name. device_req is one of run.device's names, which the key table
! (fel_schema_mod) refuses any other of as the input file is read, and which fel_setup_mod's
! fel_device_known checks before this is called.
!
! The routine allocates the resident buffers for this run shape, runs the exact-wrap
! assertion on the device, and writes the device header lines into the instrument's stream
! when one is open. The backend refuses an unsupported grid and names the nearest
! supported size, a resident record larger than the device's working set with the bytes
! it needs and the bytes the device offers, and under the spectral propagator a window
! and pad longer along tau than its threadgroup memory transforms, with both counts.
!
! Input:
!   device_req -- character(*): run.device.
!   beam       -- fel_beam_struct: The beam. Slice fills size the rectangular array.
!   ngrid      -- integer: Transverse grid points per side, one grid for the set.
!   sample     -- integer: Slice spacing in radiation wavelengths.
!   harm(:)    -- integer: The set's harmonic numbers, in set order. size(harm) is the
!                   member count.
!   npol       -- integer: Planes per member, 1 or 2.
!   nplane     -- integer: The record's planes over the window, each member's.
!   nfree      -- integer: The spectral propagator's free pad planes after the window.
!   nsponge    -- integer: Its sponge planes after those.
!   spectral   -- logical: The spectral propagator does the field half of the step.
!   fp32_iu    -- integer: The instrument's stream unit, 0 when dark.
!   timing     -- logical: Time each pass of a step separately, one encoder a pass?
!                   A device that samples no counters at an encoder boundary refuses.
!   dep_mutate -- integer: Shift the deposit's fixed-point scale by this many bits.
!                   Zero in every run except the check of what the quantum costs.
!
! Output:
!   dev        -- fel_device_struct: Armed (or left dark).
!   err_flag   -- logical: Set True on any refusal. False otherwise.
!-

subroutine fel_device_setup (dev, device_req, beam, ngrid, sample, harm, npol, nplane, nfree, &
                             nsponge, spectral, fp32_iu, timing, dep_mutate, err_flag)

type (fel_device_struct) dev
type (fel_beam_struct) beam
character(*) device_req
integer ngrid, fp32_iu, npol, nplane, nfree, nsponge
integer harm(:)
integer sample
integer dep_mutate
logical spectral, timing, err_flag

character(kind=c_char) c_reason(256)
character(256) reason
character(64) name
character(16) backend
integer is, np, ierr, ip
real(rp) p0_mc_l, gam_min, gam_p
integer(c_int64_t) bucket
logical usable
character(*), parameter :: r_name = 'fel_device_setup'

!

err_flag = .false.

select case (device_req)
case ('', 'off')
  return
case ('metal', 'webgpu')
end select

call fel_device_query (usable, name, reason, backend)
if (.not. usable) then
  call out_io (s_error$, r_name, 'DEVICE = "' // trim(device_req) // '" REFUSED: ' // trim(reason) // '.')
  err_flag = .true.
  return
endif
if (device_req /= backend) then
  call out_io (s_error$, r_name, 'DEVICE = "' // trim(device_req) // '" REFUSED: this build carries the ' // &
               trim(backend) // ' backend.')
  err_flag = .true.
  return
endif
dev%name = name

! The rectangular particle array is padded to the largest fill, so uneven slice fills
! cost padding and not a refusal. The padding has zero weight and is never read back.

np = 0
do is = 1, size(beam%slice)
  np = max(np, beam%slice(is)%n)
enddo
if (np == 0) then
  call out_io (s_error$, r_name, 'DEVICE = "' // trim(device_req) // '" WITH NO PARTICLES.')
  err_flag = .true.
  return
endif

dev%nfield = size(harm)
dev%npol = npol
dev%harm = harm
dev%spectral = spectral
dev%nplane = nplane
dev%nfree = merge(nfree, 0, spectral)
dev%nsponge = merge(nsponge, 0, spectral)
dev%n_t = dev%nplane + dev%nfree + dev%nsponge

ierr = luc_dev_init(size(beam%slice), np, ngrid, dev%nfield, npol, nplane, dev%nfree, dev%nsponge, &
                    merge(1_c_int, 0_c_int, spectral), c_reason, 256)
if (ierr /= 0) then
  call from_c (c_reason, reason)
  call out_io (s_error$, r_name, 'DEVICE = "' // trim(device_req) // '" REFUSED: ' // trim(reason) // '.')
  err_flag = .true.
  return
endif

dev%nslice = size(beam%slice)
dev%npart = np
dev%ngrid = ngrid

! Per-pass timing is asked for before anything is encoded. That is the one point the
! backend accepts it. A device that samples no counters at an encoder boundary refuses,
! since a table of zeros would read as passes that take no time.

if (timing) then
  if (luc_dev_timing(1_c_int, c_reason, 256) /= 0) then
    call from_c (c_reason, reason)
    call out_io (s_error$, r_name, 'DEVICE_TIMING = T REFUSED: ' // trim(reason) // '.')
    err_flag = .true.
    return
  endif
  dev%timing = .true.
  call out_io (s_info$, r_name, 'Device: per-pass timing on, one encoder a pass. ' // &
               'The production path pays no such boundary, so a price is taken with it off.')
endif

! The exact-wrap assertion, on the device's own arithmetic: A bucket shift and its return
! must be bit-exact, and the extracted phase must never see the shift. Wraps are modular
! arithmetic, so this asserts exactly and not to a tolerance. The bucket is sample whole
! periods. sample is an integer from the input file to here (fel_slicing_struct), so the
! sample check cannot fire. It stays because the arithmetic below depends on it, and a
! future path that reached here another way would be caught.

if (sample < 1) then
  call out_io (s_error$, r_name, 'DEVICE = "' // trim(device_req) // '" HAS A SLICE SPACING OF \i0\ WAVELENGTHS.', &
               'PLEASE REPORT THIS!', i_array = [sample])
  err_flag = .true.
  return
endif
bucket = int(sample, c_int64_t) * 4294967296_c_int64_t
if (luc_dev_wrap_check(bucket) /= 0) then
  call out_io (s_error$, r_name, 'THE DEVICE EXACT-WRAP ASSERTION FAILED: A BUCKET SHIFT DID NOT', &
                                 'RETURN BIT-EXACTLY. THIS IS A KERNEL BUG BY DEFINITION.')
  err_flag = .true.
  return
endif
dev%wrap_exact = .true.

! The deposit accumulates in fixed point so the answer does not depend on the order
! threads reach a cell. The scale must keep the per-cell sum inside a signed 64-bit
! integer. The bound taken here is one nothing can breach: every macroparticle of every
! slice in one cell, in phase, at the lowest gamma the run can reach. The accumulator is
! modular and only the total has to fit, so cancellation cannot hide an overflow. The
! absolute sum is bounded anyway.
!
! A contribution carries w/gamma, so the bound needs the smallest gamma the run will ever
! deposit at. That gamma is taken from the loaded beam and not assumed of the reference.
! fel_dev_gamma_floor$ then divides it, and its definition gives the margin.
!
! Setup can bound the charge. The element's own deposit scale and the grid's roll-off
! complete the bound at the first step. The scale, its origin and its headroom are
! printed there, and a scale the device cannot carry refuses the run there.

p0_mc_l = fel_p0_mc(beam)
gam_min = -1
dev%dep_qbound = 0
do is = 1, size(beam%slice)
  if (beam%slice(is)%n == 0) cycle
  dev%dep_qbound = dev%dep_qbound + sum(beam%slice(is)%weight(1:beam%slice(is)%n))
  do ip = 1, beam%slice(is)%n
    gam_p = sqrt((p0_mc_l * (1 + beam%slice(is)%pz(ip)))**2 + 1)
    if (gam_min < 0 .or. gam_p < gam_min) gam_min = gam_p
  enddo
enddo

if (gam_min <= 0) then
  call out_io (s_error$, r_name, 'DEVICE = "' // trim(device_req) // '" LOADED A PARTICLE AT A NON-POSITIVE GAMMA.', &
               'PLEASE REPORT THIS!')
  err_flag = .true.
  return
endif
dev%dep_mutate = dep_mutate
dev%dep_gam_floor = gam_min / fel_dev_gamma_floor$
dev%dep_qbound = dev%dep_qbound * fel_dev_gamma_floor$ / gam_min
if (dev%dep_qbound <= 0) then
  call out_io (s_error$, r_name, 'DEVICE = "' // trim(device_req) // '" LOADED NO CHARGE, SO THE DEPOSIT SCALE ' // &
               'CANNOT BE BOUNDED.', 'PLEASE REPORT THIS!')
  err_flag = .true.
  return
endif

allocate (dev%z_ref(dev%nslice))
dev%z_ref = 0
allocate (dev%k_key(4, dev%nfield))
dev%k_key = -1
allocate (dev%worst_h(3, dev%nfield))
dev%worst_h = 0
allocate (dev%sx(np), dev%spx(np), dev%sy(np), dev%spy(np), dev%sg(np), dev%sw(np))
allocate (dev%su(np), dev%su0(np, dev%nslice))
allocate (dev%se(ngrid, ngrid))
allocate (dev%sbase(dev%nfield * dev%nslice), dev%sbdep(dev%nfield * dev%nslice))
dev%su0 = 0
if (spectral) then
  allocate (dev%tau_key(5, dev%nfield), dev%sax(ngrid * dev%n_t))
  dev%tau_key = -1
endif

dev%on = .true.
if (spectral) call fel_record_int ('setup', 'device_tau_lines', 'The lines a threadgroup of the device ' // &
      'transforms along tau.', int(luc_dev_tau_lines()))
if (spectral) then
  call out_io (s_info$, r_name, 'Device: ' // trim(dev%name) // ', \i0\ MB resident, ' // &
               '\i0\ field member(s) of \i0\ plane(s), \i0\ window planes and \i0\ pad planes ' // &
               'under the spectral propagator, \i0\ lines a threadgroup along tau.', &
               i_array = [int(luc_dev_bytes() / 2**20), dev%nfield, npol, nplane, dev%nfree + dev%nsponge, &
                          int(luc_dev_tau_lines())])
else
  call out_io (s_info$, r_name, 'Device: ' // trim(dev%name) // ', \i0\ MB resident, ' // &
               '\i0\ field member(s) of \i0\ plane(s).', &
               i_array = [int(luc_dev_bytes() / 2**20), dev%nfield, npol])
endif

if (fp32_iu /= 0) then
  write (fp32_iu, '(a)') '# device = ' // trim(dev%name) // ' (the device holds the twin''s role;'
  write (fp32_iu, '(a)') '#   guard_ulp is the median per-step phase increment in ticks of 2 pi / 2^32)'
  write (fp32_iu, '(a, l1)') '# device_wrap_exact ', dev%wrap_exact
endif

end subroutine fel_device_setup

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_element_begin (dev, beam, ff)
!
! Routine to make the beam and the field set resident at an FEL element's entry. The
! static per-slice reference is set to the slice's FP64 mean z. Every slice converts
! through the module header's chart, and every plane of every member rounds to FP32 in
! ring order. From here to fel_device_element_end the device state is the run inside the
! element. The host arrays are stale until a readback refreshes them.
!
! Input:
!   beam  -- fel_beam_struct: The beam.
!   ff(:) -- fel_field_struct: The field set, in set order.
!
! Output:
!   dev   -- fel_device_struct: Resident.
!-

subroutine fel_device_element_begin (dev, beam, ff)

type (fel_device_struct) dev
type (fel_beam_struct) beam
type (fel_field_struct) ff(:)
integer is, n, ip
real(rp) p0_mc, gam, p_mc, beta

!

call fel_device_ensure_capacity (dev, beam)
p0_mc = fel_p0_mc(beam)
do is = 1, size(beam%slice)
  n = beam%slice(is)%n
  dev%z_ref(is) = 0

  ! The unaveraged chart's reference is the slice's mean lag tau = -z/beta, since that
  ! is the quantity its accumulator carries. Both references are the slice's own mean,
  ! so both conversions stay near zero where FP64 has the most to give.

  if (n > 0 .and. dev%unavg) then
    do ip = 1, n
      p_mc = p0_mc * (1 + beam%slice(is)%pz(ip))
      gam = sqrt(p_mc**2 + 1)
      beta = p_mc / gam
      dev%z_ref(is) = dev%z_ref(is) - beam%slice(is)%z(ip) / beta
    enddo
    dev%z_ref(is) = dev%z_ref(is) / n
  elseif (n > 0) then
    dev%z_ref(is) = sum(beam%slice(is)%z(1:n)) / n
  endif
  call fel_device_stage_slice (dev, beam, is, dev%z_ref(is))
  call luc_dev_upload_slice (is-1, dev%npart, dev%sx, dev%spx, dev%sy, dev%spy, &
                             dev%sg, dev%su, dev%sw)
enddo
call fel_device_upload_fields (dev, ff)
dev%resident = .true.

end subroutine fel_device_element_begin

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_set_wake (dev, eloss, dz, mutate)
!
! Routine to upload the chamber wake's decrement of gamma over one step of an element,
! one value a slice: eloss(is)*dz/m_electron, formed in double precision and rounded
! once. The push adds its slice's value to the energy offset after its Runge-Kutta
! stages, the place fel_wake_apply_slice holds in the CPU's step, when the step's wake
! member is set (fel_device_par_struct). The CPU rescales z there to hold theta. The
! device carries the phase as a variable of its own, so the decrement alone is the kick.
!
! The values hold through the element, since the step length is the element's and the
! loss rates change only where migration re-slices the beam, which with the device is
! on the host at an element's last step.
!
! Input:
!   dev     -- fel_device_struct: The armed device.
!   eloss   -- real(rp): (nslice) The wake's loss rate a slice [eV/m] (fel_wake_update).
!   dz      -- real(rp): The element's step length [m].
!   mutate  -- logical: The check's hook: a decrement larger by 2^-4.
!-

subroutine fel_device_set_wake (dev, eloss, dz, mutate)

type (fel_device_struct) dev
real(rp) eloss(:), dz
logical mutate

real(c_float), allocatable :: dg(:)
real(rp) fac

!

fac = dz / m_electron
if (mutate) fac = fac * (1 + 2.0_rp**(-4))
allocate (dg(dev%nslice))
dg = real(eloss(1:dev%nslice) * fac, c_float)
call luc_dev_set_wake (dg)

end subroutine fel_device_set_wake

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_upload_fields (dev, ff)
!
! Routine to round every plane of every member of the set to FP32 and upload it in
! ring order: plane 1 is Ex and plane 2 is Ey, present only when the run carries two
! polarizations, in which case every member carries both. Under the spectral
! propagator the pad's planes follow the window's in each member's set.
!-

subroutine fel_device_upload_fields (dev, ff)

type (fel_device_struct) dev
type (fel_field_struct) ff(:)
integer im, ip, is, nw

!

do im = 1, dev%nfield
  nw = size(ff(im)%wf%Ex, 3)
  do ip = 1, dev%npol
    do is = 1, nw
      if (ip == 1) then
        dev%se = cmplx(ff(im)%wf%Ex(:,:,is), kind = c_float_complex)
      else
        dev%se = cmplx(ff(im)%wf%Ey(:,:,is), kind = c_float_complex)
      endif
      call luc_dev_upload_field_slice (im-1, ip-1, is-1, dev%se)
    enddo
    do is = 1, dev%nfree + dev%nsponge
      if (ip == 1) then
        dev%se = cmplx(ff(im)%pad(:,:,is), kind = c_float_complex)
      else
        dev%se = cmplx(ff(im)%pad_y(:,:,is), kind = c_float_complex)
      endif
      call luc_dev_upload_field_slice (im-1, ip-1, nw + is - 1, dev%se)
    enddo
  enddo
enddo

end subroutine fel_device_upload_fields

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_set_kernel (dev, im, exp_k2)
!
! Routine to upload member im's propagator exp(K2 dz), rounded from the FP64 kernel
! and keyed on the values themselves (fp32_kernel_cache's own key, per member), so
! an unchanged kernel costs no transfer. Each member diffracts at its own wavelength.
!
! Input:
!   im     -- integer: The member, 1-based in set order.
!   exp_k2 -- complex(rp): The member's FP64 propagator this step.
!-

subroutine fel_device_set_kernel (dev, im, exp_k2)

type (fel_device_struct) dev
integer im
complex(rp) exp_k2(:,:)
real(rp) key(4)
integer ng

!

ng = size(exp_k2, 1)
key = [real(ng, rp), real(exp_k2(1,1), rp), aimag(exp_k2(1,1)), aimag(exp_k2(ng/2+1, ng/2+1))]
if (any(dev%k_key(:, im) /= key)) then
  dev%se = cmplx(exp_k2, kind = c_float_complex)
  call luc_dev_set_kernel (im-1, dev%se)
  dev%k_key(:, im) = key
endif

end subroutine fel_device_set_kernel

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_set_filter (dev, im, sigmoid)
!
! Routine to upload the source filter's sigmoid for one field member
! (manual sec-source-filter). The table is real and the same for every member,
! since it is built on the grid's own normalized frequency axis and carries no
! wavelength. It uses the propagator's per-member layout so one device kernel serves
! both multiplies.
!
! Input:
!   dev      -- fel_device_struct: The resident device state.
!   im       -- integer: Field-set member, 1 based.
!   sigmoid  -- real(rp)(:,:): The sigmoid in FFT order, as fel_field_kernel_init built it.
!
! Output:
!   None directly: the device's filter table for this member is current.
!-

subroutine fel_device_set_filter (dev, im, sigmoid)

type (fel_device_struct) dev
integer im
real(rp) sigmoid(:,:)

!

dev%se = cmplx(sigmoid, 0.0_rp, kind = c_float_complex)
call luc_dev_set_filter (im-1, dev%se)

end subroutine fel_device_set_filter

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_stage_slice (dev, beam, is, z_ref)
!
! Routine to fill the staging arrays with one slice's device image: the exact FP64
! chart conversions of the module header, rounded once into the device
! representation, padded to the rectangular width with zero-weight entries.
!-

subroutine fel_device_stage_slice (dev, beam, is, z_ref)

type (fel_device_struct) dev
type (fel_beam_struct) beam
integer is, ip, n
real(rp) z_ref, p0_mc, gamma0, ks, p_mc, gam, beta, delta

!

p0_mc = fel_p0_mc(beam)
gamma0 = fel_gamma0(beam)
ks = twopi / beam%wavelength
n = beam%slice(is)%n

do ip = 1, n
  dev%sx(ip) = real(beam%slice(is)%x(ip), c_float)
  dev%sy(ip) = real(beam%slice(is)%y(ip), c_float)
  dev%sw(ip) = real(beam%slice(is)%weight(ip), c_float)
  p_mc = p0_mc * (1 + beam%slice(is)%pz(ip))
  gam = sqrt(p_mc**2 + 1)
  beta = p_mc / gam
  dev%sg(ip) = real(gam - gamma0, c_float)

  ! The unaveraged chart: the kinetic transverse momenta where the averaged chart
  ! carries Bmad's, and the lag off the slice's own mean where it carries z. The
  ! entry ramp makes the vector potential zero at a segment's ends, so the stored
  ! px is the kinetic momentum there and this conversion is fel_unavg_step's own.

  if (dev%unavg) then
    dev%spx(ip) = real(beam%slice(is)%px(ip) * p0_mc, c_float)
    dev%spy(ip) = real(beam%slice(is)%py(ip) * p0_mc, c_float)
    delta = ks * (-beam%slice(is)%z(ip) / beta) - ks * z_ref
  else
    dev%spx(ip) = real(beam%slice(is)%px(ip), c_float)
    dev%spy(ip) = real(beam%slice(is)%py(ip), c_float)
    delta = ks * beam%slice(is)%z(ip) / beta - ks * z_ref
  endif
  dev%su(ip) = nint(delta * fel_dev_ticks_per_rad$, c_int64_t)
enddo
do ip = n+1, dev%npart
  dev%sx(ip) = 0;  dev%spx(ip) = 0;  dev%sy(ip) = 0;  dev%spy(ip) = 0
  dev%sg(ip) = 0;  dev%sw(ip) = 0;  dev%su(ip) = 0
enddo
dev%su0(:, is) = dev%su

end subroutine fel_device_stage_slice

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_step_run (dev, par, phi0, phi0_new, ks, err_flag)
!
! Routine to encode one resident integration step: the per-slice phase rotators of every
! member (the push reads e^{-i h (phi0 + ks z_ref)}, the deposit its phi0_new
! counterpart), the exact tick count of the common phase advance, and one command buffer
! holding the whole step. The propagators are the caller's, uploaded through
! fel_device_set_kernel before this. Nothing is waited on here. The next host touch of a
! buffer drains it.
!
! Input:
!   par       -- fel_device_par_struct: The step's constants, filled by the caller.
!   phi0      -- real(rp): The common phase at step entry.
!   phi0_new  -- real(rp): The common phase at step exit.
!   ks        -- real(rp): The fundamental radiation wavenumber [1/m].
!
! Output:
!   dev       -- fel_device_struct: One more step encoded.
!   err_flag  -- logical: Set True if the backend refuses. False otherwise.
!-

subroutine fel_device_step_run (dev, par, phi0, phi0_new, ks, err_flag)

type (fel_device_struct) dev
type (fel_device_par_struct) par
real(rp) phi0, phi0_new, ks
logical err_flag

real(rp) phi_ref, h
integer is, im, ierr, k
integer(c_int64_t) cret
character(kind=c_char) c_reason(256)
character(256) reason
character(*), parameter :: r_name = 'fel_device_step_run'

!

err_flag = .false.

! The per-slice rotators per member, FP64 once per slice per step: the push works
! against the entry phase, the deposit against the exit phase, exactly the two epochs
! fel_fp32_twin_slice and fel_fp32_field_twin use, each at h times the fundamental's
! phase (fel_field_step's harm*theta). Member-major, the seam's order.

do im = 1, dev%nfield
  h = par%harm(im)
  do is = 1, dev%nslice
    k = (im - 1) * dev%nslice + is
    phi_ref = h * (phi0 + ks * dev%z_ref(is))
    dev%sbase(k) = cmplx(cmplx(cos(phi_ref), -sin(phi_ref), rp), kind = c_float_complex)
    phi_ref = h * (phi0_new + ks * dev%z_ref(is))
    dev%sbdep(k) = cmplx(cmplx(cos(phi_ref), -sin(phi_ref), rp), kind = c_float_complex)
  enddo
enddo
call luc_dev_set_slice_phases (dev%sbase, dev%sbdep)

cret = nint((phi0_new - phi0) * fel_dev_ticks_per_rad$, c_int64_t)
ierr = luc_dev_step (par, cret, c_reason, 256)
if (ierr /= 0) then
  call from_c (c_reason, reason)
  call out_io (s_error$, r_name, 'DEVICE STEP REFUSED: ' // trim(reason) // '.')
  err_flag = .true.
  return
endif
dev%nstep = dev%nstep + 1

end subroutine fel_device_step_run

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_readback (dev, beam, ff)
!
! Routine to refresh the host FP64 state from the resident device state. The beam comes
! back through the module header's exact down-chart, and the field record slice by slice
! in ring order. The comb's stats positions and the element end call this. Between them
! the host arrays are stale by design. A readback observes and never steers: the device
! state is untouched.
!
! The conversion loops run in parallel over slices, since serial loops are a large share
! of every stats row at the finest comb (docs/performance.md, perf-device). The
! conversions are elementwise with no accumulation. Each iteration writes only its own
! slice's arrays or its own field plane, so any thread order gives the same bits. Two
! structural points hold that. The device drains once, serially, before the parallel
! regions. After that every transfer is a disjoint copy from the shared-storage buffers
! (the post-drain contract of lucifer_device.h). And the staging is block-local per
! slice. The module-level staging arrays are sized for one slice and are not thread-safe.
!-

subroutine fel_device_readback (dev, beam, ff)

type (fel_device_struct) dev
type (fel_beam_struct) beam
type (fel_field_struct) ff(:)
real(rp) p0_mc, gamma0, ks
real(rp), allocatable :: gam_low(:)
integer is, im, ip
character(*), parameter :: r_name = 'fel_device_readback'

!

if (.not. dev%resident) return

p0_mc = fel_p0_mc(beam)
gamma0 = fel_gamma0(beam)
ks = twopi / beam%wavelength

! The one serial drain: everything encoded completes here, and the downloads inside
! the parallel loops below never touch the backend's encoder state.

call luc_dev_sync ()

! The deposit's bound assumes no particle deposits below dev%dep_gam_floor, an eighth of
! the lowest gamma the run loaded. gam_low holds each slice's lowest gamma read back, for
! the message below when the kernel reports a particle under that floor.

allocate (gam_low(size(beam%slice)))
gam_low = huge(1.0_rp)

!$OMP parallel do
do is = 1, size(beam%slice)
  block
    real(c_float), allocatable :: bx(:), bpx(:), by(:), bpy(:), bg(:)
    integer(c_int64_t), allocatable :: bu(:)
    real(rp) gam, p_mc, beta, delta
    integer ip, n
    allocate (bx(dev%npart), bpx(dev%npart), by(dev%npart), bpy(dev%npart), bg(dev%npart))
    allocate (bu(dev%npart))
    n = beam%slice(is)%n
    call luc_dev_download_slice (is-1, dev%npart, bx, bpx, by, bpy, bg, bu)
    do ip = 1, n
      beam%slice(is)%x(ip) = real(bx(ip), rp)
      beam%slice(is)%y(ip) = real(by(ip), rp)
      gam = gamma0 + real(bg(ip), rp)
      gam_low(is) = min(gam_low(is), gam)
      p_mc = sqrt(gam**2 - 1)
      beam%slice(is)%pz(ip) = (p_mc - p0_mc) / p0_mc
      beta = p_mc / gam
      delta = real(bu(ip), rp) * fel_dev_rad_per_tick$

      ! fel_unavg_step's own exit chart where the segment is unaveraged: px carries
      ! the quiver (the beam's flag says so) and z is -beta tau with the
      ! full-momentum beta.

      if (dev%unavg) then
        beam%slice(is)%px(ip) = real(bpx(ip), rp) / p0_mc
        beam%slice(is)%py(ip) = real(bpy(ip), rp) / p0_mc
        beam%slice(is)%z(ip) = -beta * (dev%z_ref(is) + delta / ks)
      else
        beam%slice(is)%px(ip) = real(bpx(ip), rp)
        beam%slice(is)%py(ip) = real(bpy(ip), rp)
        beam%slice(is)%z(ip) = beta * (dev%z_ref(is) + delta / ks)
      endif
    enddo
  end block
enddo
!$OMP end parallel do

! The kernel drops any particle under the floor without converting or accumulating it,
! and records a fault. So this reports what the deposit already refused to use. The
! readback's own minimum is printed beside it and can look healthy. A particle can cross
! the floor and come back between two readbacks. The kernel covers that interval and a
! readback cannot.

if (luc_dev_dep_fault() /= 0) then
  dev%dep_breach = .true.
  call out_io (s_error$, r_name, 'A PARTICLE DEPOSITED BELOW THE GAMMA THE DEVICE DEPOSIT ' // &
               'BOUND WAS BUILT ON.', 'THE KERNEL DROPPED IT RATHER THAN ACCUMULATING IT, AND ' // &
               'THE RUN STOPS HERE: THE', 'FIXED-POINT ACCUMULATOR CAN NO LONGER BE SHOWN NOT ' // &
               'TO OVERFLOW. THE FLOOR IS', '\es12.5\ AND THE LOWEST GAMMA READ BACK IS ' // &
               '\es12.5\ . PLEASE REPORT THIS!', &
               r_array = [dev%dep_gam_floor, minval(gam_low)])
endif

do im = 1, dev%nfield
  do ip = 1, dev%npol
    !$OMP parallel do
    do is = 1, size(ff(im)%wf%Ex, 3)
      block
        complex(c_float_complex), allocatable :: be(:,:)
        allocate (be(size(ff(im)%wf%Ex, 1), size(ff(im)%wf%Ex, 2)))
        call luc_dev_download_field_slice (im-1, ip-1, is-1, be)
        if (ip == 1) then
          ff(im)%wf%Ex(:,:,is) = cmplx(be, kind = wf_rp)
        else
          ff(im)%wf%Ey(:,:,is) = cmplx(be, kind = wf_rp)
        endif
      end block
    enddo
    !$OMP end parallel do

    ! The spectral propagator's pad comes back with the window, since the walk's
    ! interludes slip it on the CPU.

    do is = 1, dev%nfree + dev%nsponge
      call luc_dev_download_field_slice (im-1, ip-1, size(ff(im)%wf%Ex, 3) + is - 1, dev%se)
      if (ip == 1) then
        ff(im)%pad(:,:,is) = cmplx(dev%se, kind = wf_rp)
      else
        ff(im)%pad_y(:,:,is) = cmplx(dev%se, kind = wf_rp)
      endif
    enddo
  enddo
enddo

end subroutine fel_device_readback

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_set_tau_kernel (dev, im, wf, dz)
!
! Routine to upload member im's kernel factors along tau for a step of dz,
! ax(ix, m) = exp(-i dz (m_x dk)^2 / 2 k(kappa_m)) with k(kappa) = k0 + kappa over the
! n_t modes of the window and its pad, as fel_spectral_apply builds them for the CPU,
! in FP64 and rounded once, keyed on the step, the length and the member's wavenumbers
! as fel_device_set_kernel keys the slice propagator's, so an unchanged table costs no
! transfer. The same table serves the y factor, the grid being square.
!
! Input:
!   im -- integer: The member, 1-based in set order.
!   wf -- wavefront_struct: The member's record, for its wavelength, spacing and grid.
!   dz -- real(rp): Step length [m].
!-

subroutine fel_device_set_tau_kernel (dev, im, wf, dz)

type (fel_device_struct) dev
type (wavefront_struct) wf
integer im
real(rp) dz

real(rp) key(5), k0, dk, dtau, kappa, kt
integer ngrid_arr(3), ngrid, nt, m, mt, ix, mx

!

ngrid_arr = wavefront_shape(wf)
ngrid = ngrid_arr(1)
nt = dev%n_t
k0 = twopi / wf%wavelength
dk = twopi / (ngrid * wf%dx)
dtau = wf%dz

key = [dz, real(nt, rp), k0, dk, 0.0_rp]
if (all(dev%tau_key(:, im) == key)) return

do ix = 1, ngrid
  mx = ix - 1;  if (2*mx > ngrid-1) mx = mx - ngrid
  do m = 1, nt
    mt = m - 1;  if (2*mt > nt-1) mt = mt - nt
    kappa = twopi * mt / (nt * dtau)
    kt = k0 + kappa
    dev%sax((ix - 1) * nt + m) = cmplx(exp(cmplx(0.0_rp, -dz * (mx * dk)**2 / (2 * kt), rp)), &
                                       kind = c_float_complex)
  enddo
enddo
call luc_dev_set_tau_kernel (im-1, dev%sax)
dev%tau_key(:, im) = key

end subroutine fel_device_set_tau_kernel

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_set_tau_remainder (dev, im, wf, dz)
!
! Routine to upload member im's factors along tau for the kernel's remainder over a
! record step of dz, ax(ix, m) = exp(-i dz (m_x dk)^2 (1 / 2 k(kappa_m) - 1 / 2 k0)),
! as fel_spectral_correct builds them for the CPU, into the one table the pass along
! tau reads (fel_device_set_tau_kernel), keyed apart from the kernel's own so that an
! averaged segment of the same step after an unaveraged one uploads the kernel again.
!
! Input:
!   im -- integer: The member, 1-based in set order.
!   wf -- wavefront_struct: The member's record, for its wavelength, spacing and grid.
!   dz -- real(rp): The record step the planes diffracted at k0 over [m].
!-

subroutine fel_device_set_tau_remainder (dev, im, wf, dz)

type (fel_device_struct) dev
type (wavefront_struct) wf
integer im
real(rp) dz

real(rp) key(5), k0, dk, dtau, kappa, kt
integer ngrid_arr(3), ngrid, nt, m, mt, ix, mx

!

ngrid_arr = wavefront_shape(wf)
ngrid = ngrid_arr(1)
nt = dev%n_t
k0 = twopi / wf%wavelength
dk = twopi / (ngrid * wf%dx)
dtau = wf%dz

key = [dz, real(nt, rp), k0, dk, 1.0_rp]
if (all(dev%tau_key(:, im) == key)) return

do ix = 1, ngrid
  mx = ix - 1;  if (2*mx > ngrid-1) mx = mx - ngrid
  do m = 1, nt
    mt = m - 1;  if (2*mt > nt-1) mt = mt - nt
    kappa = twopi * mt / (nt * dtau)
    kt = k0 + kappa
    dev%sax((ix - 1) * nt + m) = cmplx(exp(cmplx(0.0_rp, -dz * (mx * dk)**2 * (1 / (2 * kt) - 1 / (2 * k0)), rp)), &
                                       kind = c_float_complex)
  enddo
enddo
call luc_dev_set_tau_kernel (im-1, dev%sax)
dev%tau_key(:, im) = key

end subroutine fel_device_set_tau_remainder

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_unavg_remainder (dev, ff, dz, err_flag)
!
! Routine to encode the spectral propagator's remainder pass after an unaveraged record
! step's substeps, fel_spectral_correct on the resident record: the remainder's factors
! are uploaded for the one member the mode carries and the backend runs the transverse
! transform pair about the pass along tau over the window and its pad. The slip passes
! follow through fel_spectral_device_slip.
!
! Input:
!   ff(:) -- fel_field_struct: The field set, one member.
!   dz    -- real(rp): The record step [m].
!
! Output:
!   err_flag -- logical: Set True if the backend refuses. False otherwise.
!-

subroutine fel_device_unavg_remainder (dev, ff, dz, err_flag)

type (fel_device_struct) dev
type (fel_field_struct) ff(:)
real(rp) dz
logical err_flag

character(kind=c_char) c_reason(256)
character(256) reason
character(*), parameter :: r_name = 'fel_device_unavg_remainder'

!

err_flag = .false.
call fel_device_set_tau_remainder (dev, 1, ff(1)%wf, dz)
if (luc_dev_unavg_remainder(int(ff(1)%slip%first, c_int), c_reason, 256) /= 0) then
  call from_c (c_reason, reason)
  call out_io (s_error$, r_name, 'DEVICE REMAINDER PASS REFUSED: ' // trim(reason) // '.')
  err_flag = .true.
endif

end subroutine fel_device_unavg_remainder

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_field_energy_mark (dev, which, err_flag)
!
! Routine to encode a reduction of the resident field's energy, sum|E|^2 over every
! plane of the set, into slot set which, 0 or 1, inside the open command buffer, for the
! unaveraged ledger under the spectral propagator. fel_device_field_energy reads it.
!
! Input:
!   which -- integer: The slot set, 0 before the record step's passes and 1 after.
!
! Output:
!   err_flag -- logical: Set True if the backend refuses. False otherwise.
!-

subroutine fel_device_field_energy_mark (dev, which, err_flag)

type (fel_device_struct) dev
integer which
logical err_flag

character(kind=c_char) c_reason(256)
character(256) reason
character(*), parameter :: r_name = 'fel_device_field_energy_mark'

!

err_flag = .false.
if (luc_dev_field_energy_mark(int(which, c_int), c_reason, 256) /= 0) then
  call from_c (c_reason, reason)
  call out_io (s_error$, r_name, 'DEVICE ENERGY REDUCTION REFUSED: ' // trim(reason) // '.')
  err_flag = .true.
endif

end subroutine fel_device_field_energy_mark

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_field_energy (dev, which, s_window, s_pad)
!
! Routine to read a field-energy reduction fel_device_field_energy_mark encoded: the
! partial sums drain and add in FP64 in index order, so two runs give one answer. The
! sums are of |E|^2 over the grid, the window's planes and the pad's apart, and the
! caller scales them to joules as fel_unavg_step scales the pad's.
!
! Input:
!   which -- integer: The slot set, 0 or 1.
!
! Output:
!   s_window -- real(rp): sum|E|^2 over the window's planes.
!   s_pad    -- real(rp): sum|E|^2 over the pad's planes.
!-

subroutine fel_device_field_energy (dev, which, s_window, s_pad)

type (fel_device_struct) dev
integer which
real(rp) s_window, s_pad

real(c_double) uw, up

!

call luc_dev_field_energy (int(which, c_int), uw, up)
s_window = real(uw, rp)
s_pad = real(up, rp)

end subroutine fel_device_field_energy

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_slip_pass (dev, spar, err_flag)
!
! Routine to encode one slip pass of the spectral propagator on the resident record,
! the crossings and shifts the caller formed (fel_spectral_device_slip).
!
! Input:
!   spar     -- fel_device_slip_par_struct: The pass's shifts, crossing and bank slot.
!
! Output:
!   err_flag -- logical: Set True if the backend refuses. False otherwise.
!-

subroutine fel_device_slip_pass (dev, spar, err_flag)

type (fel_device_struct) dev
type (fel_device_slip_par_struct) spar
logical err_flag
character(kind=c_char) c_reason(256)
character(256) reason
character(*), parameter :: r_name = 'fel_device_slip_pass'

!

err_flag = .false.
if (luc_dev_tau_slip(spar, c_reason, 256) /= 0) then
  call from_c (c_reason, reason)
  call out_io (s_error$, r_name, 'DEVICE SLIP PASS REFUSED: ' // trim(reason) // '.')
  err_flag = .true.
endif

end subroutine fel_device_slip_pass

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_bank_plane (dev, im, ip, slot, plane)
!
! Routine to download one plane the spectral propagator's slip pass read at the pad's
! first slot, from bank slot slot of member im and polarization ip, into FP64. Drains
! first, like every transfer.
!
! Output:
!   plane(:,:) -- complex(wf_rp): The plane, the grid's shape.
!-

subroutine fel_device_bank_plane (dev, im, ip, slot, plane)

type (fel_device_struct) dev
integer im, ip, slot
complex(wf_rp) plane(:,:)

!

call luc_dev_download_bank (im-1, ip-1, slot, dev%se)
plane = cmplx(dev%se, kind = wf_rp)

end subroutine fel_device_bank_plane

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Function fel_device_resident_bytes (dev) result (bytes)
!
! Routine to report the resident footprint in bytes, as the backend counts it, for the
! run header.
!-

function fel_device_resident_bytes (dev) result (bytes)

type (fel_device_struct) dev
real(rp) bytes

!

bytes = 0
if (dev%on) bytes = real(luc_dev_bytes(), rp)

end function fel_device_resident_bytes

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_release (dev)
!
! Routine to end residency without a readback. The caller has just read the state back
! itself and is about to change the host arrays: slice migration at an element's last
! step. After a readback the host is authoritative. A second readback would overwrite
! what the caller does next with the device's older state. The comb readback and
! fel_device_element_end that follow do nothing.
!-

subroutine fel_device_release (dev)

type (fel_device_struct) dev

!

dev%resident = .false.

end subroutine fel_device_release

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_ensure_capacity (dev, beam)
!
! Routine to grow the resident particle rectangle when a slice has outgrown it. The
! rectangle is sized at setup to the largest fill. Slice migration moves particles between
! slices on the host, so a later element can arrive with a fill the device has no room
! for. The seam reallocates the seven particle buffers, growth only and without
! recompiling anything, and the staging arrays follow. The upload that always follows
! re-stages the guard baseline su0, so su0 is only resized here.
!-

subroutine fel_device_ensure_capacity (dev, beam)

type (fel_device_struct) dev
type (fel_beam_struct) beam
integer is, np
character(*), parameter :: r_name = 'fel_device_ensure_capacity'

!

np = 0
do is = 1, size(beam%slice)
  np = max(np, beam%slice(is)%n)
enddo
if (np <= dev%npart) return

call luc_dev_resize_particles (np)
call fel_record_int ('run', 'device_particle_capacity', 'The particles a slice holds on the device, ' // &
      'recorded where a slice outgrew the capacity setup gave and it was grown.', np)
call out_io (s_info$, r_name, 'Device: particle capacity grown from \i0\ to \i0\ per slice.', &
             i_array = [dev%npart, np])
dev%npart = np
deallocate (dev%sx, dev%spx, dev%sy, dev%spy, dev%sg, dev%sw, dev%su, dev%su0)
allocate (dev%sx(np), dev%spx(np), dev%sy(np), dev%spy(np), dev%sg(np), dev%sw(np))
allocate (dev%su(np), dev%su0(np, dev%nslice))
dev%su0 = 0

end subroutine fel_device_ensure_capacity

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_element_end (dev, beam, ff)
!
! Routine to end residency at the element's exit with the final readback. The host FP64
! state is then the run again, rounded through the device representation, and the walk's
! interludes proceed on the CPU. The next FEL element uploads again.
!-

subroutine fel_device_element_end (dev, beam, ff)

type (fel_device_struct) dev
type (fel_beam_struct) beam
type (fel_field_struct) ff(:)

!

if (.not. dev%resident) return
call fel_device_readback (dev, beam, ff)
dev%resident = .false.

end subroutine fel_device_element_end

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Function fel_device_slice_energy (dev, im, ifld, dx) result (energy)
!
! Routine to read one resident field slice's energy-like sum, sum|E|^2 * dx^2/(2 Z0), in
! FP64 over the FP32 record, both planes when two are live. The device-resident slippage
! needs it for the escape accounting. fel_device_apply_slippage in fel_track_mod owns the
! bookkeeping, and this module owns the seam crossing. im is the member and ifld the
! 1-based record index.
!-

function fel_device_slice_energy (dev, im, ifld, dx) result (energy)

type (fel_device_struct) dev
integer im, ifld, ip
real(rp) dx, energy

!

energy = 0
do ip = 1, dev%npol
  call luc_dev_download_field_slice (im-1, ip-1, ifld-1, dev%se)
  energy = energy + sum(real(real(dev%se, sp), rp)**2 + real(aimag(dev%se), rp)**2)
enddo
energy = energy * dx**2 / (2 * (mu_0_vac * c_light))

end function fel_device_slice_energy

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_zero_slice (dev, im, ifld)
!
! Routine to zero one resident field slice of member im, every plane. This is the
! non-periodic fill of the slippage rotation. ifld is the 1-based record index.
!-

subroutine fel_device_zero_slice (dev, im, ifld)

type (fel_device_struct) dev
integer im, ifld, ip

!

do ip = 1, dev%npol
  call luc_dev_zero_field_slice (im-1, ip-1, ifld-1)
enddo

end subroutine fel_device_zero_slice

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_twin_begin (dev, fp32, beam, ff, s0, par, phi0, phi0_new, ks, err_flag)
!
! Routine to put the device in the twin's role for one step, part one: the uploads and
! the step encode. It is called after the FP64 particle advance and *before* the
! production field solve, since the lockstep field image must round from the pre-solve
! record. In lockstep the shared state is the caller's pre-step snapshot s0, and the
! reference moves to the slice mean. In freerun the resident state carries and only the
! first step uploads. The encoded step runs concurrently with the production solve. The
! propagators are the caller's, set through fel_device_set_kernel before this.
!
! Input:
!   ff(:)     -- fel_field_struct: The field set, in set order.
!   s0(:,:,:) -- real(rp): Pre-step FP64 state, (6, npart, nslice) as x, px, y, py,
!                  z, pz, snapshotted before the leading transverse half step.
!-

subroutine fel_device_twin_begin (dev, fp32, beam, ff, s0, par, phi0, phi0_new, ks, err_flag)

type (fel_device_struct) dev
type (fel_fp32_struct) fp32
type (fel_beam_struct) beam
type (fel_field_struct) ff(:)
type (fel_device_par_struct) par
real(rp) s0(:,:,:), phi0, phi0_new, ks
logical err_flag

real(rp) p0_mc, gamma0, p_mc, gam, beta, delta
integer is, ip, n, nslice
logical upload

!

err_flag = .false.
p0_mc = fel_p0_mc(beam)
gamma0 = fel_gamma0(beam)
nslice = size(beam%slice)

upload = .not. fp32%freerun .or. .not. dev%twin_live

if (upload) then
  call fel_device_ensure_capacity (dev, beam)
  do is = 1, nslice
    n = beam%slice(is)%n
    dev%z_ref(is) = 0
    if (n > 0) dev%z_ref(is) = sum(s0(5, 1:n, is)) / n
    do ip = 1, n
      dev%sx(ip) = real(s0(1, ip, is), c_float)
      dev%spx(ip) = real(s0(2, ip, is), c_float)
      dev%sy(ip) = real(s0(3, ip, is), c_float)
      dev%spy(ip) = real(s0(4, ip, is), c_float)
      dev%sw(ip) = real(beam%slice(is)%weight(ip), c_float)
      p_mc = p0_mc * (1 + s0(6, ip, is))
      gam = sqrt(p_mc**2 + 1)
      beta = p_mc / gam
      dev%sg(ip) = real(gam - gamma0, c_float)
      delta = ks * s0(5, ip, is) / beta - ks * dev%z_ref(is)
      dev%su(ip) = nint(delta * fel_dev_ticks_per_rad$, c_int64_t)

      ! The run.fp32_mutate hook coarsens the shared state here in lockstep, in ticks,
      ! as fel_fp32_twin_slice coarsens dzr. The qres perturbation in the kernel is the
      ! second hook. There are two hooks, state and kernel, and each must move a
      ! recorded level.

      if (fp32%mutate) dev%su(ip) = 65536_c_int64_t * (dev%su(ip) / 65536_c_int64_t)
    enddo
    do ip = n+1, dev%npart
      dev%sx(ip) = 0;  dev%spx(ip) = 0;  dev%sy(ip) = 0;  dev%spy(ip) = 0
      dev%sg(ip) = 0;  dev%sw(ip) = 0;  dev%su(ip) = 0
    enddo
    dev%su0(:, is) = dev%su
    call luc_dev_upload_slice (is-1, dev%npart, dev%sx, dev%spx, dev%sy, dev%spy, &
                               dev%sg, dev%su, dev%sw)
  enddo

  ! The field images, every plane of every member, rounded from the pre-solve FP64
  ! records in ring order.

  call fel_device_upload_fields (dev, ff)
  dev%twin_live = .true.
endif

call fel_device_step_run (dev, par, phi0, phi0_new, ks, err_flag)

end subroutine fel_device_twin_begin

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_twin_rows (dev, fp32, beam, ff, par, phi0, phi0_new, ks)
!
! Routine to put the device in the twin's role, part two. After the production solve it
! reads the device state back and fills fel_fp32_mod's rows against the FP64 path.
!
! Rows 1 to 4 carry the device's FP32 transverse maps. The CPU twin refreshes those from
! FP64, so its levels there are pure rounding. The device's are arithmetic and have
! their own ceilings. Rows 5 to 7 follow fel_fp32_twin_slice's conventions, with the
! phase compared in the tick chart's FP64 image. Rows 8 and 9 follow
! fel_fp32_field_twin's, against a fresh FP64 deposit of the shared post-step state. The
! guard statistic is the median per-step phase increment in ticks. The quantum is
! uniform, so there is no spacing division. The device's own phase accumulators are kept
! as the next step's guard baseline, so the freerun guard needs no extra sync.
!
! The field set: The phasor, source and field rows are each the worst over the set's
! members, so the stream keeps its ten columns and its ceilings. Each member's own worst
! is kept in dev%worst_h for the footer. A member's phasor and deposit are compared at h
! times the fundamental phase (fel_field_step's harm*theta), through fel_fp32_deposit64
! unchanged, with h*theta as its theta and the member's scale as its scl_w.
!
! Every member's source and field rows are normalized by the fundamental's post-solve
! field norm over its planes, the run's power scale. A harmonic's own norm cannot serve.
! On a quiet start the CPU cancels the harmonic bunching to FP64 roundoff, while the
! device's FP32 phase leaves it at ~1e-7 of the charge. A dark member's row divided by
! its own roundoff-level field would compare that noise against nothing
! (docs/validation.md, val-device). The harmonic's fidelity lives in its phasor row, which
! needs no field normalization, and in the end-to-end harmonic power against the CPU.
! With one member this is the single-field normalization.
!
! Input:
!   ff(:) -- fel_field_struct: The field set, in set order, post-solve. The ring
!              offset is ff(1)%slip%first, one for the set.
!-

subroutine fel_device_twin_rows (dev, fp32, beam, ff, par, phi0, phi0_new, ks)

type (fel_device_struct) dev
type (fel_fp32_struct), target :: fp32
type (fel_beam_struct), target :: beam
type (fel_field_struct) ff(:)
type (fel_device_par_struct) par
real(rp) phi0, phi0_new, ks
integer first

type (fel_slice_struct), pointer :: sl
complex(rp), allocatable :: s64(:,:), e64(:,:)
complex(sp), allocatable :: sdev(:,:), edev(:,:)
complex(rp) p32sum(dev%nfield), p64sum(dev%nfield), e_ip
real(rp), allocatable :: incr(:)
real(rp) p0_mc, gamma0, gam, p_mc, beta, pzd, delta, theta_rel, phi_ref, h, th_h
real(rp) x, y, awloc_d, awloc_c, wsum, enorm, w_s, w_f, tick_med, pw64, pw32, v
real(rp) dstat(fel_fp32_nq$), sc(fel_fp32_nq$), d7, d8, d9
integer(c_int64_t) cret
integer is, ip, n, ng, ifld, ix, iy, im, ipl, n_per, nplane_l, jp

!

p0_mc = fel_p0_mc(beam)
gamma0 = fel_gamma0(beam)
ng = size(ff(1)%wf%Ex, 1)
first = ff(1)%slip%first
cret = nint((phi0_new - phi0) * fel_dev_ticks_per_rad$, c_int64_t)
allocate (s64(ng, ng), e64(ng, ng), sdev(ng, ng), edev(ng, ng), incr(dev%npart))

n_per = max(1, ff(1)%n_per)
nplane_l = size(ff(1)%wf%Ex, 3)

do is = 1, size(beam%slice)
  sl => beam%slice(is)
  n = sl%n

  ! The slice's plane, fel_field_index's mapping, and under a field coarser than the
  ! slices the plane at or below the slice (fel_field_sample), whose source is the
  ! weighted sum of its slices' (coarse_source64).

  jp = (is - 1) / n_per
  ifld = 1 + mod(jp + first, nplane_l)

  call luc_dev_download_slice (is-1, dev%npart, dev%sx, dev%spx, dev%sy, dev%spy, &
                               dev%sg, dev%su)

  dstat = 0
  p32sum = 0
  p64sum = 0
  wsum = 0
  do ip = 1, n
    x = real(dev%sx(ip), rp)
    y = real(dev%sy(ip), rp)
    gam = gamma0 + real(dev%sg(ip), rp)
    p_mc = sqrt(gam**2 - 1)
    pzd = (p_mc - p0_mc) / p0_mc
    delta = real(dev%su(ip), rp) * fel_dev_rad_per_tick$

    ! The step's own phase advance in ticks: the accumulator moved by the RK
    ! increment minus the common cret, so adding cret back isolates the physics.

    incr(ip) = abs(real(dev%su(ip) - dev%su0(ip, is) + cret, rp))

    dstat(1) = max(dstat(1), abs(x - sl%x(ip)))
    dstat(2) = max(dstat(2), abs(real(dev%spx(ip), rp) - sl%px(ip)))
    dstat(3) = max(dstat(3), abs(y - sl%y(ip)))
    dstat(4) = max(dstat(4), abs(real(dev%spy(ip), rp) - sl%py(ip)))
    dstat(5) = max(dstat(5), abs(pzd - sl%pz(ip)))

    ! The CPU phase in the same chart: theta relative to the new reference.

    p_mc = p0_mc * (1 + sl%pz(ip))
    beta = p_mc / sqrt(p_mc**2 + 1)
    theta_rel = ks * sl%z(ip) / beta - ks * dev%z_ref(is)
    dstat(6) = max(dstat(6), abs(delta - theta_rel))

    ! The source phasor of every member, both sides in FP64 from their own states at
    ! that member's phase h*theta, the twin's full-charge normalization.

    awloc_d = fel_fp32_faw (x, y, par%kx, par%ky, par%ax, par%ay, par%cos_t, par%sin_t)
    awloc_c = fel_fp32_faw (sl%x(ip), sl%y(ip), par%kx, par%ky, par%ax, par%ay, &
                            par%cos_t, par%sin_t)
    do im = 1, dev%nfield
      h = par%harm(im)
      phi_ref = h * (phi0_new + ks * dev%z_ref(is))
      e_ip = cmplx(cos(phi_ref + h * delta), -sin(phi_ref + h * delta), rp)
      p32sum(im) = p32sum(im) + sl%weight(ip) * awloc_d * e_ip
      e_ip = cmplx(cos(phi_ref + h * theta_rel), -sin(phi_ref + h * theta_rel), rp)
      p64sum(im) = p64sum(im) + sl%weight(ip) * awloc_c * e_ip
    enddo
    wsum = wsum + sl%weight(ip) * awloc_c
  enddo
  dev%su0(1:dev%npart, is) = dev%su(1:dev%npart)

  sc(1) = maxval(abs(sl%x(1:n))) + 1e-30_rp
  sc(2) = maxval(abs(sl%px(1:n))) + 1e-30_rp
  sc(3) = maxval(abs(sl%y(1:n))) + 1e-30_rp
  sc(4) = maxval(abs(sl%py(1:n))) + 1e-30_rp
  sc(5) = maxval(abs(sl%pz(1:n))) + 1e-30_rp
  sc(6) = 1
  sc(7) = wsum + 1e-30_rp

  fp32%div_slice(1:6, is) = dstat(1:6) / sc(1:6)
  d7 = 0
  do im = 1, dev%nfield
    v = abs(p32sum(im) - p64sum(im)) / sc(7)
    d7 = max(d7, v)
    dev%worst_h(1, im) = max(dev%worst_h(1, im), v)
  enddo
  fp32%div_slice(7, is) = d7
  fp32%bmag64(is) = abs(p64sum(1)) / sc(7)
  fp32%bmag32(is) = abs(p32sum(1)) / sc(7)

  call fel_fp32_median (incr, n, tick_med)
  fp32%ulp_slice(is) = tick_med
  fp32%n_guard(is) = n

  ! The field rows per member: the device's own source grid and post-solve planes
  ! against a fresh FP64 deposit of the shared post-step state at h*theta and the
  ! post-solve records, fel_fp32_field_twin's conventions (the source counted times 2
  ! as the field sees it), every member normalized by the fundamental's post-solve
  ! field norm over its planes. The end-to-end power sums are the fundamental's.

  enorm = 0
  do ipl = 1, dev%npol
    if (ipl == 1) then
      e64 = ff(1)%wf%Ex(:,:,ifld)
    else
      e64 = ff(1)%wf%Ey(:,:,ifld)
    endif
    enorm = enorm + sum(real(e64, rp)**2 + aimag(e64)**2)
  enddo
  enorm = sqrt(enorm) + 1e-30_rp

  d8 = 0
  d9 = 0
  pw64 = 0
  pw32 = 0
  do im = 1, dev%nfield
    h = par%harm(im)
    call luc_dev_download_source_slice (im-1, ifld-1, sdev)

    s64 = 0
    if (n_per == 1) then
      do ip = 1, n
        p_mc = p0_mc * (1 + sl%pz(ip))
        gam = sqrt(p_mc**2 + 1)
        beta = p_mc / gam
        th_h = h * (beam%phi0 + ks * sl%z(ip) / beta)
        call fel_fp32_deposit64 (s64, sl%x(ip), sl%y(ip), th_h, sl%weight(ip) / gam, &
                                 par%scl_w(im), par%gridmax, par%dgrid, &
                                 par%kx, par%ky, par%ax, par%ay, par%cos_t, par%sin_t)
      enddo
    else
      call coarse_source64 (jp, h, par%scl_w(im), s64)
    endif

    w_s = 0
    do iy = 1, ng
      do ix = 1, ng
        w_s = w_s + abs(cmplx(sdev(ix,iy), kind=rp) - s64(ix,iy))**2
      enddo
    enddo

    w_f = 0
    do ipl = 1, dev%npol
      call luc_dev_download_field_slice (im-1, ipl-1, ifld-1, edev)
      if (ipl == 1) then
        e64 = ff(im)%wf%Ex(:,:,ifld)
      else
        e64 = ff(im)%wf%Ey(:,:,ifld)
      endif
      do iy = 1, ng
        do ix = 1, ng
          w_f = w_f + abs(cmplx(edev(ix,iy), kind=rp) - e64(ix,iy))**2
        enddo
      enddo
      if (im == 1) then
        pw64 = pw64 + sum(real(e64, rp)**2 + aimag(e64)**2)
        pw32 = pw32 + sum(real(real(edev, sp), rp)**2 + real(aimag(edev), rp)**2)
      endif
    enddo

    v = sqrt(w_s) * 2 / enorm
    d8 = max(d8, v)
    dev%worst_h(2, im) = max(dev%worst_h(2, im), v)
    v = sqrt(w_f) / enorm
    d9 = max(d9, v)
    dev%worst_h(3, im) = max(dev%worst_h(3, im), v)
  enddo
  fp32%div_slice(8, is) = d8
  fp32%div_slice(9, is) = d9
  fp32%pow64(is) = pw64
  fp32%pow32(is) = pw32
enddo

!------------------------------------------------------------------------------
contains

!+
! Subroutine coarse_source64 (jp, h, scl, s64)
!
! Routine to form the FP64 reference source of window plane jp (0-based) under a field
! coarser than the slices, as fel_spectral_deposit_coarse forms it: the slices on or
! above the plane with the weight 1 - w, those below it with the weight w, each over
! the slices a plane, at the member's phase h theta.
!-

subroutine coarse_source64 (jp, h, scl, s64)

complex(rp) s64(:,:)
real(rp) h, scl, w_l, wgt, p_mc_l, gam_l, beta_l, th_l
integer jp, is2, jq, ip2

!

do is2 = max(1, (jp - 1) * n_per + 1), min(size(beam%slice), (jp + 1) * n_per)
  jq = (is2 - 1) / n_per
  w_l = real(mod(is2 - 1, n_per), rp) / n_per
  if (jq == jp) then
    wgt = (1 - w_l) / n_per
  elseif (jq == jp - 1 .and. w_l /= 0) then
    wgt = w_l / n_per
  else
    cycle
  endif
  do ip2 = 1, beam%slice(is2)%n
    p_mc_l = p0_mc * (1 + beam%slice(is2)%pz(ip2))
    gam_l = sqrt(p_mc_l**2 + 1)
    beta_l = p_mc_l / gam_l
    th_l = h * (beam%phi0 + ks * beam%slice(is2)%z(ip2) / beta_l)
    call fel_fp32_deposit64 (s64, beam%slice(is2)%x(ip2), beam%slice(is2)%y(ip2), th_l, &
                             beam%slice(is2)%weight(ip2) / gam_l, scl * wgt, par%gridmax, par%dgrid, &
                             par%kx, par%ky, par%ax, par%ay, par%cos_t, par%sin_t)
  enddo
enddo

end subroutine coarse_source64

end subroutine fel_device_twin_rows

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_close_run (dev, fp32)
!
! Routine to report what the device did and release it. The report gives the step count
! and the device-busy seconds from the backend's own command-buffer timestamps. A wall
! clock is judged against that pair, and the dispatch floor is their difference. When
! the device held the twin's role over a set of more than one member, its per-member
! worst levels go into the instrument's footer first, since the ten-column stream
! carries only the worst over members. The caller closes that stream afterwards.
!-

subroutine fel_device_close_run (dev, fp32)

type (fel_device_struct) dev
type (fel_fp32_struct) fp32
real(c_double) psec(fel_dev_pass_n$)
integer(c_int64_t) pcount(fel_dev_pass_n$)
integer im, ip, early
character(*), parameter :: r_name = 'fel_device_close_run'

!

if (.not. dev%on) return
call luc_dev_sync ()

if (fp32%on .and. fp32%iu /= 0 .and. dev%nfield > 1) then
  write (fp32%iu, '(a)') '# per member, the device twin''s worst over the run:'
  do im = 1, dev%nfield
    write (fp32%iu, '(a, i0, a, es13.4)') 'worst_phasor_h', dev%harm(im), ' ', dev%worst_h(1, im)
    write (fp32%iu, '(a, i0, a, es13.4)') 'worst_source_h', dev%harm(im), ' ', dev%worst_h(2, im)
    write (fp32%iu, '(a, i0, a, es13.4)') 'worst_field_h', dev%harm(im), ' ', dev%worst_h(3, im)
  enddo
endif

call out_io (s_info$, r_name, 'Device: \i0\ steps encoded, device busy \f10.3\ s.', &
             i_array = [dev%nstep], r_array = [real(luc_dev_seconds(), rp)])
call fel_record_int ('timing', 'device_steps', 'The steps the device encoded.', dev%nstep)
call fel_record_real ('timing', 'device_busy', 's', 'The time the device was busy, as its command ' // &
      'buffers clock it.', real(luc_dev_seconds(), rp))

! The per-pass table, when the run asked for it. The passes of one kind in a step sum
! into one line. The transverse map runs twice a step, and the filter and the solve are
! four dispatches each, so the count says how many encoders went into each figure. The
! sum is reported against the busy seconds above, the same time as the command buffer
! clocks it instead of the encoders inside it.

if (dev%timing) then
  early = luc_dev_pass_seconds (psec, pcount, fel_dev_pass_n$)
  call out_io (s_info$, r_name, 'Device per pass, seconds and encoders:')
  do ip = 1, fel_dev_pass_n$
    call fel_record_real ('timing', 'device_pass_' // trim(fel_dev_pass_name$(ip)), 's', 'The device''s time in this ' // &
          'kind of pass, under run.device_timing.', real(psec(ip), rp))
    call fel_record_int ('timing', 'device_pass_' // trim(fel_dev_pass_name$(ip)) // '_encoders', &
          'The encoders of this kind of pass.', int(pcount(ip)))
    call out_io (s_info$, r_name, '  ' // fel_dev_pass_name$(ip) // &
                 ' \f10.4\ s over \i0\ encoders.', &
                 r_array = [real(psec(ip), rp)], i_array = [int(pcount(ip))])
  enddo
  call out_io (s_info$, r_name, '  the six together \f10.4\ s against the busy ' // &
               '\f10.4\ s above.', &
               r_array = [real(sum(psec), rp), real(luc_dev_seconds(), rp)])
  if (early > 0) then
    call out_io (s_warn$, r_name, 'The sample buffer filled \i0\ times, so that many ' // &
                 'command buffers were committed early.', &
                 'The batching those steps ran under was the instrument''s, not the run''s.', &
                 i_array = [early])
  endif
endif

call luc_dev_close ()

end subroutine fel_device_close_run

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_dep_scale (dev, s_bound, origin, dep_scale, err_flag)
!
! Routine to choose the deposit's fixed-point scale from a bound on what one cell can
! hold, and to refuse a bound the kernel's arithmetic cannot carry. Both modes deposit
! through the same accumulator and differ only in how the bound is built. So the choice,
! the two refusals and the origin line live here once.
!
! The scale is the largest power of two that keeps the bounded per-cell sum inside the
! accumulator. The scale and its reciprocal are then exact, and the conversion back to a
! float source costs one rounding.
!
! The headroom is the margin the fixed point wins by. A quantum below the FP32 spacing of
! the bound resolves the accumulator more finely than the float accumulation it replaces.
! The bits between the two are what the run reports. With too few of them the run is
! refused here, before the first step converts anything.
!
! Note: The scale is chosen against the same bound the headroom is taken against. So their
! product lands between 2^61 and 2^62 whatever the input file, and the headroom is 37 bits. No
! input file reaches the headroom refusal. Raising fel_dev_dep_bits_min$ past 37 fires it.
!
! The scale and its reciprocal reach the kernel in single precision, so both must be
! finite and normal there. The headroom cannot catch that, for the same reason it always
! reads 37 bits. A bound below about 5e-20 V/m sends the scale past the largest float,
! and a bound above about 4e56 V/m sends its reciprocal there. Either would deposit
! through an infinity while the headroom still read healthy.
!
! Input:
!   dev      -- fel_device_struct: The device state. dep_mutate shifts the scale.
!   s_bound  -- real(rp): The bound on one cell's accumulated source [V/m].
!   origin   -- character(*): What the bound is built from, for the origin line.
!
! Output:
!   dep_scale -- real(rp): Ticks per V/m, a power of two.
!   err_flag  -- logical: Set True if the bound cannot be carried. False otherwise.
!-

subroutine fel_device_dep_scale (dev, s_bound, origin, dep_scale, err_flag)

type (fel_device_struct) dev
real(rp) s_bound, dep_scale
character(*) origin
logical err_flag

real(rp) dscale_sp, dsinv_sp
integer dep_bits
character(*), parameter :: r_name = 'fel_device_dep_scale'

!

err_flag = .true.
dep_scale = 1

if (s_bound <= 0) then
  call out_io (s_error$, r_name, 'THE DEVICE DEPOSIT SCALE HAS NO POSITIVE BOUND.', 'PLEASE REPORT THIS!')
  return
endif

dep_scale = 2.0_rp ** (floor(log(fel_dev_dep_room$ / s_bound) / log(2.0_rp)) + dev%dep_mutate)

! dep_mutate is zero in every run except the check of what the quantum costs. The shift is
! a power of two, so it moves the quantum and leaves everything else alone. That separates
! the quantization from the phase and arithmetic error. A shift down coarsens the quantum
! and eats the headroom, so a large enough shift is refused below like any other
! unusable scale.

! The FP32 spacing at the bound lies between 2^-24 and 2^-23 of it. The narrower is
! taken, so the reported headroom is the one the bound's own binade cannot undercut.

dep_bits = floor(log(0.5_rp * epsilon(1.0_sp) * s_bound * dep_scale) / log(2.0_rp))

dscale_sp = real(real(dep_scale, sp), rp)
dsinv_sp = real(1.0_sp / real(dep_scale, sp), rp)
if (.not. (dscale_sp > tiny(1.0_sp) .and. dscale_sp < huge(1.0_sp) .and. &
           dsinv_sp > tiny(1.0_sp) .and. dsinv_sp < huge(1.0_sp))) then
  call out_io (s_error$, r_name, &
       'THE DEVICE DEPOSIT SCALE IS NOT REPRESENTABLE IN THE KERNEL''S SINGLE PRECISION.', &
       'THE BOUND ON ONE CELL IS \es10.2\ V/M, WHICH ASKS FOR A SCALE OF 2^\i0\ .', &
       r_array = [s_bound], i_array = [nint(log(dep_scale) / log(2.0_rp))])
  return
endif

if (dep_bits < fel_dev_dep_bits_min$) then
  call out_io (s_error$, r_name, &
       'THE DEVICE DEPOSIT CANNOT CARRY ITS BOUND AND ITS PRECISION AT ONCE.', &
       'THE BOUND ON ONE CELL IS \es10.2\ V/M AND THE QUANTUM SITS \i0\ BITS BELOW', &
       'THE FP32 SPACING THERE, WHERE \i0\ ARE NEEDED.', &
       r_array = [s_bound], i_array = [dep_bits, fel_dev_dep_bits_min$])
  return
endif

if (.not. dev%dep_told) then
  dev%dep_told = .true.
  call fel_record_int ('run', 'device_deposit_bits', 'The bits by which the quantum of the device''s ' // &
        'fixed-point deposit sits below the FP32 spacing of the deposit''s bound.', dep_bits)
  call out_io (s_info$, r_name, 'Device: the deposit accumulates in fixed point at 2^\i0\ ticks ' // &
               'per V/m,', '  bounded by \es9.2\ V/m in one cell (' // trim(origin) // '),', &
               '  with the quantum \i0\ bits below the FP32 spacing of that bound.', &
               r_array = [s_bound], &
               i_array = [nint(log(dep_scale) / log(2.0_rp)), dep_bits])
endif

err_flag = .false.

end subroutine fel_device_dep_scale

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_unavg_begin (dev, nsub, err_flag)
!
! Routine to size the unaveraged mode's own device buffers for one segment and clear the
! ledger's banked spontaneous energy. It is called at an unaveraged element's entry,
! after fel_device_element_begin has made the beam and the field resident in that mode's
! chart. The per-substep stage factors and carrier rotators are sized here because nsub
! is the segment's (fel_unavg_setup). The banked energy is cleared because the caller
! reads it as this element's own.
!
! Input:
!   nsub     -- integer: Substeps in one record step of this segment.
!
! Output:
!   dev      -- fel_device_struct: Ready for fel_device_unavg_step.
!   err_flag -- logical: Set True if the backend refuses. False otherwise.
!-

subroutine fel_device_unavg_begin (dev, nsub, err_flag)

type (fel_device_struct) dev
integer nsub
logical err_flag

character(kind=c_char) c_reason(256)
character(256) reason
character(*), parameter :: r_name = 'fel_device_unavg_begin'

!

err_flag = .false.
if (.not. dev%on) return

if (luc_dev_unavg_begin(int(nsub, c_int), c_reason, 256) /= 0) then
  call from_c (c_reason, reason)
  call out_io (s_error$, r_name, 'DEVICE REFUSED THE UNAVERAGED SEGMENT: ' // trim(reason) // '.')
  err_flag = .true.
  return
endif
dev%nsub = nsub

end subroutine fel_device_unavg_begin

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_unavg_step (dev, par, fq, cbase, err_flag)
!
! Routine to encode one unaveraged record step: nsub substeps of clear, half push,
! radiation kick with its deposit, half push, the ledger's spontaneous reduction and
! the four-pass solve, all in one command buffer. Nothing is waited on here.
!
! Input:
!   par         -- fel_device_unavg_par_struct: The step's constants, from the caller.
!   fq(:,:,:,:) -- real(rp): The stage factors, (4, 4 stages, 2 halves, nsub), as
!                    unavg_field_quartet built them. Rounded to FP32 here.
!   cbase(:,:)  -- complex(rp): e^{i(psi_mid - ks tau_ref)}, (nslice, nsub). FP64 on the
!                    caller's side and rounded once here. psi_mid reaches some 1700
!                    radians over a segment, which no float carries. So the caller
!                    reduces it modulo 2 pi before it becomes a rotator.
!
! Output:
!   dev         -- fel_device_struct: One more record step encoded.
!   err_flag    -- logical: Set True if the backend refuses. False otherwise.
!-

subroutine fel_device_unavg_step (dev, par, fq, cbase, err_flag)

type (fel_device_struct) dev
type (fel_device_unavg_par_struct) par
real(rp) fq(:,:,:,:)
complex(rp) cbase(:,:)
logical err_flag

real(c_float), allocatable :: sfq(:)
complex(c_float_complex), allocatable :: scb(:)
integer j, k, m, is, n
character(kind=c_char) c_reason(256)
character(256) reason
character(*), parameter :: r_name = 'fel_device_unavg_step'

!

err_flag = .false.

allocate (sfq(4 * 4 * 2 * par%nsub))
n = 0
do j = 1, par%nsub
  do m = 1, 2
    do k = 1, 4
      sfq(n+1:n+4) = real(fq(1:4, k, m, j), c_float)
      n = n + 4
    enddo
  enddo
enddo

allocate (scb(par%nsub * dev%nslice))
n = 0
do j = 1, par%nsub
  do is = 1, dev%nslice
    n = n + 1
    scb(n) = cmplx(cbase(is, j), kind = c_float_complex)
  enddo
enddo

if (luc_dev_unavg_step(par, sfq, scb, c_reason, 256) /= 0) then
  call from_c (c_reason, reason)
  call out_io (s_error$, r_name, 'DEVICE UNAVERAGED STEP REFUSED: ' // trim(reason) // '.')
  err_flag = .true.
  return
endif
dev%nstep = dev%nstep + 1

end subroutine fel_device_unavg_step

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_unavg_ledger (dev, beam, dE_step, u_spont)
!
! Routine to read the unaveraged ledger's two device-side terms.
!
! dE_step is the beam energy the kicks moved over the record step just encoded. gamma
! changes only in the kick, exactly (B does no work). So the step's change is
! sum w (gamma_end - gamma_start) m_e, and the device holds the two energy offsets. The
! sum runs in FP64 slice by slice and particle by particle, the CPU step's own order, so
! no thread and no device schedule reaches the answer.
!
! u_spont is the energy this element's deposits banked as spontaneous emission:
! 4 sum|src|^2 over the source grid and over every substep. It is the one field-energy
! term the kick/deposit duality does not charge to the beam.
!
! Output:
!   dE_step -- real(rp): The record step's kick-side beam energy change [J].
!   u_spont -- real(rp): The element's banked spontaneous energy so far [J].
!-

subroutine fel_device_unavg_ledger (dev, beam, dE_step, u_spont)

type (fel_device_struct) dev
type (fel_beam_struct) beam
real(rp) dE_step, u_spont

real(c_float), allocatable :: g0(:), g1(:)
integer is, ip, n

!

dE_step = 0
u_spont = 0
if (.not. dev%resident) return

allocate (g0(dev%npart), g1(dev%npart))
do is = 1, size(beam%slice)
  n = beam%slice(is)%n
  call luc_dev_download_g0 (is-1, dev%npart, g0)
  call luc_dev_download_slice (is-1, dev%npart, dev%sx, dev%spx, dev%sy, dev%spy, g1, dev%su)
  do ip = 1, n
    dE_step = dE_step + beam%slice(is)%weight(ip) * (real(g1(ip), rp) - real(g0(ip), rp)) * m_electron
  enddo
enddo

u_spont = real(luc_dev_unavg_spont(), rp)

end subroutine fel_device_unavg_ledger

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_unavg_twin_begin (dev, beam, ff, s0, nsub, mutate, err_flag)
!
! Routine to put the device in the twin's role for one unaveraged record step, part one.
! The shared pre-step state uploads in the unaveraged chart, the field images round from
! the pre-step FP64 records, and the work buffers are sized on the first step. The
! encoded step then runs while the FP64 path advances the same record step.
!
! Lockstep only, so the state is rebuilt from FP64 every record step and the lag
! reference moves to the slice's own mean. Residency is never claimed. A readback of twin
! state into the run's arrays would make the instrument steer what it observes.
!
! Input:
!   s0(:,:,:) -- real(rp): Pre-step FP64 state, (6, npart, nslice) as x, px, y, py,
!                  z, pz in the beam's stored chart. px carries the quiver mid-segment,
!                  and the conversion here is fel_unavg_step's own.
!   nsub      -- integer: Substeps in one record step of this segment.
!   mutate    -- logical: run.fp32_mutate. Coarsen the uploaded lag accumulator?
!-

subroutine fel_device_unavg_twin_begin (dev, beam, ff, s0, nsub, mutate, err_flag)

type (fel_device_struct) dev
type (fel_beam_struct) beam
type (fel_field_struct) ff(:)
real(rp) s0(:,:,:)
integer nsub
logical mutate, err_flag

real(rp) p0_mc, gamma0, ks, p_mc, gam, beta, tau_r, delta
integer is, ip, n

!

err_flag = .false.
p0_mc = fel_p0_mc(beam)
gamma0 = fel_gamma0(beam)
ks = twopi / beam%wavelength

call fel_device_ensure_capacity (dev, beam)
if (dev%nsub /= nsub) then
  call fel_device_unavg_begin (dev, nsub, err_flag)
  if (err_flag) return
endif

do is = 1, size(beam%slice)
  n = beam%slice(is)%n
  tau_r = 0
  do ip = 1, n
    p_mc = p0_mc * (1 + s0(6, ip, is))
    gam = sqrt(p_mc**2 + 1)
    tau_r = tau_r - s0(5, ip, is) / (p_mc / gam)
  enddo
  if (n > 0) tau_r = tau_r / n
  dev%z_ref(is) = tau_r

  do ip = 1, n
    dev%sx(ip) = real(s0(1, ip, is), c_float)
    dev%sy(ip) = real(s0(3, ip, is), c_float)
    dev%spx(ip) = real(s0(2, ip, is) * p0_mc, c_float)
    dev%spy(ip) = real(s0(4, ip, is) * p0_mc, c_float)
    dev%sw(ip) = real(beam%slice(is)%weight(ip), c_float)
    p_mc = p0_mc * (1 + s0(6, ip, is))
    gam = sqrt(p_mc**2 + 1)
    beta = p_mc / gam
    dev%sg(ip) = real(gam - gamma0, c_float)
    delta = ks * (-s0(5, ip, is) / beta) - ks * tau_r
    dev%su(ip) = nint(delta * fel_dev_ticks_per_rad$, c_int64_t)

    ! The fp32_mutate hook coarsens the shared state here, as the averaged twin coarsens
    ! its own accumulator. 65536 ticks is 9.6e-5 rad, which the recorded rows must feel.
    ! Without the hook only the run's own arithmetic is under test, and a level nothing
    ! can move proves nothing.

    if (mutate) dev%su(ip) = 65536_c_int64_t * (dev%su(ip) / 65536_c_int64_t)
  enddo
  do ip = n+1, dev%npart
    dev%sx(ip) = 0;  dev%spx(ip) = 0;  dev%sy(ip) = 0;  dev%spy(ip) = 0
    dev%sg(ip) = 0;  dev%sw(ip) = 0;  dev%su(ip) = 0
  enddo
  dev%su0(:, is) = dev%su
  call luc_dev_upload_slice (is-1, dev%npart, dev%sx, dev%spx, dev%sy, dev%spy, &
                             dev%sg, dev%su, dev%sw)
enddo

call fel_device_upload_fields (dev, ff)

end subroutine fel_device_unavg_twin_begin

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Subroutine fel_device_unavg_twin_rows (dev, fp32, beam, ff, ks, de_cpu, deturn)
!
! Routine to put the device in the twin's role, part two. It reads the device state back
! after the record step and fills fel_fp32_mod's nine rows against the FP64 unaveraged
! path. The columns mean what that mode's own twin makes them mean. Rows 1 to 4 are the
! quiver chart, so they are a worst per-particle difference and see the common offset an
! rms would miss. Row 8 is the ledger's kick-side term and row 9 the field.
!
! The guard is the median per-record-step phase increment in ticks of the fixed-point
! quantum. There is no common advance to subtract here. The accumulator carries the lag
! alone, where the averaged chart carries the whole theta and the step's phi0 advance
! comes out of it.
!
! Input:
!   de_cpu(:) -- real(rp): The FP64 step's kick-side energy change per slice [J].
!   deturn(:) -- real(rp): The FP64 step's energy turnover per slice [J], the sum of
!                  the absolute exchanges, which is what row 8 is scaled by. Over a
!                  record step the gains and losses very nearly cancel, so the net is
!                  a small difference of large exchanges and a ratio against it says
!                  nothing about precision.
!-

subroutine fel_device_unavg_twin_rows (dev, fp32, beam, ff, ks, de_cpu, deturn)

type (fel_device_struct) dev
type (fel_fp32_struct) fp32
type (fel_beam_struct), target :: beam
type (fel_field_struct) ff(:)
real(rp) ks, de_cpu(:), deturn(:)

type (fel_slice_struct), pointer :: sl
complex(c_float_complex), allocatable :: edev(:,:)
real(c_float), allocatable :: g0(:)
real(rp), allocatable :: incr(:)
real(rp) p0_mc, gamma0, gam, p_mc, beta, pzd, delta, tau64, th32, th64
real(rp) dstat(fel_fp32_nq$), sc(fel_fp32_nq$), wsum, tick_med, de_dev
real(rp) p32r, p32i, p64r, p64i, w_f, enorm
integer is, ip, n, ng, ifld, ix, iy

!

p0_mc = fel_p0_mc(beam)
gamma0 = fel_gamma0(beam)
ng = size(ff(1)%wf%Ex, 1)
allocate (edev(ng, ng), incr(dev%npart), g0(dev%npart))

do is = 1, size(beam%slice)
  sl => beam%slice(is)
  n = sl%n
  ifld = 1 + mod(is - 1 + ff(1)%slip%first, size(ff(1)%wf%Ex, 3))

  call luc_dev_download_g0 (is-1, dev%npart, g0)
  call luc_dev_download_slice (is-1, dev%npart, dev%sx, dev%spx, dev%sy, dev%spy, &
                               dev%sg, dev%su)

  dstat = 0
  wsum = 0
  de_dev = 0
  p32r = 0;  p32i = 0;  p64r = 0;  p64i = 0
  do ip = 1, n
    gam = gamma0 + real(dev%sg(ip), rp)
    p_mc = sqrt(gam**2 - 1)
    pzd = (p_mc - p0_mc) / p0_mc
    delta = real(dev%su(ip), rp) * fel_dev_rad_per_tick$
    incr(ip) = abs(real(dev%su(ip) - dev%su0(ip, is), rp))
    de_dev = de_dev + sl%weight(ip) * (real(dev%sg(ip), rp) - real(g0(ip), rp)) * m_electron

    p_mc = p0_mc * (1 + sl%pz(ip))
    beta = p_mc / sqrt(p_mc**2 + 1)
    tau64 = -sl%z(ip) / beta
    th32 = -(ks * dev%z_ref(is) + delta)
    th64 = -ks * tau64

    dstat(1) = max(dstat(1), abs(real(dev%sx(ip), rp) - sl%x(ip)))
    dstat(2) = max(dstat(2), abs(real(dev%spx(ip), rp) / p0_mc - sl%px(ip)))
    dstat(3) = max(dstat(3), abs(real(dev%sy(ip), rp) - sl%y(ip)))
    dstat(4) = max(dstat(4), abs(real(dev%spy(ip), rp) / p0_mc - sl%py(ip)))
    dstat(5) = max(dstat(5), abs(pzd - sl%pz(ip)))
    dstat(6) = max(dstat(6), abs(modulo(th32 - th64 + pi, twopi) - pi))

    wsum = wsum + sl%weight(ip)
    p32r = p32r + sl%weight(ip) * cos(th32)
    p32i = p32i - sl%weight(ip) * sin(th32)
    p64r = p64r + sl%weight(ip) * cos(th64)
    p64i = p64i - sl%weight(ip) * sin(th64)
  enddo

  sc(1) = maxval(abs(sl%x(1:n))) + 1e-30_rp
  sc(2) = maxval(abs(sl%px(1:n))) + 1e-30_rp
  sc(3) = maxval(abs(sl%y(1:n))) + 1e-30_rp
  sc(4) = maxval(abs(sl%py(1:n))) + 1e-30_rp
  sc(5) = maxval(abs(sl%pz(1:n))) + 1e-30_rp
  sc(6) = 1
  sc(7) = wsum + 1e-30_rp

  fp32%div_slice(1:6, is) = dstat(1:6) / sc(1:6)
  fp32%div_slice(7, is) = sqrt((p32r - p64r)**2 + (p32i - p64i)**2) / sc(7)
  fp32%div_slice(8, is) = abs(de_dev - de_cpu(is)) / (deturn(is) + 1e-30_rp)
  fp32%bmag64(is) = sqrt(p64r**2 + p64i**2) / sc(7)
  fp32%bmag32(is) = sqrt(p32r**2 + p32i**2) / sc(7)

  ! The field row covers the whole record, both planes when two are live. The difference
  ! and the norm are summed over the planes, so the row compares the field the slice holds
  ! and not one of its components.

  call luc_dev_download_field_slice (0, 0, ifld-1, edev)
  w_f = 0
  enorm = 0
  do iy = 1, ng
    do ix = 1, ng
      w_f = w_f + abs(cmplx(edev(ix,iy), kind=rp) - ff(1)%wf%Ex(ix,iy,ifld))**2
      enorm = enorm + real(ff(1)%wf%Ex(ix,iy,ifld), rp)**2 + aimag(ff(1)%wf%Ex(ix,iy,ifld))**2
    enddo
  enddo
  fp32%pow32(is) = sum(real(real(edev, sp), rp)**2 + real(aimag(edev), rp)**2)

  if (allocated(ff(1)%wf%Ey)) then
    call luc_dev_download_field_slice (0, 1, ifld-1, edev)
    do iy = 1, ng
      do ix = 1, ng
        w_f = w_f + abs(cmplx(edev(ix,iy), kind=rp) - ff(1)%wf%Ey(ix,iy,ifld))**2
        enorm = enorm + real(ff(1)%wf%Ey(ix,iy,ifld), rp)**2 + aimag(ff(1)%wf%Ey(ix,iy,ifld))**2
      enddo
    enddo
    fp32%pow32(is) = fp32%pow32(is) + &
                     sum(real(real(edev, sp), rp)**2 + real(aimag(edev), rp)**2)
  endif

  fp32%div_slice(9, is) = sqrt(w_f) / (sqrt(enorm) + 1e-30_rp)
  fp32%pow64(is) = enorm

  call fel_fp32_median (incr, n, tick_med)
  fp32%ulp_slice(is) = tick_med
  fp32%n_guard(is) = n
enddo

end subroutine fel_device_unavg_twin_rows

!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!------------------------------------------------------------------------------
!+
! Function fel_dev_pair_loss (ngrid) result (loss)
!
! Routine to project the fraction of the field's energy the device's FP32 transform pair
! loses each time it runs on an ngrid-point grid, fel_dev_stage_loss$ a butterfly stage
! over the 2 log2(ngrid) stages of a forward and an inverse transform. The device takes
! powers of two only, so the stage count is exact.
!-

function fel_dev_pair_loss (ngrid) result (loss)

real(rp) loss
integer ngrid, n, nstage

nstage = 0
n = ngrid
do while (n > 1)
  n = n / 2
  nstage = nstage + 1
enddo
loss = fel_dev_stage_loss$ * 2 * nstage

end function fel_dev_pair_loss

end module fel_device_mod
