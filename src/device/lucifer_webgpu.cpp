// A WebGPU implementation of the device seam (lucifer_device.h), written against the
// standard webgpu.h: it builds natively with Dawn and for the browser with Emscripten's
// emdawnwebgpu port, where a wait on the device suspends the WebAssembly stack (JSPI).
//
// It carries what the Metal backend does but per-pass timing, which it refuses: the
// averaged step and the unaveraged mode, the field set (harmonic members, or two
// polarization planes), the chamber wake, the source filter and the spectral propagator.
//
// The kernels are lucifer_metal.mm's, transcribed to WGSL: trk_half, push, zero_src,
// deposit, unavg_push, unavg_kick, unavg_spont, field_energy, tau_pass and the four-pass
// transform, with the same shapes. Four things differ from that file, and they are what a reader should check
// first.
//
//   64-bit integers. WGSL has none, so the phase accumulator and the fixed-point source
//   are pairs of 32-bit words with the carries written out (f2i64, add64, i64f). The
//   buffers hold the same bytes as the Metal backend's.
//
//   No shared memory. A WebGPU buffer is not host memory, so the host keeps a copy of
//   the particle and field buffers. An upload writes the copy and marks the slice or
//   plane, and the marked regions go to the device before the next step is encoded. A
//   download reads the copy, which sync() refreshes from the device when a step has run
//   since. That keeps the header's concurrency contract: after one serial sync the
//   transfers are copies of disjoint regions of host memory. A download with no sync
//   before it, which the contract makes a serial call, reads its own slice or plane
//   alone, so the slippage's one plane a step does not bring the whole record back.
//
//   Eight storage buffers a kernel, which is what WebGPU promises. The four transverse
//   coordinates of a particle are one buffer of (x, px, y, py), where Metal has four,
//   and the chamber wake rides at the end of the rotators' buffer. A substep's stage
//   factors and carrier rotators are reached by an index in the kernel's uniform, where
//   Metal binds the buffer at an offset, so a record step is one submission a substep.
//
//   Precise math. WGSL offers no switch for it, so a compiler below this may fuse a
//   product with an addition. The backend is therefore judged by the lockstep
//   instrument's levels and is not expected to match the Metal backend bit for bit.
//
// The uniform structs below are mirrored in host C++ beside the WGSL. Each holds only
// 32-bit scalars, so both sides lay it out the same way without padding rules.

#include "lucifer_device.h"

#include <webgpu/webgpu.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace {

// ---------------- the kernels ----------------

const char *kCommon = R"WGSL(
const TICKS_PER_RAD: f32 = 683565275.576;   // 2^32 / 2 pi
const RAD_PER_TICK: f32 = 1.46291808e-9;    // 2 pi / 2^32

// The phase of a 64-bit accumulator is its low word read as a signed fraction of a
// period, lucifer_metal.mm's phase_of.
fn phase_of(lo: u32) -> f32 { return f32(bitcast<i32>(lo)) * RAD_PER_TICK; }

fn cmul(a: vec2f, b: vec2f) -> vec2f { return vec2f(a.x*b.x - a.y*b.y, a.x*b.y + a.y*b.x); }

// The field set, lucifer_metal.mm's SetPar: per member the harmonic number as a factor,
// the coupling fc(h)/(sqrt(2) m_e) and the deposit scale, and the polarization pair as
// the gather reads it (conjugated) and the field add writes it, each (re0, im0, re1, im1).
struct FieldPar { h: f32, rtmp: f32, scl: f32, pad: f32 }
struct SetPar { f: array<FieldPar, 9>, polc: vec4f, pol: vec4f }

// 64-bit two's complement integers as (low, high) words.
fn neg64(u: vec2u) -> vec2u {
  let lo = ~u.x + 1u;
  return vec2u(lo, ~u.y + select(0u, 1u, lo == 0u));
}
fn add64(a: vec2u, b: vec2u) -> vec2u {
  let lo = a.x + b.x;
  return vec2u(lo, a.y + b.y + select(0u, 1u, lo < a.x));
}
// rint(v) as a 64-bit integer, for |v| < 2^63. Every step is exact: a float at or above
// 2^24 is an integer, and the split by 2^32 only moves the exponent.
fn f2i64(v: f32) -> vec2u {
  let r = round(v);
  let m = abs(r);
  let hi = floor(m * (1.0 / 4294967296.0));
  let lo = m - hi * 4294967296.0;
  let u = vec2u(u32(lo), u32(hi));
  if (r < 0.0) { return neg64(u); }
  return u;
}
// A 64-bit integer as a float with one rounding. The top 32 significant bits are kept
// and the bits below them fold into the last one as a sticky bit, which sits far below
// where the float rounds.
fn i64f(u: vec2u) -> f32 {
  let neg = (u.y & 0x80000000u) != 0u;
  var m = u;
  if (neg) { m = neg64(u); }
  var f: f32;
  if (m.y == 0u) {
    f = f32(m.x);
  } else {
    let lz = countLeadingZeros(m.y);
    var top = m.y;
    var rest = m.x;
    if (lz > 0u) {
      top = (m.y << lz) | (m.x >> (32u - lz));
      rest = m.x << lz;
    }
    if (rest != 0u) { top = top | 1u; }
    f = ldexp(f32(top), i32(32u - lz));
  }
  return select(f, -f, neg);
}
)WGSL";

const char *kTrk = R"WGSL(
struct TrkPar {
  delz: f32, inv_e0: f32, k1x: f32, k1y: f32, kz: f32, cos_t: f32, sin_t: f32,
  ax: f32, ay: f32,
  n: u32, helical: u32, leading: u32,
}
@group(0) @binding(0) var<storage, read_write> T: array<vec4f>;   // x, px, y, py
@group(0) @binding(1) var<storage, read> G: array<f32>;
@group(0) @binding(2) var<uniform> P: TrkPar;

// quad_mat2_calc: k1 > 0 defocuses.
fn quad_map(k1: f32, length: f32, rel_p: f32, v: vec2f) -> vec2f {
  let sqrt_k = sqrt(abs(k1));
  let sk_l = sqrt_k * length;
  var cx: f32;
  var sx: f32;
  if (abs(sk_l) < 1e-10) {
    let k_l2 = k1 * length * length;
    cx = 1.0 + k_l2 * 0.5;
    sx = (1.0 + k_l2 / 6.0) * length;
  } else if (k1 < 0.0) {
    cx = cos(sk_l);
    sx = sin(sk_l) / sqrt_k;
  } else {
    cx = cosh(sk_l);
    sx = sinh(sk_l) / sqrt_k;
  }
  return vec2f(cx * v.x + (sx / rel_p) * v.y, (k1 * sx * rel_p) * v.x + cx * v.y);
}

@compute @workgroup_size(256)
fn trk_half(@builtin(global_invocation_id) id: vec3u) {
  let gid = id.x;
  if (gid >= P.n) { return; }
  let t0 = T[gid];
  var x = t0.x;
  var px = t0.y;
  var y = t0.z;
  var py = t0.w;
  let rel_p = 1.0 + G[gid] * P.inv_e0;
  let k1xx = P.k1x / (rel_p * rel_p);
  let k1yy = P.k1y / (rel_p * rel_p);
  let k3l = 2.0 * P.delz * k1yy;
  let offset = (P.ax != 0.0 || P.ay != 0.0);
  if (offset) { x -= P.ax; y -= P.ay; }

  if (P.sin_t != 0.0) {
    var t = P.cos_t * x + P.sin_t * y;
    y = -P.sin_t * x + P.cos_t * y;
    x = t;
    t = P.cos_t * px + P.sin_t * py;
    py = -P.sin_t * px + P.cos_t * py;
    px = t;
  }
  if (P.leading != 0u) {
    py += k3l * rel_p * P.kz * P.kz * y * y * y / 3.0;
    if (P.helical != 0u) { px += k3l * rel_p * P.kz * P.kz * x * x * x / 3.0; }
  }
  let mx = quad_map(k1xx, P.delz, rel_p, vec2f(x, px));
  let my = quad_map(k1yy, P.delz, rel_p, vec2f(y, py));
  x = mx.x;  px = mx.y;
  y = my.x;  py = my.y;
  if (P.leading == 0u) {
    py += k3l * rel_p * P.kz * P.kz * y * y * y / 3.0;
    if (P.helical != 0u) { px += k3l * rel_p * P.kz * P.kz * x * x * x / 3.0; }
  }
  if (P.sin_t != 0.0) {
    var t = P.cos_t * x - P.sin_t * y;
    y = P.sin_t * x + P.cos_t * y;
    x = t;
    t = P.cos_t * px - P.sin_t * py;
    py = P.sin_t * px + P.cos_t * py;
    px = t;
  }
  if (offset) { x += P.ax; y += P.ay; }
  T[gid] = vec4f(x, px, y, py);
}
)WGSL";

const char *kPush = R"WGSL(
struct PushPar {
  dz: f32, ks: f32, qres: f32, gam0: f32, p0_mc: f32, kx: f32, ky: f32, ax: f32, ay: f32,
  cos_t: f32, sin_t: f32, gridmax: f32, dgrid: f32, aw: f32, qmut: f32,
  ngrid: u32, npart: u32, nslice: u32, first: u32, nplane: u32, n: u32,
  ncret_lo: u32, ncret_hi: u32,   // minus the step's phi0 advance, in ticks
  nf: u32, npol: u32,
  wake: u32,                      // 1 = add the slice's chamber-wake decrement to gamma
  n_per: u32, ntot: u32,          // slices a plane, and the planes of a set with the pad
}
@group(0) @binding(0) var<storage, read_write> G: array<f32>;
@group(0) @binding(1) var<storage, read_write> U: array<u32>;
@group(0) @binding(2) var<storage, read> T: array<vec4f>;   // x, px, y, py
@group(0) @binding(3) var<storage, read> F: array<vec2f>;
// The rotators, member-major over slices, and after them the chamber wake's decrement of
// gamma a slice in the x of one more entry each.
@group(0) @binding(4) var<storage, read> BASE: array<vec2f>;
@group(0) @binding(5) var<uniform> P: PushPar;
@group(0) @binding(6) var<uniform> S: SetPar;

struct Acc { gg: f32, pp: f32 }
alias RP = array<vec2f, 9>;

fn gather4(b: u32, wx: f32, wy: f32) -> vec2f {
  return F[b] * (wx * wy)
       + F[b + 1u] * ((1.0 - wx) * wy)
       + F[b + P.ngrid] * (wx * (1.0 - wy))
       + F[b + P.ngrid + 1u] * ((1.0 - wx) * (1.0 - wy));
}

// The record planes a beam slice reads and the second's weight, fel_field_sample: with
// one plane a slice the plane at the slice alone, else the plane at or below it and the
// one above by the linear weight along tau. The ring offset applies to the window's
// planes, which the pad follows unrotated.
struct Planes { fs: u32, fs2: u32, w2: f32 }
fn slice_planes(is: u32) -> Planes {
  if (P.n_per == 1u) {
    let fs = (is + P.first) % P.nplane;
    return Planes(fs, fs, 0.0);
  }
  let jp = is / P.n_per;
  return Planes((jp + P.first) % P.nplane, (jp + 1u + P.first) % P.nplane,
                f32(is - jp * P.n_per) / f32(P.n_per));
}

// One plane set's field at a slice: the plane, or the two about it by their weights.
fn gather_set(blk: u32, pl: Planes, cell: u32, wx: f32, wy: f32) -> vec2f {
  let nn = P.ngrid * P.ngrid;
  let c = gather4((blk + pl.fs) * nn + cell, wx, wy);
  if (pl.w2 > 0.0) { return c * (1.0 - pl.w2) + gather4((blk + pl.fs2) * nn + cell, wx, wy) * pl.w2; }
  return c;
}

// fel_ode_multi's sum: every member's gathered phasor times its own rotator at its own
// phase h*d. One member with h = 1 is the single-field stage, term for term.
fn ode(g: f32, d: f32, btpar: f32, rp: ptr<function, RP>, is: u32, k: Acc) -> Acc {
  var ctmp = vec2f(0.0);
  for (var m = 0u; m < P.nf; m++) {
    let dm = S.f[m].h * d;
    let rot = cmul(BASE[m * P.nslice + is], vec2f(cos(dm), -sin(dm)));
    ctmp += cmul((*rp)[m], rot);
  }
  let gam_l = P.gam0 + g;
  let btper = btpar + (-2.0 / P.ks) * ctmp.x;
  let q_l = btper / (gam_l * gam_l);
  return Acc(k.gg + ctmp.y / gam_l, k.pp + 0.5 * P.ks * (P.qres * (1.0 + P.qmut) - q_l));
}


@compute @workgroup_size(256)
fn push(@builtin(global_invocation_id) id: vec3u) {
  let gid = id.x;
  if (gid >= P.n) { return; }
  let is = gid / P.npart;
  let t0 = T[gid];
  let x = t0.x;
  let px = t0.y;
  let y = t0.z;
  let py = t0.w;

  var ddx = x - P.ax;
  var ddy = y - P.ay;
  if (P.sin_t != 0.0) {
    let t = P.cos_t * ddx + P.sin_t * ddy;
    ddy = -P.sin_t * ddx + P.cos_t * ddy;
    ddx = t;
  }
  let awloc = 1.0 + 0.5 * (P.kx * ddx * ddx + P.ky * ddy * ddy);
  let px_g = px * P.p0_mc;
  let py_g = py * P.p0_mc;
  let btpar = 1.0 + px_g * px_g + py_g * py_g + P.aw * P.aw * awloc * awloc;

  var rp: RP;
  if (x > -P.gridmax && x < P.gridmax && y > -P.gridmax && y < P.gridmax) {
    var wx = (x + P.gridmax) / P.dgrid;
    var wy = (y + P.gridmax) / P.dgrid;
    let fx = floor(wx);
    let fy = floor(wy);
    wx = 1.0 + fx - wx;
    wy = 1.0 + fy - wy;
    let jx = i32(fx);
    let jy = i32(fy);
    if (jx >= 0 && jy >= 0 && jx + 1 < i32(P.ngrid) && jy + 1 < i32(P.ngrid)) {
      let pl = slice_planes(is);
      let cell = u32(jy) * P.ngrid + u32(jx);
      for (var m = 0u; m < P.nf; m++) {
        // Two live planes couple as conj(pol).E. One plane takes the field untouched.
        var c = gather_set(m * P.npol * P.ntot, pl, cell, wx, wy);
        if (P.npol == 2u) {
          let c1 = gather_set((m * 2u + 1u) * P.ntot, pl, cell, wx, wy);
          c = cmul(S.polc.xy, c) + cmul(S.polc.zw, c1);
        }
        let s = S.f[m].rtmp * awloc;
        rp[m] = vec2f(s * c.x, -s * c.y);
      }
    }
  }

  var g = G[gid];
  let d0 = phase_of(U[2u * gid]);
  var d = d0;

  // fel_runge_kutta's stage bookkeeping, as lucifer_metal.mm has it.
  var k2 = ode(g, d, btpar, &rp, is, Acc(0.0, 0.0));
  var stpz = 0.5 * P.dz;
  g += stpz * k2.gg;  d += stpz * k2.pp;
  var k3 = k2;
  k2 = ode(g, d, btpar, &rp, is, Acc(0.0, 0.0));
  g += stpz * (k2.gg - k3.gg);  d += stpz * (k2.pp - k3.pp);
  k3.gg /= 6.0;  k3.pp /= 6.0;
  k2.gg *= -0.5;  k2.pp *= -0.5;
  k2 = ode(g, d, btpar, &rp, is, k2);
  stpz = P.dz;
  g += stpz * k2.gg;  d += stpz * k2.pp;
  k3.gg -= k2.gg;  k3.pp -= k2.pp;
  k2.gg *= 2.0;  k2.pp *= 2.0;
  k2 = ode(g, d, btpar, &rp, is, k2);
  g += stpz * (k3.gg + k2.gg / 6.0);
  d += stpz * (k3.pp + k2.pp / 6.0);

  let dt = f2i64((d - d0) * TICKS_PER_RAD);
  let u = add64(add64(vec2u(U[2u * gid], U[2u * gid + 1u]), dt), vec2u(P.ncret_lo, P.ncret_hi));
  U[2u * gid] = u.x;
  U[2u * gid + 1u] = u.y;
  if (P.wake != 0u) { g += BASE[P.nf * P.nslice + is].x; }
  G[gid] = g;
}
)WGSL";

const char *kZero = R"WGSL(
@group(0) @binding(0) var<storage, read_write> S: array<vec4u>;

@compute @workgroup_size(256)
fn zero_src(@builtin(global_invocation_id) id: vec3u) {
  if (id.x < arrayLength(&S)) { S[id.x] = vec4u(0u); }
}
)WGSL";

const char *kDep = R"WGSL(
struct DepPar {
  gridmax: f32, dgrid: f32, kx: f32, ky: f32, ax: f32, ay: f32, cos_t: f32, sin_t: f32,
  gam0: f32, dscale: f32, gam_floor: f32,
  ngrid: u32, npart: u32, nslice: u32, first: u32, mutate: u32, nplane: u32, n: u32, nf: u32,
  n_per: u32,   // slices a plane
}
@group(0) @binding(0) var<storage, read_write> S: array<atomic<u32>>;
@group(0) @binding(1) var<storage, read> T: array<vec4f>;   // x, px, y, py
@group(0) @binding(2) var<storage, read> G: array<f32>;
@group(0) @binding(3) var<storage, read> U: array<u32>;
@group(0) @binding(4) var<storage, read> W: array<f32>;
@group(0) @binding(5) var<storage, read> BASE: array<vec2f>;
@group(0) @binding(6) var<uniform> P: DepPar;
@group(0) @binding(7) var<storage, read_write> FAULT: array<atomic<u32>>;
@group(0) @binding(8) var<uniform> SP: SetPar;

// One real addend into a 64-bit accumulator of two words. Every low addend is unsigned,
// so the carries are a property of the sum and the order threads arrive does not reach
// the answer (lucifer_metal.mm's acc_fixed).
fn acc_fixed(ci: u32, v: f32) {
  let u = f2i64(v * P.dscale);
  let prev = atomicAdd(&S[2u * ci], u.x);
  let add_hi = u.y + select(0u, 1u, prev + u.x < prev);
  if (add_hi != 0u) { atomicAdd(&S[2u * ci + 1u], add_hi); }
}

fn scatter4(idx: u32, wx: f32, wy: f32, cp: vec2f) {
  var w = wx * wy;
  var dcell = 2u * idx;
  acc_fixed(dcell, w * cp.x);
  acc_fixed(dcell + 1u, w * cp.y);
  w = (1.0 - wx) * wy;
  dcell = 2u * (idx + 1u);
  acc_fixed(dcell, w * cp.x);
  acc_fixed(dcell + 1u, w * cp.y);
  w = wx * (1.0 - wy);
  dcell = 2u * (idx + P.ngrid);
  acc_fixed(dcell, w * cp.x);
  acc_fixed(dcell + 1u, w * cp.y);
  w = (1.0 - wx) * (1.0 - wy);
  dcell = 2u * (idx + P.ngrid + 1u);
  acc_fixed(dcell, w * cp.x);
  acc_fixed(dcell + 1u, w * cp.y);
}


// The record planes a beam slice reads and the second's weight, fel_field_sample: with
// one plane a slice the plane at the slice alone, else the plane at or below it and the
// one above by the linear weight along tau. The ring offset applies to the window's
// planes, which the pad follows unrotated.
struct Planes { fs: u32, fs2: u32, w2: f32 }
fn slice_planes(is: u32) -> Planes {
  if (P.n_per == 1u) {
    let fs = (is + P.first) % P.nplane;
    return Planes(fs, fs, 0.0);
  }
  let jp = is / P.n_per;
  return Planes((jp + P.first) % P.nplane, (jp + 1u + P.first) % P.nplane,
                f32(is - jp * P.n_per) / f32(P.n_per));
}

// The check's failure hook: quantize to 256 ulps of the value.
fn coarsen256(x: f32) -> f32 {
  if (!(abs(x) > 0.0)) { return x; }
  let sp = ldexp(1.0, frexp(x).exp - 16);
  return round(x / sp) * sp;
}

@compute @workgroup_size(256)
fn deposit(@builtin(global_invocation_id) id: vec3u) {
  let gid = id.x;
  if (gid >= P.n) { return; }
  let is = gid / P.npart;
  let x = T[gid].x;
  let y = T[gid].z;
  if (!(x > -P.gridmax && x < P.gridmax && y > -P.gridmax && y < P.gridmax)) { return; }

  var wx = (x + P.gridmax) / P.dgrid;
  var wy = (y + P.gridmax) / P.dgrid;
  let fx = floor(wx);
  let fy = floor(wy);
  wx = 1.0 + fx - wx;
  wy = 1.0 + fy - wy;
  let jx = i32(fx);
  let jy = i32(fy);
  if (jx < 0 || jy < 0 || jx + 1 >= i32(P.ngrid) || jy + 1 >= i32(P.ngrid)) { return; }

  var ddx = x - P.ax;
  var ddy = y - P.ay;
  if (P.sin_t != 0.0) {
    let t = P.cos_t * ddx + P.sin_t * ddy;
    ddy = -P.sin_t * ddx + P.cos_t * ddy;
    ddx = t;
  }
  let gam = P.gam0 + G[gid];
  if (!(gam >= P.gam_floor)) {
    atomicOr(&FAULT[0], 1u);
    return;
  }

  let sq = sqrt(1.0 + P.kx * ddx * ddx + P.ky * ddy * ddy);
  var d = phase_of(U[2u * gid]);
  if (P.mutate != 0u) { d = coarsen256(d); }

  let pl = slice_planes(is);
  let nn = P.ngrid * P.ngrid;
  let cell = u32(jy) * P.ngrid + u32(jx);
  // Every member is written from the one particle at its own phase h*theta and scale,
  // into its own source plane.
  for (var m = 0u; m < P.nf; m++) {
    let ppart = sq * SP.f[m].scl * W[gid] / gam;
    let dm = SP.f[m].h * d;
    let b = BASE[m * P.nslice + is];
    let cp = cmul(vec2f(-b.y, b.x), vec2f(cos(dm), -sin(dm))) * ppart;
    let idx = (m * P.nplane + pl.fs) * nn + cell;
    if (P.n_per == 1u) {
      scatter4(idx, wx, wy, cp);
    } else {
      // A field coarser than the slices: the two planes about the slice take the linear
      // weights divided by the slices a plane, fel_spectral_deposit_coarse.
      let fac = 1.0 / f32(P.n_per);
      scatter4(idx, wx, wy, cp * ((1.0 - pl.w2) * fac));
      if (pl.w2 > 0.0) { scatter4((m * P.nplane + pl.fs2) * nn + cell, wx, wy, cp * (pl.w2 * fac)); }
    }
  }
}
)WGSL";

// The unaveraged mode's own kernels, lucifer_metal.mm's unavg_push, unavg_kick and
// unavg_spont. px and py of a particle hold the kinetic momenta ux and uy in this
// chart, and the phase accumulator the lag, as lucifer_device.h states.
const char *kUnavgPar = R"WGSL(
struct UnavgPar {
  h: f32, dsub: f32, ks: f32, ku: f32, aw: f32, cos_t: f32, sin_t: f32,
  ax: f32, ay: f32, kxb: f32, kyb: f32, kick_bx: f32, kick_by: f32,
  gam0: f32, beta0: f32, g0inv2: f32, me: f32,
  gridmax: f32, dgrid: f32, scl_u: f32, dscale: f32, u_bound: f32,
  ngrid: u32, npart: u32, nslice: u32, first: u32, helical: u32, mutate: u32, npol: u32,
  field_general: u32,
  pstride: u32,   // planes a polarization block spans
  n: u32,
  fq_base: u32,   // where this half push's four stage factors start in FQ
  cb_base: u32,   // where this substep's carrier rotators start in CB
}
)WGSL";

const char *kUPush = R"WGSL(
@group(0) @binding(0) var<storage, read_write> T: array<vec4f>;   // x, ux, y, uy
@group(0) @binding(1) var<storage, read_write> U: array<u32>;
@group(0) @binding(2) var<storage, read> G: array<f32>;
@group(0) @binding(3) var<storage, read> FQ: array<vec4f>;
@group(0) @binding(4) var<uniform> P: UnavgPar;

struct U5 { x: f32, y: f32, ux: f32, uy: f32, tau: f32 }

fn u5axpy(a: U5, s: f32, b: U5) -> U5 {
  return U5(a.x + s * b.x, a.y + s * b.y, a.ux + s * b.ux, a.uy + s * b.uy, a.tau + s * b.tau);
}

// fel_unavg_bfield_general, term for term: the offset, Bmad's kx with its ky, and the
// kick field, for an element that has any of the three.
fn ubfield_general(x: f32, y: f32, fq: vec4f) -> vec3f {
  var xl = x - P.ax;
  var yl = y - P.ay;
  if (P.sin_t != 0.0) {
    let t = P.cos_t * xl + P.sin_t * yl;
    yl = -P.sin_t * xl + P.cos_t * yl;
    xl = t;
  }
  let g = fq.x;
  let gp = fq.y;
  let c_u = fq.z;
  let s_u = fq.w;
  var bx: f32;
  var by: f32;
  var bz: f32;
  if (P.helical != 0u) {
    let a0 = P.aw;
    let fperp = 1.0 + (P.ku * P.ku / 4.0) * (xl * xl + yl * yl);
    bx = -a0 * (gp * s_u + g * P.ku * c_u) * fperp;
    by = a0 * (gp * c_u - g * P.ku * s_u) * fperp;
    bz = a0 * g * (P.ku * P.ku / 2.0) * (s_u * xl - c_u * yl);
  } else {
    let a0 = sqrt(2.0) * P.aw;
    let ds_fac = gp * c_u - g * P.ku * s_u;
    let ckx = cos(P.kxb * xl);
    let skx = sin(P.kxb * xl);
    let chy = cosh(P.kyb * yl);
    let shy = sinh(P.kyb * yl);
    bx = -a0 * ds_fac * (P.kxb / P.kyb) * skx * shy;
    by = a0 * ds_fac * ckx * chy;
    bz = -a0 * g * c_u * (P.ku * P.ku / P.kyb) * ckx * shy;
  }
  if (P.sin_t != 0.0) {
    let bt = P.cos_t * bx - P.sin_t * by;
    by = P.sin_t * bx + P.cos_t * by;
    bx = bt;
  }
  return vec3f(bx + P.kick_bx, by + P.kick_by, bz);
}

// fel_unavg_bfield, term for term, with the four s-dependent factors arriving in fq.
fn ubfield(x: f32, y: f32, fq: vec4f) -> vec3f {
  if (P.field_general != 0u) { return ubfield_general(x, y, fq); }
  var xl = x;
  var yl = y;
  if (P.sin_t != 0.0) {
    xl = P.cos_t * x + P.sin_t * y;
    yl = -P.sin_t * x + P.cos_t * y;
  }
  let g = fq.x;
  let gp = fq.y;
  let c_u = fq.z;
  let s_u = fq.w;
  var bx: f32;
  var by: f32;
  var bz: f32;
  if (P.helical != 0u) {
    let a0 = P.aw;
    let fperp = 1.0 + (P.ku * P.ku / 4.0) * (xl * xl + yl * yl);
    bx = -a0 * (gp * s_u + g * P.ku * c_u) * fperp;
    by = a0 * (gp * c_u - g * P.ku * s_u) * fperp;
    bz = a0 * g * (P.ku * P.ku / 2.0) * (s_u * xl - c_u * yl);
  } else {
    let a0 = sqrt(2.0) * P.aw;
    bx = 0.0;
    by = a0 * (gp * c_u - g * P.ku * s_u) * cosh(P.ku * yl);
    bz = -a0 * g * c_u * P.ku * sinh(P.ku * yl);
  }
  if (P.sin_t != 0.0) {
    let bt = P.cos_t * bx - P.sin_t * by;
    by = P.sin_t * bx + P.cos_t * by;
    bx = bt;
  }
  return vec3f(bx, by, bz);
}

// unavg_ode with fel_fp32_unavg_ode's reformulation of the lag's line: the identity
// 1/ra - 1/rb = (a - b)/(ra rb (ra + rb)) moves the cancellation of gamma/u_s against
// 1/beta0 into a difference of two small like quantities.
fn uode(y: U5, fq: vec4f, goff: f32) -> U5 {
  let gam = P.gam0 + goff;
  let b = ubfield(y.x, y.y, fq);
  let us = sqrt(gam * gam - 1.0 - y.ux * y.ux - y.uy * y.uy);
  let aa = (1.0 + y.ux * y.ux + y.uy * y.uy) / (gam * gam);
  let ra = us / gam;
  return U5(y.ux / us, y.uy / us, b.y - y.uy * b.z / us, -b.x + y.ux * b.z / us,
            (aa - P.g0inv2) / (ra * P.beta0 * (ra + P.beta0)));
}

@compute @workgroup_size(256)
fn unavg_push(@builtin(global_invocation_id) id: vec3u) {
  let gid = id.x;
  if (gid >= P.n) { return; }
  let t0 = T[gid];
  let y0 = U5(t0.x, t0.z, t0.y, t0.w, 0.0);
  let goff = G[gid];
  let h = P.h;

  // unavg_push_all's stage bookkeeping. gamma is untouched: B does no work.
  let k1 = uode(y0, FQ[P.fq_base], goff);
  let k2 = uode(u5axpy(y0, 0.5 * h, k1), FQ[P.fq_base + 1u], goff);
  let k3 = uode(u5axpy(y0, 0.5 * h, k2), FQ[P.fq_base + 2u], goff);
  let k4 = uode(u5axpy(y0, h, k3), FQ[P.fq_base + 3u], goff);

  let f = h / 6.0;
  T[gid] = vec4f(y0.x + f * (k1.x + 2.0 * k2.x + 2.0 * k3.x + k4.x),
                 y0.ux + f * (k1.ux + 2.0 * k2.ux + 2.0 * k3.ux + k4.ux),
                 y0.y + f * (k1.y + 2.0 * k2.y + 2.0 * k3.y + k4.y),
                 y0.uy + f * (k1.uy + 2.0 * k2.uy + 2.0 * k3.uy + k4.uy));

  // The lag's increment, rounded once into ticks and added exactly.
  let dtau = f * (k1.tau + 2.0 * k2.tau + 2.0 * k3.tau + k4.tau);
  let u = add64(vec2u(U[2u * gid], U[2u * gid + 1u]), f2i64((dtau * P.ks) * TICKS_PER_RAD));
  U[2u * gid] = u.x;
  U[2u * gid + 1u] = u.y;
}
)WGSL";

// The radiation kick and the source deposit at the substep midpoint, one kernel because
// the two are exact energy duals only while they share operands.
const char *kUKick = R"WGSL(
@group(0) @binding(0) var<storage, read_write> S: array<atomic<u32>>;
@group(0) @binding(1) var<storage, read_write> G: array<f32>;
@group(0) @binding(2) var<storage, read> T: array<vec4f>;   // x, ux, y, uy
@group(0) @binding(3) var<storage, read> W: array<f32>;
@group(0) @binding(4) var<storage, read> U: array<u32>;
@group(0) @binding(5) var<storage, read> E: array<vec2f>;
@group(0) @binding(6) var<storage, read> CB: array<vec2f>;
@group(0) @binding(7) var<uniform> P: UnavgPar;
@group(0) @binding(8) var<storage, read_write> FAULT: array<atomic<u32>>;

fn acc_fixed(ci: u32, v: f32) {
  let u = f2i64(v * P.dscale);
  let prev = atomicAdd(&S[2u * ci], u.x);
  let add_hi = u.y + select(0u, 1u, prev + u.x < prev);
  if (add_hi != 0u) { atomicAdd(&S[2u * ci + 1u], add_hi); }
}

fn coarsen256(x: f32) -> f32 {
  if (!(abs(x) > 0.0)) { return x; }
  let sp = ldexp(1.0, frexp(x).exp - 16);
  return round(x / sp) * sp;
}

// One cell's share of the deposit, into the plane's source and, with two planes live,
// into the second plane's a polarization block on.
fn put(idx: u32, w: f32, cdep: vec2f, cdep_y: vec2f, sy: u32) {
  acc_fixed(2u * idx, w * cdep.x);
  acc_fixed(2u * idx + 1u, w * cdep.y);
  if (P.npol == 2u) {
    acc_fixed(2u * (idx + sy), w * cdep_y.x);
    acc_fixed(2u * (idx + sy) + 1u, w * cdep_y.y);
  }
}

@compute @workgroup_size(256)
fn unavg_kick(@builtin(global_invocation_id) id: vec3u) {
  let gid = id.x;
  if (gid >= P.n) { return; }
  let is = gid / P.npart;
  let t0 = T[gid];
  let x = t0.x;
  let y = t0.z;

  // Off the grid is dark and deposits nothing, fel_unavg_step's on_grid branch.
  if (!(x > -P.gridmax && x < P.gridmax && y > -P.gridmax && y < P.gridmax)) { return; }
  var wx = (x + P.gridmax) / P.dgrid;
  var wy = (y + P.gridmax) / P.dgrid;
  let fx = floor(wx);
  let fy = floor(wy);
  wx = 1.0 + fx - wx;
  wy = 1.0 + fy - wy;
  let jx = i32(fx);
  let jy = i32(fy);
  if (jx < 0 || jy < 0 || jx + 1 >= i32(P.ngrid) || jy + 1 >= i32(P.ngrid)) { return; }

  let gam = P.gam0 + G[gid];
  let ux = t0.y;
  let uy = t0.w;
  let us = sqrt(gam * gam - 1.0 - ux * ux - uy * uy);

  // The current the deposit carries and the kick works against: the mode's scalar fold
  // with one live plane, the pair of real kinetic momenta with two.
  var jhat = vec2f(ux, 0.0);
  if (P.helical != 0u) { jhat = vec2f(ux, -uy) * (1.0 / sqrt(2.0)); }
  if (P.npol == 2u) { jhat = vec2f(ux, uy); }

  // A contribution carries |j|/u_s, and the host's scale assumes that ratio stays under
  // u_bound. One that does not is neither converted nor accumulated, and the fault stops
  // the run at the next readback. Written so that a value that is not a number fails it.
  let ub = P.u_bound * us;
  if (!(jhat.x * jhat.x + jhat.y * jhat.y <= ub * ub)) {
    atomicOr(&FAULT[0], 1u);
    return;
  }

  let fs = (is + P.first) % P.nslice;
  let nn = P.ngrid * P.ngrid;
  let cell = u32(jy) * P.ngrid + u32(jx);
  let b = fs * nn + cell;
  let w00 = wx * wy;
  let w10 = (1.0 - wx) * wy;
  let w01 = wx * (1.0 - wy);
  let w11 = (1.0 - wx) * (1.0 - wy);
  let ehat = E[b] * w00 + E[b + 1u] * w10 + E[b + P.ngrid] * w01 + E[b + P.ngrid + 1u] * w11;

  // The second plane sits one polarization block further on and is gathered with the
  // same four weights.
  let sy = P.pstride * nn;
  var ehat_y = vec2f(0.0);
  if (P.npol == 2u) {
    let b2 = b + sy;
    ehat_y = E[b2] * w00 + E[b2 + 1u] * w10 + E[b2 + P.ngrid] * w01 + E[b2 + P.ngrid + 1u] * w11;
  }

  // The carrier e^{i(psi_mid - ks tau)}: the host's FP64 base rotator times the lag's own
  // small angle.
  var d = phase_of(U[2u * gid]);
  if (P.mutate != 0u) { d = coarsen256(d); }
  let cph = cmul(CB[P.cb_base + is], vec2f(cos(d), -sin(d)));

  // W = -i Ehat e^{i Psi};  dgamma = -dsub Re[W conj(j)] / (u_s m_e). With two planes the
  // work is the sum over components.
  var esum = ehat;
  var jw = jhat;
  if (P.npol == 2u) {
    esum = ehat * ux + ehat_y * uy;
    jw = vec2f(1.0, 0.0);
  }
  let t = cmul(esum, cph);
  let wph = vec2f(t.y, -t.x);
  let dgam = -P.dsub * (wph.x * jw.x + wph.y * jw.y) / (us * P.me);
  G[gid] = G[gid] + dgam;

  // src += i e^{-i Psi} j scl_u w / u_s, each real momentum into its own source plane
  // when two are live.
  let cj = cmul(vec2f(cph.x, -cph.y), jw);
  var cdep = vec2f(-cj.y, cj.x) * (P.scl_u * W[gid] / us);
  let cdep_y = cdep * uy;
  if (P.npol == 2u) { cdep = cdep * ux; }

  put(b, w00, cdep, cdep_y, sy);
  put(b + 1u, w10, cdep, cdep_y, sy);
  put(b + P.ngrid, w01, cdep, cdep_y, sy);
  put(b + P.ngrid + 1u, w11, cdep, cdep_y, sy);
}
)WGSL";

// The ledger's spontaneous term, 4 sum|src|^2 over one plane's source grid. One
// workgroup owns one chunk of one plane and one accumulator slot, reduces its chunk in
// workgroup memory over a fixed pairing and adds the sum into its own slot, a
// compensated pair, so the arithmetic runs in one order (lucifer_metal.mm's unavg_spont).
const char *kUSpont = R"WGSL(
struct SpontPar { nn: u32, groups: u32, sinv: f32, fac: f32 }
@group(0) @binding(0) var<storage, read> SI: array<u32>;
@group(0) @binding(1) var<storage, read_write> ACC: array<vec2f>;
@group(0) @binding(2) var<uniform> P: SpontPar;

var<workgroup> sh: array<f32, 256>;

@compute @workgroup_size(256)
fn unavg_spont(@builtin(workgroup_id) tg: vec3u, @builtin(local_invocation_index) t: u32) {
  let base = tg.y * P.nn;
  var acc = 0.0;
  for (var i = tg.x * 256u + t; i < P.nn; i += P.groups * 256u) {
    let b = 4u * (base + i);
    let v = vec2f(i64f(vec2u(SI[b], SI[b + 1u])), i64f(vec2u(SI[b + 2u], SI[b + 3u]))) * P.sinv;
    acc += v.x * v.x + v.y * v.y;
  }
  sh[t] = acc;
  workgroupBarrier();
  for (var s = 128u; s > 0u; s >>= 1u) {
    if (t < s) { sh[t] += sh[t + s]; }
    workgroupBarrier();
  }
  if (t != 0u) { return; }
  let slot = tg.y * P.groups + tg.x;
  var k = ACC[slot];
  let yv = sh[0] * P.fac - k.y;
  let tt = k.x + yv;
  k.y = (tt - k.x) - yv;
  k.x = tt;
  ACC[slot] = k;
}
)WGSL";

// The field's energy for the unaveraged ledger under the spectral propagator: sum|E|^2
// over one chunk of one plane, reduced as unavg_spont reduces the source and written to
// the chunk's own slot of the set the uniform names.
const char *kFieldEnergy = R"WGSL(
struct EnergyPar { nn: u32, groups: u32, base: u32, pad: u32 }
@group(0) @binding(0) var<storage, read> F: array<vec2f>;
@group(0) @binding(1) var<storage, read_write> ACC: array<f32>;
@group(0) @binding(2) var<uniform> P: EnergyPar;

var<workgroup> sh: array<f32, 256>;

@compute @workgroup_size(256)
fn field_energy(@builtin(workgroup_id) tg: vec3u, @builtin(local_invocation_index) t: u32) {
  let base = tg.y * P.nn;
  var acc = 0.0;
  for (var i = tg.x * 256u + t; i < P.nn; i += P.groups * 256u) {
    let v = F[base + i];
    acc += v.x * v.x + v.y * v.y;
  }
  sh[t] = acc;
  workgroupBarrier();
  for (var s = 128u; s > 0u; s >>= 1u) {
    if (t < s) { sh[t] += sh[t + s]; }
    workgroupBarrier();
  }
  if (t == 0u) { ACC[P.base + tg.y * P.groups + tg.x] = sh[0]; }
}
)WGSL";

// The spectral propagator's pass along tau, lucifer_metal.mm's tau_pass: on every line
// (ix, iy) of one (member, polarization) block the window's planes in ring order and the
// pad's are transformed along tau, multiplied by the kernel factors or by the slip's
// ramp, with the plane at the pad's first slot read into the bank at a crossing,
// transformed back and scaled, and after a slip attenuated by the sponge. The stages of
// the mixed-radix transform are planned at init and written by tauStages below, since
// WGSL has no templates: one function a stage, its radix and sizes as constants.
const char *kTau = R"WGSL(
struct TauPar {
  s_a: f32, s_b: f32, inv_n: f32, pad: f32,
  n: u32, nplane: u32, npad: u32, nfree: u32, nsponge: u32, first: u32, ntot: u32, npol: u32,
  transverse: u32, n_cross: u32, slot: u32, sponge: u32,
}
@group(0) @binding(0) var<storage, read_write> F: array<vec2f>;
@group(0) @binding(1) var<storage, read> W: array<vec2f>;
@group(0) @binding(2) var<storage, read> AX: array<vec2f>;
@group(0) @binding(3) var<storage, read_write> BANK: array<vec2f>;
@group(0) @binding(4) var<storage, read> SPONGE: array<f32>;
@group(0) @binding(5) var<uniform> P: TauPar;

var<workgroup> X: array<vec2f, TAU_MEM>;
var<workgroup> red: array<vec2f, 256>;

// The ramp exp(-i kappa_m delta) with kappa_m delta = 2 pi m' s / n, m' the signed mode
// index and s the shift in planes.
fn tau_ramp(t: u32, s: f32) {
  let f = -2.0 * 3.14159265358979323846 * s / f32(TAU_N);
  for (var i = t; i < TAU_N * TAU_B; i += 256u) {
    let m = i / TAU_B;
    var mp = i32(m);
    if (2u * m > TAU_N - 1u) { mp = i32(m) - i32(TAU_N); }
    let a = f * f32(mp);
    // The rotator is brought back to unit length by one Newton step. WGSL promises no
    // precise cosine and sine, and a pair a few ulp off the circle scales every mode of
    // every slip pass the same way, which the bank's ledger sees as energy.
    let r = vec2f(cos(a), sin(a));
    X[i] = cmul(X[i], r * (1.5 - 0.5 * dot(r, r)));
  }
}

TAU_STAGE_FUNCTIONS

@compute @workgroup_size(256)
fn tau_pass(@builtin(workgroup_id) tg: vec3u, @builtin(local_invocation_index) t: u32) {
  let nn = NG * NG;
  let block = tg.y;
  let member = block / P.npol;
  let cell0 = tg.x * TAU_B;
  let pbase = block * P.ntot;
  let total = TAU_N * TAU_B;

  for (var i = t; i < total; i += 256u) {
    let j = i / TAU_B;
    let l = i - j * TAU_B;
    var src = j;
    if (j < P.nplane) { src = (j + P.first) % P.nplane; }
    X[i] = F[(pbase + src) * nn + cell0 + l];
  }
  workgroupBarrier();
  tau_stages(t);

  // The spectrum, mode m of line l at X[m B + l]. The kernel factors are one table read
  // twice, since the grid is square.
  if (P.transverse != 0u) {
    let ax = member * NG * TAU_N;
    for (var i = t; i < total; i += 256u) {
      let m = i / TAU_B;
      let c = cell0 + (i - m * TAU_B);
      X[i] = cmul(X[i], cmul(AX[ax + (c % NG) * TAU_N + m], AX[ax + (c / NG) * TAU_N + m]));
    }
  }
  if (P.s_a != 0.0) { tau_ramp(t, P.s_a); }
  if (P.n_cross != 0u) {
    // The plane at the pad's first slot, window index nplane, read from the unnormalized
    // spectrum: sum_m X_m e^{+2 pi i m nplane / n} / n. The threads split each line's n
    // terms into 256 / B partial sums, reduced through red.
    workgroupBarrier();
    let parts = 256u / TAU_B;
    let l = t % TAU_B;
    let pt = t / TAU_B;
    let dw = (parts * P.nplane) % TAU_N;
    var iw = (pt * P.nplane) % TAU_N;
    var acc = vec2f(0.0);
    for (var m = pt; m < TAU_N; m += parts) {
      var wi = 0u;
      if (iw != 0u) { wi = TAU_N - iw; }
      acc += cmul(X[m * TAU_B + l], W[wi]);
      iw += dw;
      if (iw >= TAU_N) { iw -= TAU_N; }
    }
    red[t] = acc;
    workgroupBarrier();
    if (t < TAU_B) {
      var sum = vec2f(0.0);
      for (var q = 0u; q < parts; q++) { sum += red[q * TAU_B + t]; }
      BANK[(block * BANK_SLOTS + P.slot) * nn + cell0 + t] = sum * P.inv_n;
    }
    if (P.s_b != 0.0) { tau_ramp(t, P.s_b); }
  }

  // The inverse transform as the forward one on the conjugate spectrum.
  workgroupBarrier();
  for (var i = t; i < total; i += 256u) { X[i] = vec2f(X[i].x, -X[i].y); }
  workgroupBarrier();
  tau_stages(t);

  // Back in window order, conjugated and scaled by 1/n, and the sponge's weight on the
  // pad's last slots after a slip pass.
  for (var i = t; i < total; i += 256u) {
    let j = i / TAU_B;
    let l = i - j * TAU_B;
    var dst = j;
    if (j < P.nplane) { dst = (j + P.first) % P.nplane; }
    var v = vec2f(X[i].x, -X[i].y) * P.inv_n;
    if (P.sponge != 0u && j >= P.nplane + P.nfree) { v = v * SPONGE[j - P.nplane - P.nfree]; }
    F[(pbase + dst) * nn + cell0 + l] = v;
  }
}
)WGSL";

// The transform, lucifer_metal.mm's four-step Cooley-Tukey N = REGS x LANES with the
// shapes written in as constants. The register arrays are 32 long for every shape, since
// a WGSL function takes a pointer to one array type.
const char *kFft = R"WGSL(
alias A32 = array<vec2f, 32>;

// ppm is the planes of D a member has, npol times ntot for the field and nplane for the
// source, which is per member, ntot the planes of one polarization with the pad's after
// the window's nplane, and pol the polarization pair the field add writes.
struct FftPar { sgn: f32, scale: f32, sinv: f32, pad: f32, ppm: u32, npol: u32, nplane: u32, ntot: u32, pol: vec4f }

@group(0) @binding(0) var<storage, read_write> D: array<vec2f>;
@group(0) @binding(1) var<storage, read> W: array<vec2f>;
@group(0) @binding(2) var<uniform> FP: FftPar;
@group(0) @binding(3) var<storage, read> SI: array<u32>;
@group(0) @binding(4) var<storage, read> K: array<vec2f>;
@group(0) @binding(5) var<storage, read> SRC: array<vec2f>;

var<workgroup> sh: array<vec2f, SH_N>;

fn tw(i: u32, s: f32) -> vec2f {
  let w = W[i & (NG - 1u)];
  return vec2f(w.x, w.y * s);
}

fn dec_fixed(ie: u32) -> vec2f {
  let b = 4u * ie;
  return vec2f(i64f(vec2u(SI[b], SI[b + 1u])) * FP.sinv, i64f(vec2u(SI[b + 2u], SI[b + 3u])) * FP.sinv);
}

fn dft4(a: ptr<function, A32>, o: u32, s: f32) {
  let a0 = (*a)[o];
  let a1 = (*a)[o + 1u];
  let a2 = (*a)[o + 2u];
  let a3 = (*a)[o + 3u];
  let t0 = a0 + a2;
  let t1 = a0 - a2;
  let t2 = a1 + a3;
  let d = a1 - a3;
  let t3 = vec2f(s * d.y, -s * d.x);
  (*a)[o] = t0 + t2;
  (*a)[o + 1u] = t1 + t3;
  (*a)[o + 2u] = t0 - t2;
  (*a)[o + 3u] = t1 - t3;
}
fn dft8(a: ptr<function, A32>, o: u32, s: f32) {
  for (var n2 = 0u; n2 < 4u; n2++) {
    let u = (*a)[o + n2];
    let v = (*a)[o + 4u + n2];
    (*a)[o + n2] = u + v;
    (*a)[o + 4u + n2] = cmul(u - v, tw((NG / 8u) * n2, s));
  }
  dft4(a, o, s);
  dft4(a, o + 4u, s);
}
fn dft8n(a: ptr<function, A32>, o: u32, s: f32) {
  dft8(a, o, s);
  var t: array<vec2f, 8>;
  for (var j = 0u; j < 8u; j++) { t[j] = (*a)[o + j]; }
  for (var j = 0u; j < 8u; j++) { (*a)[o + (j >> 2u) + 2u * (j & 3u)] = t[j]; }
}
fn dft16(a: ptr<function, A32>, o: u32, s: f32) {
  var t: A32;
  for (var n2 = 0u; n2 < 4u; n2++) {
    for (var j = 0u; j < 4u; j++) { t[j] = (*a)[o + 4u * j + n2]; }
    dft4(&t, 0u, s);
    for (var k1 = 0u; k1 < 4u; k1++) {
      (*a)[o + 4u * k1 + n2] = cmul(t[k1], tw((NG / 16u) * n2 * k1, s));
    }
  }
  for (var k1 = 0u; k1 < 4u; k1++) { dft4(a, o + 4u * k1, s); }
}
fn dft32(a: ptr<function, A32>, o: u32, s: f32) {
  var t: A32;
  for (var n2 = 0u; n2 < 8u; n2++) {
    for (var j = 0u; j < 4u; j++) { t[j] = (*a)[o + 8u * j + n2]; }
    dft4(&t, 0u, s);
    for (var k1 = 0u; k1 < 4u; k1++) {
      (*a)[o + 8u * k1 + n2] = cmul(t[k1], tw((NG / 32u) * n2 * k1, s));
    }
  }
  for (var k1 = 0u; k1 < 4u; k1++) { dft8n(a, o + 8u * k1, s); }
}

fn perm8(j: u32) -> u32 { return (j >> 2u) + 2u * (j & 3u); }
fn perm16(j: u32) -> u32 { return (j >> 2u) + 4u * (j & 3u); }
fn perm32(j: u32) -> u32 { return (j >> 3u) + 4u * (j & 7u); }

fn fftN(a: ptr<function, A32>, sb: u32, lane: u32, sgn: f32) {
  DFT_REGS(a, 0u, sgn);
  for (var j = 0u; j < REGS; j++) {
    let k1 = PERM_REGS(j);
    sh[sb + k1 * LANES + (lane ^ (k1 & (LANES - 1u)))] = cmul((*a)[j], tw(lane * k1, sgn));
  }
  workgroupBarrier();
  for (var cc = 0u; cc < CHUNK; cc++) {
    for (var n2 = 0u; n2 < LANES; n2++) {
      (*a)[cc * LANES + n2] = sh[sb + (lane + cc * LANES) * LANES + (n2 ^ lane)];
    }
  }
  workgroupBarrier();
  for (var cc = 0u; cc < CHUNK; cc++) { DFT_LANES(a, cc * LANES, sgn); }
}
fn outk(lane: u32, cc: u32, j: u32) -> u32 { return (lane + cc * LANES) + REGS * PERM_LANES(j); }

@compute @workgroup_size(ROW_T)
fn fft_rows(@builtin(workgroup_id) tg: vec3u, @builtin(local_invocation_index) t: u32) {
  let lane = t % LANES;
  let r = t / LANES;
  let p = tg.y * NG * NG + (tg.x * RF_ROWS + r) * NG;
  var a: A32;
  for (var n1 = 0u; n1 < REGS; n1++) { a[n1] = D[p + LANES * n1 + lane]; }
  fftN(&a, r * NG, lane, FP.sgn);
  for (var cc = 0u; cc < CHUNK; cc++) {
    for (var j = 0u; j < LANES; j++) { D[p + outk(lane, cc, j)] = a[cc * LANES + j]; }
  }
}
// The unaveraged solve's first pass: the record with the substep's source landed on it,
// E + 2 src, each plane taking its own source plane at its own index.
@compute @workgroup_size(ROW_T)
fn fft_rows_add_fix(@builtin(workgroup_id) tg: vec3u, @builtin(local_invocation_index) t: u32) {
  let lane = t % LANES;
  let r = t / LANES;
  let p = tg.y * NG * NG + (tg.x * RF_ROWS + r) * NG;
  var a: A32;
  for (var n1 = 0u; n1 < REGS; n1++) {
    let q = p + LANES * n1 + lane;
    a[n1] = D[q] + 2.0 * dec_fixed(q);
  }
  fftN(&a, r * NG, lane, FP.sgn);
  for (var cc = 0u; cc < CHUNK; cc++) {
    for (var j = 0u; j < LANES; j++) { D[p + outk(lane, cc, j)] = a[cc * LANES + j]; }
  }
}
// The filter's first pass over the source: it reads the accumulator, converts and
// transforms.
@compute @workgroup_size(ROW_T)
fn fft_rows_fix(@builtin(workgroup_id) tg: vec3u, @builtin(local_invocation_index) t: u32) {
  let lane = t % LANES;
  let r = t / LANES;
  let p = tg.y * NG * NG + (tg.x * RF_ROWS + r) * NG;
  var a: A32;
  for (var n1 = 0u; n1 < REGS; n1++) { a[n1] = dec_fixed(p + LANES * n1 + lane); }
  fftN(&a, r * NG, lane, FP.sgn);
  for (var cc = 0u; cc < CHUNK; cc++) {
    for (var j = 0u; j < LANES; j++) { D[p + outk(lane, cc, j)] = a[cc * LANES + j]; }
  }
}
// The inverse rows pass with the multiply by the propagator, or by the filter's sigmoid,
// its member's plane of K for every plane of D.
@compute @workgroup_size(ROW_T)
fn fft_rows_mul(@builtin(workgroup_id) tg: vec3u, @builtin(local_invocation_index) t: u32) {
  let lane = t % LANES;
  let r = t / LANES;
  let row = (tg.x * RF_ROWS + r) * NG;
  let p = tg.y * NG * NG + row;
  let k = (tg.y / FP.ppm) * NG * NG + row;
  var a: A32;
  for (var n1 = 0u; n1 < REGS; n1++) {
    a[n1] = cmul(D[p + LANES * n1 + lane], K[k + LANES * n1 + lane]);
  }
  fftN(&a, r * NG, lane, FP.sgn);
  for (var cc = 0u; cc < CHUNK; cc++) {
    for (var j = 0u; j < LANES; j++) { D[p + outk(lane, cc, j)] = a[cc * LANES + j]; }
  }
}
@compute @workgroup_size(COL_T)
fn fft_cols(@builtin(workgroup_id) tg: vec3u, @builtin(local_invocation_index) t: u32) {
  let c = t % CC_COLS;
  let lane = t / CC_COLS;
  let b = tg.y * NG * NG + tg.x * CC_COLS + c;
  var a: A32;
  for (var n1 = 0u; n1 < REGS; n1++) { a[n1] = D[b + (LANES * n1 + lane) * NG]; }
  fftN(&a, c * NG, lane, FP.sgn);
  for (var cc = 0u; cc < CHUNK; cc++) {
    for (var j = 0u; j < LANES; j++) { D[b + outk(lane, cc, j) * NG] = a[cc * LANES + j] * FP.scale; }
  }
}
// The source of a field plane: its member's source plane at its slice, times the
// plane's polarization factor when two planes are live.
fn src_offset(plane: u32) -> u32 {
  let m = plane / FP.ppm;
  let is = (plane % FP.ppm) % FP.ntot;
  return (m * FP.nplane + is) * NG * NG;
}
// A pad plane of the spectral propagator takes no source.
fn has_src(plane: u32) -> bool { return (plane % FP.ppm) % FP.ntot < FP.nplane; }
fn src_pol(plane: u32, v: vec2f) -> vec2f {
  if (FP.npol != 2u) { return v; }
  if ((plane % FP.ppm) / FP.ntot == 0u) { return cmul(FP.pol.xy, v); }
  return cmul(FP.pol.zw, v);
}

// The solve's last pass with the filtered source: field = transform / N^2 + 2 pol src.
@compute @workgroup_size(COL_T)
fn fft_cols_add(@builtin(workgroup_id) tg: vec3u, @builtin(local_invocation_index) t: u32) {
  let c = t % CC_COLS;
  let lane = t / CC_COLS;
  let col = tg.x * CC_COLS + c;
  let b = tg.y * NG * NG + col;
  let sb = src_offset(tg.y) + col;
  let live = has_src(tg.y);
  var a: A32;
  for (var n1 = 0u; n1 < REGS; n1++) { a[n1] = D[b + (LANES * n1 + lane) * NG]; }
  fftN(&a, c * NG, lane, FP.sgn);
  for (var cc = 0u; cc < CHUNK; cc++) {
    for (var j = 0u; j < LANES; j++) {
      let q = outk(lane, cc, j) * NG;
      var v = a[cc * LANES + j] * FP.scale;
      if (live) { v += 2.0 * src_pol(tg.y, SRC[sb + q]); }
      D[b + q] = v;
    }
  }
}
// The same pass with no filter: nothing transformed the source, so it is converted here.
@compute @workgroup_size(COL_T)
fn fft_cols_add_fix(@builtin(workgroup_id) tg: vec3u, @builtin(local_invocation_index) t: u32) {
  let c = t % CC_COLS;
  let lane = t / CC_COLS;
  let col = tg.x * CC_COLS + c;
  let b = tg.y * NG * NG + col;
  let sb = src_offset(tg.y) + col;
  let live = has_src(tg.y);
  var a: A32;
  for (var n1 = 0u; n1 < REGS; n1++) { a[n1] = D[b + (LANES * n1 + lane) * NG]; }
  fftN(&a, c * NG, lane, FP.sgn);
  for (var cc = 0u; cc < CHUNK; cc++) {
    for (var j = 0u; j < LANES; j++) {
      let q = outk(lane, cc, j) * NG;
      var v = a[cc * LANES + j] * FP.scale;
      if (live) { v += 2.0 * src_pol(tg.y, dec_fixed(sb + q)); }
      D[b + q] = v;
    }
  }
}
)WGSL";

const char *kWrap = R"WGSL(
struct WrapPar { lo: u32, hi: u32, n: u32, pad: u32 }
@group(0) @binding(0) var<storage, read_write> U: array<u32>;
@group(0) @binding(1) var<uniform> P: WrapPar;
@group(0) @binding(2) var<storage, read_write> PH: array<f32>;

@compute @workgroup_size(256)
fn wrap_shift(@builtin(global_invocation_id) id: vec3u) {
  if (id.x >= P.n) { return; }
  let u = add64(vec2u(U[2u * id.x], U[2u * id.x + 1u]), vec2u(P.lo, P.hi));
  U[2u * id.x] = u.x;
  U[2u * id.x + 1u] = u.y;
}
@compute @workgroup_size(256)
fn wrap_phase(@builtin(global_invocation_id) id: vec3u) {
  if (id.x >= P.n) { return; }
  PH[id.x] = phase_of(U[2u * id.x]);
}
)WGSL";

// Host mirrors of the uniform structs above, 32-bit scalars in the same order.

struct TrkPar {
    float delz, inv_e0, k1x, k1y, kz, cos_t, sin_t, ax, ay;
    uint32_t n, helical, leading;
};
struct PushPar {
    float dz, ks, qres, gam0, p0_mc, kx, ky, ax, ay, cos_t, sin_t, gridmax, dgrid, aw, qmut;
    uint32_t ngrid, npart, nslice, first, nplane, n, ncret_lo, ncret_hi, nf, npol, wake, n_per, ntot;
};
struct DepPar {
    float gridmax, dgrid, kx, ky, ax, ay, cos_t, sin_t, gam0, dscale, gam_floor;
    uint32_t ngrid, npart, nslice, first, mutate, nplane, n, nf, n_per;
};
struct SetPar {
    float f[LUC_DEV_MAX_FIELD][4];   // h, rtmp, scl, pad
    float polc[4], pol[4];
};
struct FftPar {
    float sgn, scale, sinv, pad;
    uint32_t ppm, npol, nplane, ntot;
    float pol[4];
};
struct WrapPar { uint32_t lo, hi, n, pad; };
struct UnavgPar {
    float h, dsub, ks, ku, aw, cos_t, sin_t, ax, ay, kxb, kyb, kick_bx, kick_by;
    float gam0, beta0, g0inv2, me, gridmax, dgrid, scl_u, dscale, u_bound;
    uint32_t ngrid, npart, nslice, first, helical, mutate, npol, field_general, pstride, n, fq_base, cb_base;
};
struct SpontPar { uint32_t nn, groups; float sinv, fac; };
struct EnergyPar { uint32_t nn, groups, base, pad; };
struct TauPar {
    float s_a, s_b, inv_n, pad;
    uint32_t n, nplane, npad, nfree, nsponge, first, ntot, npol, transverse, n_cross, slot, sponge;
};

// The spontaneous reduction's shape, mirroring the 256 threads of unavg_spont. One
// workgroup owns one accumulator slot, so the count is part of the layout.
const int kSpontGroups = 64;
const int kMaxSub = 4096;

// ---------------- the device ----------------

WGPUStringView sv (const char *s) { return WGPUStringView{s, WGPU_STRLEN}; }
std::string str (WGPUStringView s)
{
    if (s.data == nullptr) return "";
    return (s.length == WGPU_STRLEN) ? std::string(s.data) : std::string(s.data, s.length);
}

void put_str (char *dst, int len, const std::string &src)
{
    if (dst == nullptr || len < 1) return;
    snprintf(dst, (size_t) len, "%s", src.c_str());
}

double now ()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The instance, the adapter and the device, made once and kept: luc_dev_available asks
// before any run shape is known.
struct Gpu {
    WGPUInstance instance {nullptr};
    WGPUAdapter adapter {nullptr};
    WGPUDevice device {nullptr};
    WGPUQueue queue {nullptr};
    WGPULimits limits = WGPU_LIMITS_INIT;
    std::string name, reason, error;
    bool tried {false};
    // The browser delivers completions late, from a timer, and waits are kicked (wait).
    bool late {false};

    // Wait for a future. Firefox delivers a completion, of submitted work or of a buffer's
    // map, from a timer of 100 ms (Mozilla bug 1870699), so a wait there costs 100 ms
    // whatever the work, and this backend waits at least once a step. A submit makes it
    // poll at once. So where the probe in open() found completions late, the wait is a
    // millisecond at a time with an empty command buffer submitted before each, which
    // brings it to a millisecond or two. Elsewhere the wait is the plain one, and nothing
    // is submitted that the run did not ask for.
    bool wait (WGPUFuture f)
    {
        WGPUFutureWaitInfo info {f, 0};
        if (!late) return wgpuInstanceWaitAny(instance, 1, &info, UINT64_MAX) == WGPUWaitStatus_Success;
        for (;;) {
            WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device, nullptr);
            WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, nullptr);
            wgpuQueueSubmit(queue, 1, &cb);
            wgpuCommandBufferRelease(cb);
            wgpuCommandEncoderRelease(enc);
            const WGPUWaitStatus status = wgpuInstanceWaitAny(instance, 1, &info, 1000000);
            if (status == WGPUWaitStatus_Success) return true;
            if (status != WGPUWaitStatus_TimedOut) return false;
        }
    }

    void waitIdle ()
    {
        WGPUQueueWorkDoneCallbackInfo cb = {};
        cb.mode = WGPUCallbackMode_WaitAnyOnly;
        cb.callback = [](WGPUQueueWorkDoneStatus, WGPUStringView, void *, void *) {};
        wait(wgpuQueueOnSubmittedWorkDone(queue, cb));
    }

    bool open ()
    {
        if (tried) return device != nullptr;
        tried = true;

        static const WGPUInstanceFeatureName features[] = {WGPUInstanceFeatureName_TimedWaitAny};
        WGPUInstanceDescriptor idesc = WGPU_INSTANCE_DESCRIPTOR_INIT;
        idesc.requiredFeatureCount = 1;
        idesc.requiredFeatures = features;
        instance = wgpuCreateInstance(&idesc);
        if (instance == nullptr) { reason = "no WebGPU instance"; return false; }

        WGPURequestAdapterOptions opt = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
        opt.powerPreference = WGPUPowerPreference_HighPerformance;
        WGPURequestAdapterCallbackInfo acb = {};
        acb.mode = WGPUCallbackMode_WaitAnyOnly;
        acb.callback = [](WGPURequestAdapterStatus status, WGPUAdapter a, WGPUStringView msg, void *self, void *) {
            Gpu *g = (Gpu *) self;
            if (status == WGPURequestAdapterStatus_Success) g->adapter = a;
            else g->reason = "no WebGPU adapter: " + str(msg);
        };
        acb.userdata1 = this;
        if (!wait(wgpuInstanceRequestAdapter(instance, &opt, acb)) || adapter == nullptr) {
            if (reason.empty()) reason = "no WebGPU adapter";
            return false;
        }

        WGPUAdapterInfo info = {};
        if (wgpuAdapterGetInfo(adapter, &info) == WGPUStatus_Success) {
            name = str(info.device);
            if (name.empty()) name = str(info.description);
            if (name.empty()) name = str(info.vendor) + " " + str(info.architecture);
            wgpuAdapterInfoFreeMembers(info);
        }

        // The limits the kernels lean on are raised to what the adapter offers: the
        // transform's exchange lives in workgroup storage, and the record is one buffer.
        WGPULimits have = WGPU_LIMITS_INIT;
        wgpuAdapterGetLimits(adapter, &have);
        WGPULimits want = WGPU_LIMITS_INIT;
        want.maxComputeWorkgroupStorageSize = have.maxComputeWorkgroupStorageSize;
        want.maxComputeInvocationsPerWorkgroup = have.maxComputeInvocationsPerWorkgroup;
        want.maxStorageBufferBindingSize = have.maxStorageBufferBindingSize;
        want.maxBufferSize = have.maxBufferSize;
        want.maxStorageBuffersPerShaderStage = have.maxStorageBuffersPerShaderStage;
        limits = want;

        WGPUDeviceDescriptor ddesc = WGPU_DEVICE_DESCRIPTOR_INIT;
        ddesc.requiredLimits = &want;
        ddesc.uncapturedErrorCallbackInfo.callback =
            [](WGPUDevice const *, WGPUErrorType, WGPUStringView msg, void *self, void *) {
                Gpu *g = (Gpu *) self;
                if (g->error.empty()) g->error = str(msg);
            };
        ddesc.uncapturedErrorCallbackInfo.userdata1 = this;
        WGPURequestDeviceCallbackInfo dcb = {};
        dcb.mode = WGPUCallbackMode_WaitAnyOnly;
        dcb.callback = [](WGPURequestDeviceStatus status, WGPUDevice d, WGPUStringView msg, void *self, void *) {
            Gpu *g = (Gpu *) self;
            if (status == WGPURequestDeviceStatus_Success) g->device = d;
            else g->reason = "no WebGPU device: " + str(msg);
        };
        dcb.userdata1 = this;
        if (!wait(wgpuAdapterRequestDevice(adapter, &ddesc, dcb)) || device == nullptr) {
            if (reason.empty()) reason = "no WebGPU device";
            return false;
        }
        queue = wgpuDeviceGetQueue(device);

        // The probe: the second of two waits with nothing submitted. A timer's first tick
        // can come at once and its second comes a whole period later, so the second is
        // the one that tells. It is judged by what the browser does and not by its name,
        // so one that mends its timer stops being kicked.
        waitIdle();
        const double start = now();
        waitIdle();
        late = (now() - start >= 0.05);
        if (name.empty()) name = "an unnamed adapter";
        if (late) name += ", completions late so waits are kicked";
        return true;
    }
};

Gpu gGpu;


struct Bound { uint32_t binding; WGPUBuffer buffer; uint64_t offset = 0; uint64_t size = WGPU_WHOLE_SIZE; };

struct Kernel {
    WGPUComputePipeline pipeline {nullptr};
    WGPUBindGroup group {nullptr};
};

struct Impl {
    int nslice {0}, npart {0}, ngrid {0}, nfield {1}, npol {1};
    // The record along tau: nplane planes of the window, and under the spectral
    // propagator the pad's nfree free and nsponge sponge planes after them, ntot in all
    // per (member, polarization). With one plane a slice and no pad, nplane is nslice.
    int nplane {0}, nfree {0}, nsponge {0}, ntot {0};
    bool spectral {false};
    // The transform along tau: the lines a workgroup carries and its stages' radices.
    int tauB {1}, tauStages {0};
    uint32_t tauRadix[16] {0};
    int lanes {0}, regs {0}, rowsPerTG {0}, colsPerTG {0};
    size_t np {0}, nn {0};

    // The member-major set, lucifer_metal.mm's arithmetic: a plane is one slice of one
    // member's one polarization, the pad's planes following the window's in each
    // (member, polarization) block, the source is one window plane of one member, and
    // the rotators are one a slice of one member.
    size_t plane (int im, int ip, int is) const { return ((size_t) im * npol + ip) * ntot + is; }
    size_t nplanes () const { return (size_t) nfield * npol * ntot; }
    size_t nsrc () const { return (size_t) nfield * nplane; }
    size_t nbase () const { return (size_t) nfield * nslice; }

    WGPUBuffer bT {}, bG {}, bU {}, bW {};   // bT is (x, px, y, py) a particle
    WGPUBuffer bField {}, bSrc {}, bSrcI {}, bExpK {}, bSig {}, bTw {}, bBase {}, bBaseDep {};
    WGPUBuffer bProbe {}, bPh {}, bFault {}, bStage {};
    WGPUBuffer uTrk[2] {}, uPush {}, uDep {}, uSet {}, uFwd {}, uInv {}, uSrcFwd {}, uSrcInv {}, uWrap {};
    // The unaveraged mode's own: the record step's baseline energies, the per-substep
    // stage factors and carrier rotators, the ledger's partials and the uniforms.
    WGPUBuffer bG0 {}, bFQ {}, bCB {}, bSpont {}, uUnavg[2] {}, uSpont {};
    // The spectral propagator's own: the twiddles along tau, the kernel factors per
    // member, the sponge's weights, the bank slots and the field-energy partials.
    WGPUBuffer bTwT {}, bAxT {}, bSponge {}, bBank {}, bUE {}, uTau {}, uUE {};
    int nsub {0};

    // The host's copy of what a transfer touches (the header comment's second point).
    std::vector<float> hT, hG, hG0, hW, hField, hExpK, hSig, hBase, hBaseDep;
    std::vector<int64_t> hU;
    std::vector<uint8_t> dirtySlice, dirtyPlane;
    bool dirtyExpK {false}, dirtySig {false}, dirtyBase {false};
    uint32_t hFault {0};
    bool stale {false};     // a step has run since the copy was read
    bool pending {false};   // work is submitted and not waited for
    double tSubmit {0};

    Kernel kTrk0, kTrk1, kPush, kZero, kDep;
    Kernel kRowField, kColField, kRowMulField, kColAdd, kColAddFix;
    Kernel kRowFixSrc, kColSrc, kRowMulSrc, kColSrcInv;
    Kernel kWShift, kWPhase;
    Kernel kUPush[2], kUKick, kUSpont, kRowAddFix, kColFieldInv;
    Kernel kTau, kUE, kRowFieldInv;
    // The unaveraged solve under the spectral propagator runs on the window's planes of
    // each polarization block alone: four kernels a block, bound at the block's offset.
    std::vector<Kernel> kBlock;
    std::vector<WGPUComputePipeline> pipelines;

    int64_t bytes {0};
    double busy {0};
    double srcScale {1};

    WGPUBuffer alloc (size_t n, WGPUBufferUsage usage)
    {
        WGPUBufferDescriptor d = {};
        d.usage = usage;
        d.size = (n + 3) & ~(size_t) 3;
        bytes += (int64_t) d.size;
        return wgpuDeviceCreateBuffer(gGpu.device, &d);
    }
    WGPUBuffer storage (size_t n)
    {
        return alloc(n, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst);
    }
    WGPUBuffer uniform (size_t n)
    {
        return alloc(n, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst);
    }

    WGPUComputePipeline pipeline (const std::string &code, const char *entry)
    {
        WGPUShaderSourceWGSL wgsl = {};
        wgsl.chain.sType = WGPUSType_ShaderSourceWGSL;
        wgsl.code = WGPUStringView{code.data(), code.size()};
        WGPUShaderModuleDescriptor md = {};
        md.nextInChain = &wgsl.chain;
        WGPUShaderModule module = wgpuDeviceCreateShaderModule(gGpu.device, &md);
        WGPUComputePipelineDescriptor pd = {};
        pd.compute.module = module;
        pd.compute.entryPoint = sv(entry);
        WGPUComputePipeline p = wgpuDeviceCreateComputePipeline(gGpu.device, &pd);
        wgpuShaderModuleRelease(module);
        pipelines.push_back(p);
        return p;
    }

    // A pipeline with its buffers. The layout is the one the shader implies, so the
    // entries are exactly the bindings its entry point uses.
    Kernel bind (WGPUComputePipeline p, std::initializer_list<Bound> bound)
    {
        std::vector<WGPUBindGroupEntry> entries;
        for (const Bound &b : bound) {
            WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
            e.binding = b.binding;
            e.buffer = b.buffer;
            e.offset = b.offset;
            e.size = b.size;
            entries.push_back(e);
        }
        WGPUBindGroupLayout layout = wgpuComputePipelineGetBindGroupLayout(p, 0);
        WGPUBindGroupDescriptor d = {};
        d.layout = layout;
        d.entryCount = entries.size();
        d.entries = entries.data();
        Kernel k;
        k.pipeline = p;
        k.group = wgpuDeviceCreateBindGroup(gGpu.device, &d);
        wgpuBindGroupLayoutRelease(layout);
        return k;
    }

    void allocParticles ()
    {
        np = (size_t) nslice * npart;
        bT = storage(np * 16);
        bG = storage(np * 4);  bU = storage(np * 8);  bW = storage(np * 4);
        bG0 = storage(np * 4);
        hT.assign(np * 4, 0.0f);
        hG.assign(np, 0.0f);  hG0.assign(np, 0.0f);  hW.assign(np, 0.0f);  hU.assign(np, 0);
        dirtySlice.assign((size_t) nslice, 0);
        // One buffer the whole readback lands in: the particles, the field, the fault.
        const size_t stage = np * (7 * 4 + 8) + nplanes() * nn * 8 + 4;
        bStage = alloc(stage, WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst);
    }

    void bindParticles ()
    {
        kTrk0 = bind(kTrk0.pipeline, {{0, bT}, {1, bG}, {2, uTrk[0]}});
        kTrk1 = bind(kTrk1.pipeline, {{0, bT}, {1, bG}, {2, uTrk[1]}});
        kPush = bind(kPush.pipeline, {{0, bG}, {1, bU}, {2, bT}, {3, bField}, {4, bBase}, {5, uPush}, {6, uSet}});
        kDep = bind(kDep.pipeline, {{0, bSrcI}, {1, bT}, {2, bG}, {3, bU}, {4, bW}, {5, bBaseDep},
                                    {6, uDep}, {7, bFault}, {8, uSet}});
        bindUnavg();
    }

    // One pass along tau's constants, the caller setting what its pass adds.
    TauPar tauPar () const
    {
        TauPar Q;
        memset(&Q, 0, sizeof(Q));
        Q.inv_n = 1.0f / (float) ntot;
        Q.n = (uint32_t) ntot;
        Q.nplane = (uint32_t) nplane;
        Q.npad = (uint32_t) (nfree + nsponge);
        Q.nfree = (uint32_t) nfree;
        Q.nsponge = (uint32_t) nsponge;
        Q.ntot = (uint32_t) ntot;
        Q.npol = (uint32_t) npol;
        return Q;
    }

    // Encode into one compute pass and submit it.
    template <class Encode> void submit (Encode encode)
    {
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(gGpu.device, nullptr);
        WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(enc, nullptr);
        encode(pass);
        wgpuComputePassEncoderEnd(pass);
        wgpuComputePassEncoderRelease(pass);
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, nullptr);
        wgpuQueueSubmit(gGpu.queue, 1, &cb);
        wgpuCommandBufferRelease(cb);
        wgpuCommandEncoderRelease(enc);
        submitted();
        stale = true;
    }

    // The unaveraged kernels, bound once the record step's buffers exist (luc_dev_unavg_begin).
    void bindUnavg ()
    {
        if (bFQ == nullptr) return;
        for (int half = 0; half < 2; half++)
            kUPush[half] = bind(kUPush[half].pipeline, {{0, bT}, {1, bU}, {2, bG}, {3, bFQ}, {4, uUnavg[half]}});
        kUKick = bind(kUKick.pipeline, {{0, bSrcI}, {1, bG}, {2, bT}, {3, bW}, {4, bU}, {5, bField},
                                        {6, bCB}, {7, uUnavg[0]}, {8, bFault}});
    }

    // The regions the host wrote since the last flush go to the device, in queue order
    // ahead of whatever is encoded next.
    void flush ()
    {
        WGPUQueue q = gGpu.queue;
        for (int is = 0; is < nslice; is++) {
            if (!dirtySlice[is]) continue;
            dirtySlice[is] = 0;
            const size_t o = (size_t) is * npart, nb = (size_t) npart * 4;
            wgpuQueueWriteBuffer(q, bT, o * 16, &hT[o * 4], nb * 4);
            wgpuQueueWriteBuffer(q, bG, o * 4, &hG[o], nb);
            wgpuQueueWriteBuffer(q, bW, o * 4, &hW[o], nb);
            wgpuQueueWriteBuffer(q, bU, o * 8, &hU[o], (size_t) npart * 8);
        }
        for (size_t ip = 0; ip < nplanes(); ip++) {
            if (!dirtyPlane[ip]) continue;
            dirtyPlane[ip] = 0;
            wgpuQueueWriteBuffer(q, bField, ip * nn * 8, &hField[ip * nn * 2], nn * 8);
        }
        if (dirtyExpK) wgpuQueueWriteBuffer(q, bExpK, 0, hExpK.data(), hExpK.size() * 4);
        if (dirtySig) wgpuQueueWriteBuffer(q, bSig, 0, hSig.data(), hSig.size() * 4);
        if (dirtyBase) {
            wgpuQueueWriteBuffer(q, bBase, 0, hBase.data(), hBase.size() * 4);
            wgpuQueueWriteBuffer(q, bBaseDep, 0, hBaseDep.data(), hBaseDep.size() * 4);
        }
        dirtyExpK = dirtySig = dirtyBase = false;
    }

    void submitted ()
    {
        if (!pending) tSubmit = now();
        pending = true;
    }

    void waitDone ()
    {
        if (!pending) return;
        WGPUQueueWorkDoneCallbackInfo cb = {};
        cb.mode = WGPUCallbackMode_WaitAnyOnly;
        cb.callback = [](WGPUQueueWorkDoneStatus, WGPUStringView, void *, void *) {};
        gGpu.wait(wgpuQueueOnSubmittedWorkDone(gGpu.queue, cb));
        busy += now() - tSubmit;
        pending = false;
    }

    // Copy regions of device buffers into host memory: one staging copy, one map.
    struct Region { WGPUBuffer buffer; size_t offset, size; void *dst; };
    void read (WGPUBuffer stage, const std::vector<Region> &regions)
    {
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(gGpu.device, nullptr);
        size_t total = 0;
        for (const Region &r : regions) {
            wgpuCommandEncoderCopyBufferToBuffer(enc, r.buffer, r.offset, stage, total, r.size);
            total += r.size;
        }
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, nullptr);
        wgpuQueueSubmit(gGpu.queue, 1, &cb);
        wgpuCommandBufferRelease(cb);
        wgpuCommandEncoderRelease(enc);
        submitted();

        WGPUBufferMapCallbackInfo mcb = {};
        mcb.mode = WGPUCallbackMode_WaitAnyOnly;
        mcb.callback = [](WGPUMapAsyncStatus status, WGPUStringView msg, void *, void *) {
            if (status != WGPUMapAsyncStatus_Success && gGpu.error.empty())
                gGpu.error = "buffer map failed: " + str(msg);
        };
        gGpu.wait(wgpuBufferMapAsync(stage, WGPUMapMode_Read, 0, total, mcb));
        busy += now() - tSubmit;
        pending = false;
        const uint8_t *src = (const uint8_t *) wgpuBufferGetConstMappedRange(stage, 0, total);
        if (src != nullptr) {
            size_t o = 0;
            for (const Region &r : regions) { memcpy(r.dst, src + o, r.size);  o += r.size; }
        }
        wgpuBufferUnmap(stage);
    }

    // Drain the device, and bring the host's copy up to date when a step ran since it
    // was read. Not thread-safe, as the Metal backend's is not: the contract is one
    // serial call, after which transfers only copy host memory.
    void sync ()
    {
        if (!stale) { waitDone();  return; }
        flush();
        read(bStage, {{bT, 0, np * 16, hT.data()}, {bG, 0, np * 4, hG.data()},
                      {bG0, 0, np * 4, hG0.data()}, {bU, 0, np * 8, hU.data()},
                      {bField, 0, nplanes() * nn * 8, hField.data()},
                      {bFault, 0, 4, &hFault}});
        stale = false;
    }

    // One slice of particles or one plane of the field, for a download no sync came
    // before. The rest of the copy stays as it was, and stale.
    void readSlice (int is)
    {
        flush();
        const size_t o = (size_t) is * npart, nb = (size_t) npart * 4;
        read(bStage, {{bT, o * 16, nb * 4, &hT[o * 4]}, {bG, o * 4, nb, &hG[o]},
                      {bG0, o * 4, nb, &hG0[o]}, {bU, o * 8, nb * 2, &hU[o]}});
    }
    void readPlane (size_t ip)
    {
        flush();
        read(bStage, {{bField, ip * nn * 8, nn * 8, &hField[ip * nn * 2]}});
    }

    // One buffer of a few bytes read on its own, for the instruments.
    void readOne (WGPUBuffer buffer, size_t offset, size_t size, void *dst)
    {
        WGPUBufferDescriptor d = {};
        d.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
        d.size = (size + 3) & ~(size_t) 3;
        WGPUBuffer stage = wgpuDeviceCreateBuffer(gGpu.device, &d);
        read(stage, {{buffer, offset, size, dst}});
        wgpuBufferRelease(stage);
    }

    void releaseParticles ()
    {
        for (WGPUBuffer b : {bT, bG, bU, bW, bG0, bStage}) if (b != nullptr) wgpuBufferRelease(b);
    }

    ~Impl ()
    {
        releaseParticles();
        for (WGPUBuffer b : {bField, bSrc, bSrcI, bExpK, bSig, bTw, bBase, bBaseDep, bProbe, bPh, bFault,
                             uTrk[0], uTrk[1], uPush, uDep, uSet, uFwd, uInv, uSrcFwd, uSrcInv, uWrap,
                             bFQ, bCB, bSpont, uUnavg[0], uUnavg[1], uSpont,
                             bTwT, bAxT, bSponge, bBank, bUE, uTau, uUE})
            if (b != nullptr) wgpuBufferRelease(b);
        for (WGPUComputePipeline p : pipelines) wgpuComputePipelineRelease(p);
    }
};

Impl *gImpl = nullptr;

// lucifer_metal.mm's shapes: ngrid as two register stages, with its blocking.
bool pickFFTShape (int ng, int &lanes, int &regs, int &rows, int &cols)
{
    switch (ng) {
    case   64: lanes =  8; regs =  8; rows = 16; cols = 16; return true;
    case  128: lanes =  8; regs = 16; rows = 16; cols = 16; return true;
    case  256: lanes = 16; regs = 16; rows =  8; cols = 16; return true;
    case  512: lanes = 16; regs = 32; rows =  4; cols =  8; return true;
    case 1024: lanes = 32; regs = 32; rows =  2; cols =  4; return true;
    default:   return false;
    }
}

// The radices of the mixed-radix transform along tau, lucifer_metal.mm's tauPlan: 4
// first, then 2, 3, 5 and 7, then the odd primes of what is left, each a direct sum.
int tauPlan (int n, uint32_t *radix)
{
    int ns = 0, m = n;
    while (m % 4 == 0 && ns < 16) { radix[ns++] = 4; m /= 4; }
    while (m % 2 == 0 && ns < 16) { radix[ns++] = 2; m /= 2; }
    for (int r = 3; r <= 7 && ns < 16; r += 2)
        while (m % r == 0 && ns < 16) { radix[ns++] = (uint32_t) r; m /= r; }
    for (int r = 11; m > 1 && ns < 16; r += 2)
        while (m % r == 0 && ns < 16) { radix[ns++] = (uint32_t) r; m /= r; }
    return (m == 1) ? ns : -1;
}

// The stages of the transform along tau as WGSL, one function a stage and tau_stages to
// run them, lucifer_metal.mm's tau_stage and tau_stage_direct with the template
// arguments written in. A stage of radix 2, 3, 4, 5 or 7 is a Stockham butterfly: a
// thread takes the R inputs of one butterfly a round, multiplies all but the first by
// the stage twiddle, and holds the R outputs of the R-point transform in registers
// until a barrier lets any thread write. A larger prime is a direct R-term sum.
std::string tauStages (int n, int tauB, int nstage, const uint32_t *radix)
{
    std::string out, calls;
    uint32_t ns = 1;
    for (int i = 0; i < nstage; i++) {
        const uint32_t r = radix[i];
        const bool bfly = (r == 2 || r == 3 || r == 4 || r == 5 || r == 7);
        const uint32_t total = bfly ? (uint32_t) (n / r * tauB) : (uint32_t) (n * tauB);
        const uint32_t rounds = (total + 255u) / 256u;
        char head[512];
        snprintf(head, sizeof(head),
                 "fn tau_stage_%d(t: u32) {\n  const R = %uu;\n  const NS = %uu;\n  const nR = TAU_N / R;\n"
                 "  const stride = nR / NS;\n  const total = %uu;\n  const rounds = %uu;\n",
                 i, r, ns, total, rounds);
        out += head;
        if (bfly) {
            out += "  var a: array<vec2f, " + std::to_string(rounds * r) + ">;\n";
            out += R"WGSL(  for (var rd = 0u; rd < rounds; rd++) {
    let i = rd * 256u + t;
    if (i >= total) { continue; }
    let q = i / TAU_B;
    let l = i - q * TAU_B;
    let oq = q / NS;
    let jlo = q - oq * NS;
    let j = oq * NS + jlo;
    let b = rd * R;
    a[b] = X[j * TAU_B + l];
    for (var r = 1u; r < R; r++) { a[b + r] = cmul(X[(j + r * nR) * TAU_B + l], W[r * jlo * stride]); }
)WGSL";
            if (r == 2) {
                out += "    let t0 = a[b];\n    a[b] = t0 + a[b + 1u];\n    a[b + 1u] = t0 - a[b + 1u];\n";
            } else if (r == 3) {
                // W_3 = -1/2 - i sqrt(3)/2.
                out += "    let s3 = a[b + 1u] + a[b + 2u];\n    let u3 = a[b + 1u] - a[b + 2u];\n"
                       "    let m3 = a[b] - 0.5 * s3;\n    let v3 = 0.86602540378443865 * vec2f(u3.y, -u3.x);\n"
                       "    a[b] = a[b] + s3;\n    a[b + 1u] = m3 + v3;\n    a[b + 2u] = m3 - v3;\n";
            } else if (r == 4) {
                // W_4 = -i.
                out += "    let t0 = a[b] + a[b + 2u];\n    let t1 = a[b] - a[b + 2u];\n"
                       "    let t2 = a[b + 1u] + a[b + 3u];\n    let t3 = a[b + 1u] - a[b + 3u];\n"
                       "    let s4 = vec2f(t3.y, -t3.x);\n    a[b] = t0 + t2;\n    a[b + 2u] = t0 - t2;\n"
                       "    a[b + 1u] = t1 + s4;\n    a[b + 3u] = t1 - s4;\n";
            } else {
                // y_k = sum_r a_r W_R^{rk}, with W_R^{rk} = W_n[(r k mod R) n / R].
                out += "    var y: array<vec2f, " + std::to_string(r) + ">;\n";
                out += "    for (var k = 0u; k < R; k++) {\n      var yk = a[b];\n"
                       "      for (var r = 1u; r < R; r++) { yk += cmul(a[b + r], W[((r * k) % R) * nR]); }\n"
                       "      y[k] = yk;\n    }\n    for (var k = 0u; k < R; k++) { a[b + k] = y[k]; }\n";
            }
            out += R"WGSL(  }
  workgroupBarrier();
  for (var rd = 0u; rd < rounds; rd++) {
    let i = rd * 256u + t;
    if (i >= total) { continue; }
    let q = i / TAU_B;
    let l = i - q * TAU_B;
    let oq = q / NS;
    let jlo = q - oq * NS;
    for (var k = 0u; k < R; k++) { X[((oq * R + k) * NS + jlo) * TAU_B + l] = a[rd * R + k]; }
  }
  workgroupBarrier();
}
)WGSL";
        } else {
            out += "  var acc: array<vec2f, " + std::to_string(rounds) + ">;\n";
            out += R"WGSL(  for (var rd = 0u; rd < rounds; rd++) {
    let i = rd * 256u + t;
    if (i >= total) { continue; }
    let o = i / TAU_B;
    let l = i - o * TAU_B;
    let oq = o / NS;
    let k = oq % R;
    let jlo = o - oq * NS;
    let j = (oq / R) * NS + jlo;
    var sum = vec2f(0.0);
    for (var r = 0u; r < R; r++) {
      sum += cmul(X[(j + r * nR) * TAU_B + l], W[(r * jlo * stride + r * k * nR) % TAU_N]);
    }
    acc[rd] = sum;
  }
  workgroupBarrier();
  for (var rd = 0u; rd < rounds; rd++) {
    let i = rd * 256u + t;
    if (i < total) { X[i] = acc[rd]; }
  }
  workgroupBarrier();
}
)WGSL";
        }
        calls += "  tau_stage_" + std::to_string(i) + "(t);\n";
        ns *= r;
    }
    return out + "fn tau_stages(t: u32) {\n" + calls + "}\n";
}

// Ties go to the larger grid, as in lucifer_metal.mm: dropping resolution silently is
// the worse surprise.
int nearestSupported (int ng)
{
    static const int sizes[] = {64, 128, 256, 512, 1024};
    int best = sizes[0];
    double bd = 1e300;
    for (int size : sizes) {
        const double d = std::fabs(std::log((double) size) - std::log((double) (ng > 0 ? ng : 1)));
        if (d <= bd) { bd = d;  best = size; }
    }
    return best;
}

int refuse (char *reason, int reason_len, const std::string &why)
{
    put_str(reason, reason_len, why);
    return 1;
}

void dispatch (WGPUComputePassEncoder pass, const Kernel &k, uint32_t nx, uint32_t ny = 1)
{
    wgpuComputePassEncoderSetPipeline(pass, k.pipeline);
    wgpuComputePassEncoderSetBindGroup(pass, 0, k.group, 0, nullptr);
    wgpuComputePassEncoderDispatchWorkgroups(pass, nx, ny, 1);
}

}   // namespace

extern "C" {

int luc_dev_available (char *name, int name_len, char *reason, int reason_len)
{
    if (!gGpu.open()) {
        put_str(name, name_len, "none");
        put_str(reason, reason_len, gGpu.reason);
        return 0;
    }
    put_str(name, name_len, gGpu.name);
    put_str(reason, reason_len, "");
    return 1;
}

void luc_dev_backend (char *kind, int kind_len) { put_str(kind, kind_len, "webgpu"); }

int luc_dev_init (int nslice, int npart, int ngrid, int nfield, int npol,
                  int nplane, int nfree, int nsponge, int spectral,
                  char *reason, int reason_len)
{
    luc_dev_close();
    if (!gGpu.open()) return refuse(reason, reason_len, gGpu.reason);
    if (nfield < 1 || nfield > LUC_DEV_MAX_FIELD) {
        char msg[128];
        snprintf(msg, sizeof(msg), "the field set has %d members; the device carries 1 to %d",
                 nfield, LUC_DEV_MAX_FIELD);
        return refuse(reason, reason_len, msg);
    }
    if (npol < 1 || npol > 2) {
        char msg[128];
        snprintf(msg, sizeof(msg), "%d polarization planes; the device carries 1 or 2", npol);
        return refuse(reason, reason_len, msg);
    }
    if (nplane < 1 || nfree < 0 || nsponge < 0)
        return refuse(reason, reason_len, "the record needs at least one plane and a pad of zero or more");

    Impl *p = new Impl;
    if (!pickFFTShape(ngrid, p->lanes, p->regs, p->rowsPerTG, p->colsPerTG)) {
        char msg[256];
        snprintf(msg, sizeof(msg), "grid_n_pts = %d is not supported by the WebGPU field solver, "
                 "which handles powers of two from 64 to 1024; the nearest supported size is %d",
                 ngrid, nearestSupported(ngrid));
        delete p;
        return refuse(reason, reason_len, msg);
    }
    // The exchange of a row or column block is 8 bytes a point of workgroup storage, so
    // a device offering less than the Metal shapes need takes fewer lines a workgroup.
    const uint32_t wgmem = gGpu.limits.maxComputeWorkgroupStorageSize;
    const uint32_t wginv = gGpu.limits.maxComputeInvocationsPerWorkgroup;
    while (p->rowsPerTG > 1 && ((uint32_t) (p->rowsPerTG * ngrid * 8) > wgmem ||
                                (uint32_t) (p->rowsPerTG * p->lanes) > wginv)) p->rowsPerTG /= 2;
    while (p->colsPerTG > 1 && ((uint32_t) (p->colsPerTG * ngrid * 8) > wgmem ||
                                (uint32_t) (p->colsPerTG * p->lanes) > wginv)) p->colsPerTG /= 2;
    if ((uint32_t) (ngrid * 8) > wgmem || (uint32_t) p->lanes > wginv) {
        delete p;
        return refuse(reason, reason_len, "the device's workgroup storage does not hold one line of the grid");
    }

    p->nslice = nslice;
    p->npart = npart;
    p->ngrid = ngrid;
    p->nfield = nfield;
    p->npol = npol;
    p->nplane = nplane;
    p->nfree = spectral ? nfree : 0;
    p->nsponge = spectral ? nsponge : 0;
    p->ntot = p->nplane + p->nfree + p->nsponge;
    p->spectral = (spectral != 0);
    p->nn = (size_t) ngrid * ngrid;
    const size_t nn = p->nn;

    // The transform along tau is planned for the one length the window and its pad have,
    // and the lines a workgroup carries are what a buffer of that length leaves room for
    // in half the workgroup storage, as the Metal backend takes half its own.
    if (p->spectral) {
        const size_t nmax = (size_t) wgmem / 16;
        if ((size_t) p->ntot > nmax) {
            char msg[256];
            snprintf(msg, sizeof(msg), "the window and its pad span %d planes along tau, and the device "
                     "transforms up to %zu in its %u bytes of workgroup storage", p->ntot, nmax, wgmem);
            delete p;
            return refuse(reason, reason_len, msg);
        }
        p->tauStages = tauPlan(p->ntot, p->tauRadix);
        if (p->tauStages < 0) {
            delete p;
            return refuse(reason, reason_len, "the transform along tau could not be planned");
        }
        int b = 1;
        while (2 * b <= 64 && (size_t) (2 * b) * p->ntot <= nmax && (size_t) (2 * b) <= nn) b *= 2;
        p->tauB = b;
        if (nn / (size_t) b > 65535) {
            delete p;
            return refuse(reason, reason_len, "the pass along tau needs more workgroups than one WebGPU "
                          "dispatch holds at this grid and window");
        }
    }
    if (p->nplanes() * nn * 16 > gGpu.limits.maxStorageBufferBindingSize ||
        (size_t) nslice * npart > (size_t) 65535 * 256) {
        delete p;
        return refuse(reason, reason_len, "the record is larger than one WebGPU buffer binding or dispatch");
    }

    p->bField = p->storage(p->nplanes() * nn * 8);
    p->bSrc = p->storage(p->nsrc() * nn * 8);
    // One source plane per field plane: the averaged deposit fills a member's own and
    // projects it, the unaveraged fills each plane's.
    p->bSrcI = p->storage(p->nplanes() * nn * 16);
    p->bExpK = p->storage((size_t) nfield * nn * 8);
    p->bSig = p->storage((size_t) nfield * nn * 8);
    p->bTw = p->storage((size_t) ngrid * 8);
    // The rotators, and after the push's the wake's decrement a slice (kPush).
    p->bBase = p->storage((p->nbase() + (size_t) nslice) * 8);
    p->bBaseDep = p->storage(p->nbase() * 8);
    p->bProbe = p->storage(4096 * 8);
    p->bPh = p->storage(4096 * 4);
    p->bFault = p->storage(4);
    for (int i = 0; i < 2; i++) p->uTrk[i] = p->uniform(sizeof(TrkPar));
    p->uPush = p->uniform(sizeof(PushPar));
    p->uDep = p->uniform(sizeof(DepPar));
    p->uSet = p->uniform(sizeof(SetPar));
    p->uFwd = p->uniform(sizeof(FftPar));
    p->uInv = p->uniform(sizeof(FftPar));
    p->uSrcFwd = p->uniform(sizeof(FftPar));
    p->uSrcInv = p->uniform(sizeof(FftPar));
    p->uWrap = p->uniform(sizeof(WrapPar));
    for (int i = 0; i < 2; i++) p->uUnavg[i] = p->uniform(sizeof(UnavgPar));
    p->uSpont = p->uniform(sizeof(SpontPar));
    p->hField.assign(p->nplanes() * nn * 2, 0.0f);
    p->hExpK.assign((size_t) nfield * nn * 2, 0.0f);
    p->hSig.assign((size_t) nfield * nn * 2, 0.0f);
    p->hBase.assign((p->nbase() + (size_t) nslice) * 2, 0.0f);
    p->hBaseDep.assign(p->nbase() * 2, 0.0f);
    p->dirtyPlane.assign(p->nplanes(), 0);
    p->allocParticles();
    if (p->spectral) {
        p->bTwT = p->storage((size_t) p->ntot * 8);
        p->bAxT = p->storage((size_t) nfield * ngrid * p->ntot * 8);
        p->bSponge = p->storage(16 * 4);
        p->bBank = p->storage((size_t) nfield * npol * LUC_DEV_BANK_SLOTS * nn * 8);
        p->bUE = p->storage(2 * p->nplanes() * kSpontGroups * 4);
        p->uTau = p->uniform(sizeof(TauPar));
        p->uUE = p->uniform(sizeof(EnergyPar));
        // The twiddles along tau, W_n[k] = e^{-2 pi i k/n}, and the sponge's weights,
        // cos^2 falling from just under 1 to 0 at the pad's end, FP64 rounded once.
        std::vector<float> tt((size_t) p->ntot * 2);
        for (int m = 0; m < p->ntot; m++) {
            const double a = -2.0 * M_PI * m / p->ntot;
            tt[2*m] = (float) cos(a);
            tt[2*m + 1] = (float) sin(a);
        }
        wgpuQueueWriteBuffer(gGpu.queue, p->bTwT, 0, tt.data(), tt.size() * 4);
        float sw[16] = {0};
        for (int j = 1; j <= p->nsponge && j <= 16; j++) {
            const double w = cos(0.5 * M_PI * j / p->nsponge);
            sw[j - 1] = (float) (w * w);
        }
        wgpuQueueWriteBuffer(gGpu.queue, p->bSponge, 0, sw, sizeof(sw));
    }

    // The twiddle table, W_N = e^{-2 pi i m / N}, FP64 host trig rounded once.
    std::vector<float> tw((size_t) ngrid * 2);
    for (int m = 0; m < ngrid; m++) {
        const double a = -2.0 * M_PI * m / ngrid;
        tw[2*m] = (float) cos(a);
        tw[2*m + 1] = (float) sin(a);
    }
    wgpuQueueWriteBuffer(gGpu.queue, p->bTw, 0, tw.data(), tw.size() * 4);

    // The transform's kernels for one blocking: rows and columns a workgroup.
    auto fftCode = [&](int rowsPer, int colsPer) {
        char shape[512];
        snprintf(shape, sizeof(shape),
                 "const NG: u32 = %du;\nconst LANES: u32 = %du;\nconst REGS: u32 = %du;\n"
                 "const CHUNK: u32 = %du;\nconst RF_ROWS: u32 = %du;\nconst CC_COLS: u32 = %du;\n"
                 "const SH_N: u32 = %du;\nconst ROW_T: u32 = %du;\nconst COL_T: u32 = %du;\n",
                 ngrid, p->lanes, p->regs, p->regs / p->lanes, rowsPer, colsPer,
                 std::max(rowsPer, colsPer) * ngrid, rowsPer * p->lanes, colsPer * p->lanes);
        std::string code = std::string(shape) + kCommon + kFft;
        auto replace = [&](const std::string &from, const std::string &to) {
            for (size_t at = 0; (at = code.find(from, at)) != std::string::npos; at += to.size())
                code.replace(at, from.size(), to);
        };
        replace("DFT_REGS", "dft" + std::to_string(p->regs));
        replace("DFT_LANES", "dft" + std::to_string(p->lanes));
        replace("PERM_REGS", "perm" + std::to_string(p->regs));
        replace("PERM_LANES", "perm" + std::to_string(p->lanes));
        return code;
    };

    gGpu.error.clear();
    const std::string common = kCommon;
    WGPUComputePipeline trk = p->pipeline(common + kTrk, "trk_half");
    p->kTrk0.pipeline = trk;
    p->kTrk1.pipeline = trk;
    p->kPush.pipeline = p->pipeline(common + kPush, "push");
    p->kDep.pipeline = p->pipeline(common + kDep, "deposit");
    p->kZero = p->bind(p->pipeline(kZero, "zero_src"), {{0, p->bSrcI}});
    // The blocking is the Metal backend's unless this device is faster with one line a
    // workgroup, which is measured here on the forward passes over the record, still
    // all zeros. WebGPU has a workgroup's storage zeroed before its kernel runs. Firefox
    // does that from one thread of the workgroup while the others wait, so the Metal
    // blocking's 32 KB a workgroup at grid 256 cost about a hundred times the transform
    // itself there: 0.67 s a step on a 96-plane window, against 0.09 s with one line.
    // Chrome is a little faster with the Metal blocking. The lines are grouped
    // differently and transformed alike, so the choice does not reach the result.
    if (p->rowsPerTG > 1 || p->colsPerTG > 1) {
        const FftPar probe = {1.0f, 1.0f, 1.0f, 0.0f, 1, 1, 1, 1, {1.0f, 0.0f, 1.0f, 0.0f}};
        wgpuQueueWriteBuffer(gGpu.queue, p->uFwd, 0, &probe, sizeof(probe));
        // A rows pass and a columns pass, repeated until the record has been through
        // some sixty-four times: one pass over one plane is too short to time.
        const int repeat = std::max(1, 64 / (int) p->nplanes());
        auto timeShape = [&](int rowsPer, int colsPer) {
            const std::string code = fftCode(rowsPer, colsPer);
            const Kernel kr = p->bind(p->pipeline(code, "fft_rows"), {{0, p->bField}, {1, p->bTw}, {2, p->uFwd}});
            const Kernel kc = p->bind(p->pipeline(code, "fft_cols"), {{0, p->bField}, {1, p->bTw}, {2, p->uFwd}});
            double best = 1e300;
            for (int i = 0; i < 3; i++) {
                p->waitDone();
                const double start = now();
                p->submit([&](WGPUComputePassEncoder pass) {
                    for (int r = 0; r < repeat; r++) {
                        dispatch(pass, kr, (uint32_t) (ngrid / rowsPer), (uint32_t) p->nplanes());
                        dispatch(pass, kc, (uint32_t) (ngrid / colsPer), (uint32_t) p->nplanes());
                    }
                });
                p->waitDone();
                best = std::min(best, now() - start);
            }
            p->stale = false;
            return best;
        };
        const double blocked = timeShape(p->rowsPerTG, p->colsPerTG), single = timeShape(1, 1);
        if (gGpu.error.empty() && single < 0.8 * blocked) {
            fprintf(stderr, " ! WebGPU: the transform runs one line a workgroup, %.1f times faster on this device\n",
                    blocked / single);
            p->rowsPerTG = 1;
            p->colsPerTG = 1;
        }
    }
    const std::string fft = fftCode(p->rowsPerTG, p->colsPerTG);
    WGPUComputePipeline rows = p->pipeline(fft, "fft_rows");
    WGPUComputePipeline rowsFix = p->pipeline(fft, "fft_rows_fix");
    WGPUComputePipeline rowsMul = p->pipeline(fft, "fft_rows_mul");
    WGPUComputePipeline cols = p->pipeline(fft, "fft_cols");
    WGPUComputePipeline colsAdd = p->pipeline(fft, "fft_cols_add");
    WGPUComputePipeline colsAddFix = p->pipeline(fft, "fft_cols_add_fix");
    WGPUComputePipeline rowsAddFix = p->pipeline(fft, "fft_rows_add_fix");
    WGPUComputePipeline upush = p->pipeline(common + kUnavgPar + kUPush, "unavg_push");
    p->kUPush[0].pipeline = upush;
    p->kUPush[1].pipeline = upush;
    p->kUKick.pipeline = p->pipeline(common + kUnavgPar + kUKick, "unavg_kick");
    p->kUSpont.pipeline = p->pipeline(common + kUSpont, "unavg_spont");
    WGPUComputePipeline tau = nullptr, energy = nullptr;
    if (p->spectral) {
        char sizes[256];
        snprintf(sizes, sizeof(sizes), "const NG: u32 = %du;\nconst TAU_N: u32 = %du;\nconst TAU_B: u32 = %du;\n"
                 "const TAU_MEM: u32 = %du;\nconst BANK_SLOTS: u32 = %du;\n",
                 ngrid, p->ntot, p->tauB, p->tauB * p->ntot, LUC_DEV_BANK_SLOTS);
        std::string code = std::string(sizes) + kCommon + kTau;
        const std::string mark = "TAU_STAGE_FUNCTIONS";
        code.replace(code.find(mark), mark.size(), tauStages(p->ntot, p->tauB, p->tauStages, p->tauRadix));
        tau = p->pipeline(code, "tau_pass");
        energy = p->pipeline(kFieldEnergy, "field_energy");
    }
    WGPUComputePipeline wshift = p->pipeline(common + kWrap, "wrap_shift");
    WGPUComputePipeline wphase = p->pipeline(common + kWrap, "wrap_phase");

    // Pipeline errors arrive through the device's error callback, so the device is
    // drained before any is trusted.
    p->submitted();
    p->waitDone();
    if (!gGpu.error.empty()) {
        const std::string why = "WebGPU pipeline creation failed: " + gGpu.error;
        delete p;
        return refuse(reason, reason_len, why);
    }

    p->bindParticles();
    p->kRowField = p->bind(rows, {{0, p->bField}, {1, p->bTw}, {2, p->uFwd}});
    p->kColField = p->bind(cols, {{0, p->bField}, {1, p->bTw}, {2, p->uFwd}});
    p->kColFieldInv = p->bind(cols, {{0, p->bField}, {1, p->bTw}, {2, p->uInv}});
    p->kRowAddFix = p->bind(rowsAddFix, {{0, p->bField}, {1, p->bTw}, {2, p->uFwd}, {3, p->bSrcI}});
    p->kRowMulField = p->bind(rowsMul, {{0, p->bField}, {1, p->bTw}, {2, p->uInv}, {4, p->bExpK}});
    p->kColAdd = p->bind(colsAdd, {{0, p->bField}, {1, p->bTw}, {2, p->uInv}, {5, p->bSrc}});
    p->kColAddFix = p->bind(colsAddFix, {{0, p->bField}, {1, p->bTw}, {2, p->uInv}, {3, p->bSrcI}});
    p->kRowFixSrc = p->bind(rowsFix, {{0, p->bSrc}, {1, p->bTw}, {2, p->uSrcFwd}, {3, p->bSrcI}});
    p->kColSrc = p->bind(cols, {{0, p->bSrc}, {1, p->bTw}, {2, p->uSrcFwd}});
    p->kRowMulSrc = p->bind(rowsMul, {{0, p->bSrc}, {1, p->bTw}, {2, p->uSrcInv}, {4, p->bSig}});
    p->kColSrcInv = p->bind(cols, {{0, p->bSrc}, {1, p->bTw}, {2, p->uSrcInv}});
    p->kRowFieldInv = p->bind(rows, {{0, p->bField}, {1, p->bTw}, {2, p->uInv}});
    if (p->spectral) {
        p->kTau = p->bind(tau, {{0, p->bField}, {1, p->bTwT}, {2, p->bAxT}, {3, p->bBank}, {4, p->bSponge},
                                {5, p->uTau}});
        p->kUE = p->bind(energy, {{0, p->bField}, {1, p->bUE}, {2, p->uUE}});
        // The unaveraged solve's four passes on the window's planes of each block.
        const uint64_t fsize = (uint64_t) p->nplane * nn * 8;
        for (int blk = 0; blk < nfield * npol; blk++) {
            const uint64_t foff = (uint64_t) blk * p->ntot * nn * 8;
            p->kBlock.push_back(p->bind(rowsAddFix, {{0, p->bField, foff, fsize}, {1, p->bTw}, {2, p->uFwd},
                                                     {3, p->bSrcI, 2 * foff, 2 * fsize}}));
            p->kBlock.push_back(p->bind(cols, {{0, p->bField, foff, fsize}, {1, p->bTw}, {2, p->uFwd}}));
            p->kBlock.push_back(p->bind(rowsMul, {{0, p->bField, foff, fsize}, {1, p->bTw}, {2, p->uInv},
                                                  {4, p->bExpK}}));
            p->kBlock.push_back(p->bind(cols, {{0, p->bField, foff, fsize}, {1, p->bTw}, {2, p->uInv}}));
        }
    }
    p->kWShift = p->bind(wshift, {{0, p->bProbe}, {1, p->uWrap}});
    p->kWPhase = p->bind(wphase, {{0, p->bProbe}, {1, p->uWrap}, {2, p->bPh}});
    p->submitted();
    p->waitDone();
    if (!gGpu.error.empty()) {
        const std::string why = "WebGPU bind group creation failed: " + gGpu.error;
        delete p;
        return refuse(reason, reason_len, why);
    }
    gImpl = p;
    return 0;
}

void luc_dev_close (void)
{
    if (gImpl == nullptr) return;
    gImpl->waitDone();
    delete gImpl;
    gImpl = nullptr;
}

void luc_dev_resize_particles (int npart)
{
    Impl *p = gImpl;
    if (p == nullptr || npart <= p->npart) return;
    p->waitDone();
    p->releaseParticles();
    p->npart = npart;
    p->allocParticles();
    p->bindParticles();
    p->stale = false;
}

void luc_dev_upload_slice (int is, int n, const float *x, const float *px,
                           const float *y, const float *py, const float *goff,
                           const int64_t *uphase, const float *w)
{
    Impl *p = gImpl;
    const size_t o = (size_t) is * p->npart, nb = (size_t) n * 4;
    float *t = &p->hT[o * 4];
    for (int i = 0; i < n; i++) {
        t[4*i] = x[i];  t[4*i + 1] = px[i];  t[4*i + 2] = y[i];  t[4*i + 3] = py[i];
    }
    memcpy(&p->hG[o], goff, nb);
    memcpy(&p->hU[o], uphase, (size_t) n * 8);
    memcpy(&p->hW[o], w, nb);
    p->dirtySlice[is] = 1;
}

void luc_dev_download_slice (int is, int n, float *x, float *px, float *y,
                             float *py, float *goff, int64_t *uphase)
{
    Impl *p = gImpl;
    if (p->stale) p->readSlice(is);
    const size_t o = (size_t) is * p->npart, nb = (size_t) n * 4;
    const float *t = &p->hT[o * 4];
    for (int i = 0; i < n; i++) {
        x[i] = t[4*i];  px[i] = t[4*i + 1];  y[i] = t[4*i + 2];  py[i] = t[4*i + 3];
    }
    memcpy(goff, &p->hG[o], nb);
    memcpy(uphase, &p->hU[o], (size_t) n * 8);
}

void luc_dev_upload_field_slice (int im, int ip, int is, const float *e)
{
    Impl *p = gImpl;
    const size_t pl = p->plane(im, ip, is);
    memcpy(&p->hField[pl * p->nn * 2], e, p->nn * 8);
    p->dirtyPlane[pl] = 1;
}

void luc_dev_download_field_slice (int im, int ip, int is, float *e)
{
    Impl *p = gImpl;
    const size_t pl = p->plane(im, ip, is);
    if (p->stale) p->readPlane(pl);
    memcpy(e, &p->hField[pl * p->nn * 2], p->nn * 8);
}

void luc_dev_zero_field_slice (int im, int ip, int is)
{
    Impl *p = gImpl;
    const size_t pl = p->plane(im, ip, is);
    // The plane is written whole, so the copy need not be current for it. The planes
    // around it are not touched, on the host or on the device.
    memset(&p->hField[pl * p->nn * 2], 0, p->nn * 8);
    p->dirtyPlane[pl] = 1;
}

void luc_dev_download_source_slice (int im, int is, float *s)
{
    Impl *p = gImpl;
    const size_t nn = p->nn;
    std::vector<uint32_t> w(nn * 4);
    p->flush();
    p->readOne(p->bSrcI, ((size_t) im * p->nplane + is) * nn * 16, nn * 16, w.data());
    const double inv = 1.0 / p->srcScale;
    for (size_t i = 0; i < nn; i++) {
        const uint64_t ur = ((uint64_t) w[4*i + 1] << 32) | (uint64_t) w[4*i];
        const uint64_t ui = ((uint64_t) w[4*i + 3] << 32) | (uint64_t) w[4*i + 2];
        s[2*i] = (float) ((double) (int64_t) ur * inv);
        s[2*i + 1] = (float) ((double) (int64_t) ui * inv);
    }
}

int luc_dev_dep_fault (void)
{
    if (gImpl == nullptr) return 0;
    if (gImpl->stale) gImpl->readOne(gImpl->bFault, 0, 4, &gImpl->hFault);
    return (int) (gImpl->hFault != 0u);
}

void luc_dev_set_kernel (int im, const float *expk)
{
    Impl *p = gImpl;
    memcpy(&p->hExpK[(size_t) im * p->nn * 2], expk, p->nn * 8);
    p->dirtyExpK = true;
}

void luc_dev_set_filter (int im, const float *sig)
{
    Impl *p = gImpl;
    memcpy(&p->hSig[(size_t) im * p->nn * 2], sig, p->nn * 8);
    p->dirtySig = true;
}

void luc_dev_set_slice_phases (const float *base, const float *base_dep)
{
    Impl *p = gImpl;
    memcpy(p->hBase.data(), base, p->nbase() * 8);
    memcpy(p->hBaseDep.data(), base_dep, p->nbase() * 8);
    p->dirtyBase = true;
}

void luc_dev_set_wake (const float *dg)
{
    Impl *p = gImpl;
    if (p == nullptr) return;
    for (int is = 0; is < p->nslice; is++) p->hBase[(p->nbase() + is) * 2] = dg[is];
    p->dirtyBase = true;
}

int luc_dev_step (const luc_dev_step_par *par, int64_t cret_ticks,
                  char *reason, int reason_len)
{
    Impl *p = gImpl;
    if (p == nullptr) return refuse(reason, reason_len, "device not initialized");
    if (par->nfield != p->nfield || par->npol != p->npol) {
        char msg[160];
        snprintf(msg, sizeof(msg), "the step describes %d members of %d planes, and the device was "
                 "initialized for %d of %d", par->nfield, par->npol, p->nfield, p->npol);
        return refuse(reason, reason_len, msg);
    }
    if ((par->spectral != 0) != p->spectral)
        return refuse(reason, reason_len, par->spectral
                      ? "the step asks for the spectral propagator and the device was not initialized for it"
                      : "the device was initialized for the spectral propagator and the step does not ask for it");
    if (!gGpu.error.empty()) return refuse(reason, reason_len, "WebGPU error: " + gGpu.error);

    const uint32_t n = (uint32_t) p->np;
    const size_t nn = p->nn;

    TrkPar T;
    T.delz = (float) (0.5 * par->dz);
    T.inv_e0 = (float) (1.0 / par->e0);
    T.k1x = (float) par->k1x;
    T.k1y = (float) par->k1y;
    T.kz = (float) par->ku;
    T.cos_t = (float) par->cos_t;
    T.sin_t = (float) par->sin_t;
    T.ax = (float) par->ax;
    T.ay = (float) par->ay;
    T.n = n;
    T.helical = (uint32_t) par->helical;

    const uint64_t ncret = (uint64_t) (-cret_ticks);
    PushPar P;
    P.dz = (float) par->dz;
    P.ks = (float) par->ks;
    P.qres = (float) par->qres;
    P.gam0 = (float) par->gam0;
    P.p0_mc = (float) par->p0_mc;
    P.kx = (float) par->kx;
    P.ky = (float) par->ky;
    P.ax = (float) par->ax;
    P.ay = (float) par->ay;
    P.cos_t = (float) par->cos_t;
    P.sin_t = (float) par->sin_t;
    P.gridmax = (float) par->gridmax;
    P.dgrid = (float) par->dgrid;
    P.aw = (float) par->aw;
    P.qmut = (par->mutate != 0) ? 2.44140625e-4f : 0.0f;
    P.ngrid = (uint32_t) p->ngrid;
    P.npart = (uint32_t) p->npart;
    P.nslice = (uint32_t) p->nslice;
    P.first = (uint32_t) par->first;
    P.nplane = (uint32_t) p->nplane;
    P.n_per = (uint32_t) (par->n_per > 0 ? par->n_per : 1);
    P.ntot = (uint32_t) p->ntot;
    P.n = n;
    P.ncret_lo = (uint32_t) (ncret & 0xffffffffu);
    P.ncret_hi = (uint32_t) (ncret >> 32);
    P.nf = (uint32_t) par->nfield;
    P.npol = (uint32_t) par->npol;
    P.wake = (par->wake != 0) ? 1u : 0u;

    SetPar S;
    memset(&S, 0, sizeof(S));
    for (int m = 0; m < par->nfield; m++) {
        S.f[m][0] = (float) par->harm[m];
        S.f[m][1] = (float) par->rtmp[m];
        S.f[m][2] = (float) par->scl_w[m];
    }
    for (int q = 0; q < 2; q++) {
        S.pol[2*q] = (float) par->pol_re[q];
        S.pol[2*q + 1] = (float) par->pol_im[q];
        S.polc[2*q] = (float) par->pol_re[q];
        S.polc[2*q + 1] = (float) -par->pol_im[q];
    }

    const float dscale = (float) par->dep_scale;
    p->srcScale = par->dep_scale;

    DepPar D;
    D.gridmax = (float) par->gridmax;
    D.dgrid = (float) par->dgrid;
    D.kx = (float) par->kx;
    D.ky = (float) par->ky;
    D.ax = (float) par->ax;
    D.ay = (float) par->ay;
    D.cos_t = (float) par->cos_t;
    D.sin_t = (float) par->sin_t;
    D.gam0 = (float) par->gam0;
    D.dscale = dscale;
    D.gam_floor = (float) par->dep_gam_floor;
    D.ngrid = (uint32_t) p->ngrid;
    D.npart = (uint32_t) p->npart;
    D.nslice = (uint32_t) p->nslice;
    D.first = (uint32_t) par->first;
    D.mutate = (uint32_t) par->mutate;
    D.nplane = (uint32_t) p->nplane;
    D.n = n;
    D.nf = (uint32_t) par->nfield;
    D.n_per = P.n_per;

    // The field's planes are npol times ntot a member and the source's nplane.
    FftPar fwd = {1.0f, 1.0f, 1.0f / dscale, 0.0f, (uint32_t) (p->npol * p->ntot), (uint32_t) p->npol,
                  (uint32_t) p->nplane, (uint32_t) p->ntot, {S.pol[0], S.pol[1], S.pol[2], S.pol[3]}};
    FftPar inv = fwd;
    inv.sgn = -1.0f;
    inv.scale = 1.0f / (float) nn;
    FftPar srcFwd = fwd, srcInv = inv;
    srcFwd.ppm = srcInv.ppm = (uint32_t) p->nplane;
    srcFwd.ntot = srcInv.ntot = (uint32_t) p->nplane;

    // A write lands in queue order, after the steps already submitted and before this one.
    p->flush();
    WGPUQueue q = gGpu.queue;
    T.leading = 0;
    wgpuQueueWriteBuffer(q, p->uTrk[0], 0, &T, sizeof(T));
    T.leading = 1;
    wgpuQueueWriteBuffer(q, p->uTrk[1], 0, &T, sizeof(T));
    wgpuQueueWriteBuffer(q, p->uPush, 0, &P, sizeof(P));
    wgpuQueueWriteBuffer(q, p->uDep, 0, &D, sizeof(D));
    wgpuQueueWriteBuffer(q, p->uSet, 0, &S, sizeof(S));
    wgpuQueueWriteBuffer(q, p->uFwd, 0, &fwd, sizeof(fwd));
    wgpuQueueWriteBuffer(q, p->uInv, 0, &inv, sizeof(inv));
    wgpuQueueWriteBuffer(q, p->uSrcFwd, 0, &srcFwd, sizeof(srcFwd));
    wgpuQueueWriteBuffer(q, p->uSrcInv, 0, &srcInv, sizeof(srcInv));
    if (p->spectral) {
        // The kernel pass: between the forward transverse transform and the inverse, the
        // pass along tau carries the kernel at k0 + kappa.
        TauPar Q = p->tauPar();
        Q.first = (uint32_t) par->first;
        Q.transverse = 1;
        wgpuQueueWriteBuffer(q, p->uTau, 0, &Q, sizeof(Q));
    }

    const uint32_t groups = (n + 255u) / 256u;
    const uint32_t planes = (uint32_t) p->nplanes();
    const uint32_t srcPlanes = (uint32_t) p->nsrc();
    const uint32_t rowG = (uint32_t) (p->ngrid / p->rowsPerTG);
    const uint32_t colG = (uint32_t) (p->ngrid / p->colsPerTG);

    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(gGpu.device, nullptr);
    WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(enc, nullptr);
    dispatch(pass, p->kTrk1, groups);
    dispatch(pass, p->kPush, groups);
    dispatch(pass, p->kTrk0, groups);
    // The averaged deposit fills the first nfield*nslice source planes, so those are
    // the ones cleared. The shader stops at the buffer's end.
    dispatch(pass, p->kZero, (uint32_t) (((size_t) srcPlanes * nn + 255) / 256));
    dispatch(pass, p->kDep, groups);
    if (par->source_filter) {
        // The source is filtered in place before the solve: IFFT(FFT(src) sigmoid) / N^2.
        // The last columns pass scales by 1/N^2 through the inverse's own uniform.
        dispatch(pass, p->kRowFixSrc, rowG, srcPlanes);
        dispatch(pass, p->kColSrc, colG, srcPlanes);
        dispatch(pass, p->kRowMulSrc, rowG, srcPlanes);
        dispatch(pass, p->kColSrcInv, colG, srcPlanes);
    }
    // The solve, per plane: field = IFFT(FFT(field) expK_m) / N^2 + 2 pol_p src_m.
    dispatch(pass, p->kRowField, rowG, planes);
    dispatch(pass, p->kColField, colG, planes);
    if (p->spectral) {
        dispatch(pass, p->kTau, (uint32_t) (nn / (size_t) p->tauB), (uint32_t) (p->nfield * p->npol));
        dispatch(pass, p->kRowFieldInv, rowG, planes);
    } else {
        dispatch(pass, p->kRowMulField, rowG, planes);
    }
    dispatch(pass, par->source_filter ? p->kColAdd : p->kColAddFix, colG, planes);
    wgpuComputePassEncoderEnd(pass);
    wgpuComputePassEncoderRelease(pass);
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, nullptr);
    wgpuQueueSubmit(q, 1, &cb);
    wgpuCommandBufferRelease(cb);
    wgpuCommandEncoderRelease(enc);
    p->submitted();
    p->stale = true;
    return 0;
}

// ---------------- the unaveraged mode ----------------

int luc_dev_unavg_begin (int nsub, char *reason, int reason_len)
{
    Impl *p = gImpl;
    if (p == nullptr) return refuse(reason, reason_len, "device not initialized");
    if (nsub < 1 || nsub > kMaxSub) {
        char msg[160];
        snprintf(msg, sizeof(msg), "the record step holds %d substeps; the device carries 1 to %d",
                 nsub, kMaxSub);
        return refuse(reason, reason_len, msg);
    }
    const size_t nacc = p->nplanes() * kSpontGroups * 8;
    if (p->bSpont == nullptr) {
        p->bSpont = p->storage(nacc);
        p->kUSpont = p->bind(p->kUSpont.pipeline, {{0, p->bSrcI}, {1, p->bSpont}, {2, p->uSpont}});
    }
    if (nsub > p->nsub) {
        p->waitDone();
        if (p->bFQ != nullptr) wgpuBufferRelease(p->bFQ);
        if (p->bCB != nullptr) wgpuBufferRelease(p->bCB);
        p->bFQ = p->storage((size_t) nsub * 8 * 16);
        p->bCB = p->storage((size_t) nsub * p->nslice * 8);
        p->nsub = nsub;
        p->bindUnavg();
    }
    const std::vector<float> zero(nacc / 4, 0.0f);
    wgpuQueueWriteBuffer(gGpu.queue, p->bSpont, 0, zero.data(), nacc);
    return 0;
}

int luc_dev_unavg_step (const luc_dev_unavg_par *par, const float *fq, const float *cbase,
                        char *reason, int reason_len)
{
    Impl *p = gImpl;
    if (p == nullptr) return refuse(reason, reason_len, "device not initialized");
    if (par->nsub < 1 || par->nsub > p->nsub) {
        char msg[160];
        snprintf(msg, sizeof(msg), "the record step holds %d substeps and the buffers carry %d",
                 par->nsub, p->nsub);
        return refuse(reason, reason_len, msg);
    }
    if (!gGpu.error.empty()) return refuse(reason, reason_len, "WebGPU error: " + gGpu.error);

    const uint32_t n = (uint32_t) p->np;
    const size_t nn = p->nn;
    const float dscale = (float) par->dep_scale;
    p->srcScale = par->dep_scale;

    UnavgPar P;
    P.h = (float) (0.5 * par->dsub);
    P.dsub = (float) par->dsub;
    P.ks = (float) par->ks;
    P.ku = (float) par->ku;
    P.aw = (float) par->aw;
    P.cos_t = (float) par->cos_t;
    P.sin_t = (float) par->sin_t;
    P.ax = (float) par->ax;
    P.ay = (float) par->ay;
    P.kxb = (float) par->kxb;
    P.kyb = (float) par->kyb;
    P.kick_bx = (float) par->kick_bx;
    P.kick_by = (float) par->kick_by;
    P.gam0 = (float) par->gam0;
    P.beta0 = (float) par->beta0;
    P.g0inv2 = (float) par->g0inv2;
    P.me = (float) par->m_electron;
    P.gridmax = (float) par->gridmax;
    P.dgrid = (float) par->dgrid;
    P.scl_u = (float) par->scl_u;
    P.dscale = dscale;
    P.u_bound = (float) par->dep_u_bound;
    P.ngrid = (uint32_t) p->ngrid;
    P.npart = (uint32_t) p->npart;
    P.nslice = (uint32_t) p->nslice;
    P.first = (uint32_t) par->first;
    P.helical = (uint32_t) par->helical;
    P.mutate = (uint32_t) par->mutate;
    P.npol = (uint32_t) p->npol;
    P.field_general = (uint32_t) par->field_general;
    P.pstride = (uint32_t) p->ntot;
    P.n = n;

    // The propagator pass maps a plane to its member by the planes a member carries. The
    // first pass needs no map: each plane takes its own source plane at its own index.
    FftPar fwd = {1.0f, 1.0f, 1.0f / dscale, 0.0f, (uint32_t) (p->npol * p->ntot), (uint32_t) p->npol,
                  (uint32_t) p->nplane, (uint32_t) p->ntot, {1.0f, 0.0f, 1.0f, 0.0f}};
    FftPar inv = fwd;
    inv.sgn = -1.0f;
    inv.scale = 1.0f / (float) nn;
    const SpontPar sp = {(uint32_t) nn, (uint32_t) kSpontGroups, 1.0f / dscale, (float) par->spont_fac};

    p->flush();
    WGPUQueue q = gGpu.queue;
    wgpuQueueWriteBuffer(q, p->bFQ, 0, fq, (size_t) par->nsub * 8 * 16);
    wgpuQueueWriteBuffer(q, p->bCB, 0, cbase, (size_t) par->nsub * p->nslice * 8);
    wgpuQueueWriteBuffer(q, p->uFwd, 0, &fwd, sizeof(fwd));
    wgpuQueueWriteBuffer(q, p->uInv, 0, &inv, sizeof(inv));
    wgpuQueueWriteBuffer(q, p->uSpont, 0, &sp, sizeof(sp));

    const uint32_t groups = (n + 255u) / 256u;
    const uint32_t planes = (uint32_t) p->nplanes();
    const uint32_t rowG = (uint32_t) (p->ngrid / p->rowsPerTG);
    const uint32_t colG = (uint32_t) (p->ngrid / p->colsPerTG);

    // One submission a substep: the two half pushes and the kick read this substep's
    // stage factors and rotators through an index in their uniform, and a uniform's
    // write lands in queue order between the submissions around it.
    for (int j = 0; j < par->nsub; j++) {
        P.cb_base = (uint32_t) ((size_t) j * p->nslice);
        for (int half = 0; half < 2; half++) {
            P.fq_base = (uint32_t) (j * 8 + half * 4);
            wgpuQueueWriteBuffer(q, p->uUnavg[half], 0, &P, sizeof(P));
        }
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(gGpu.device, nullptr);
        // The record step's energy baseline: gamma changes only in the kick, so the
        // step's beam-energy change is a difference of two gammas the host forms.
        if (j == 0) wgpuCommandEncoderCopyBufferToBuffer(enc, p->bG, 0, p->bG0, 0, p->np * 4);
        WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(enc, nullptr);
        dispatch(pass, p->kZero, (uint32_t) (((size_t) planes * nn + 255) / 256));
        dispatch(pass, p->kUPush[0], groups);
        dispatch(pass, p->kUKick, groups);
        dispatch(pass, p->kUPush[1], groups);
        dispatch(pass, p->kUSpont, (uint32_t) kSpontGroups, planes);
        // The slice's own source add and diffract:
        // field = IFFT(FFT(field + 2 src) exp(K2 dsub)) / N^2.
        // Under the spectral propagator the passes run on the window's planes of each
        // polarization block alone, and the pad's wait for the remainder pass.
        if (p->spectral) {
            for (size_t k = 0; k < p->kBlock.size(); k += 4) {
                dispatch(pass, p->kBlock[k], rowG, (uint32_t) p->nplane);
                dispatch(pass, p->kBlock[k + 1], colG, (uint32_t) p->nplane);
                dispatch(pass, p->kBlock[k + 2], rowG, (uint32_t) p->nplane);
                dispatch(pass, p->kBlock[k + 3], colG, (uint32_t) p->nplane);
            }
        } else {
            dispatch(pass, p->kRowAddFix, rowG, planes);
            dispatch(pass, p->kColField, colG, planes);
            dispatch(pass, p->kRowMulField, rowG, planes);
            dispatch(pass, p->kColFieldInv, colG, planes);
        }
        wgpuComputePassEncoderEnd(pass);
        wgpuComputePassEncoderRelease(pass);
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, nullptr);
        wgpuQueueSubmit(q, 1, &cb);
        wgpuCommandBufferRelease(cb);
        wgpuCommandEncoderRelease(enc);
        p->submitted();
    }
    p->stale = true;
    return 0;
}

void luc_dev_download_g0 (int is, int n, float *g0)
{
    Impl *p = gImpl;
    if (p == nullptr) return;
    if (p->stale) p->readSlice(is);
    memcpy(g0, &p->hG0[(size_t) is * p->npart], (size_t) n * 4);
}

double luc_dev_unavg_spont (void)
{
    Impl *p = gImpl;
    if (p == nullptr || p->bSpont == nullptr) return 0;
    // FP64 over the partials in index order: every partial was written by one workgroup
    // and by no other.
    const size_t nslot = p->nplanes() * kSpontGroups;
    std::vector<float> a(nslot * 2);
    p->readOne(p->bSpont, 0, nslot * 8, a.data());
    double tot = 0;
    for (size_t i = 0; i < nslot; i++) tot += (double) a[2*i];
    return tot;
}

void luc_dev_sync (void)
{
    if (gImpl != nullptr) gImpl->sync();
}

int luc_dev_wrap_check (int64_t bucket_ticks)
{
    Impl *p = gImpl;
    if (p == nullptr) return 1;
    const int n = 4096;
    std::vector<int64_t> u0(n), u(n);
    for (int i = 0; i < n; i++) {
        const int64_t k = (int64_t) (i % 7) - 3;
        u0[i] = k * bucket_ticks + ((int64_t) i * 2097169) - (int64_t) n;
    }
    wgpuQueueWriteBuffer(gGpu.queue, p->bProbe, 0, u0.data(), (size_t) n * 8);

    auto run = [&](const Kernel &k, int64_t s) {
        const WrapPar w = {(uint32_t) ((uint64_t) s & 0xffffffffu), (uint32_t) ((uint64_t) s >> 32), (uint32_t) n, 0};
        wgpuQueueWriteBuffer(gGpu.queue, p->uWrap, 0, &w, sizeof(w));
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(gGpu.device, nullptr);
        WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(enc, nullptr);
        dispatch(pass, k, (uint32_t) (n / 256));
        wgpuComputePassEncoderEnd(pass);
        wgpuComputePassEncoderRelease(pass);
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, nullptr);
        wgpuQueueSubmit(gGpu.queue, 1, &cb);
        wgpuCommandBufferRelease(cb);
        wgpuCommandEncoderRelease(enc);
        p->submitted();
    };
    std::vector<float> ph0(n), ph1(n);
    run(p->kWPhase, 0);
    p->readOne(p->bPh, 0, (size_t) n * 4, ph0.data());
    run(p->kWShift, bucket_ticks);
    run(p->kWPhase, 0);
    p->readOne(p->bPh, 0, (size_t) n * 4, ph1.data());
    run(p->kWShift, -bucket_ticks);
    p->readOne(p->bProbe, 0, (size_t) n * 8, u.data());

    // Exact assertions: the bucket round trip returns the accumulators bit for bit, and
    // the extracted phase never saw the shift.
    for (int i = 0; i < n; i++) {
        if (u[i] != u0[i]) return 1;
        if (memcmp(&ph0[i], &ph1[i], 4) != 0) return 1;
    }
    return gGpu.error.empty() ? 0 : 1;
}

double luc_dev_seconds (void) { return (gImpl != nullptr) ? gImpl->busy : 0; }
int64_t luc_dev_bytes (void) { return (gImpl != nullptr) ? gImpl->bytes : 0; }

// ---------------- the spectral propagator ----------------

int luc_dev_tau_lines (void) { return (gImpl != nullptr) ? gImpl->tauB : 1; }

void luc_dev_set_tau_kernel (int im, const float *ax)
{
    Impl *p = gImpl;
    if (p == nullptr || !p->spectral) return;
    const size_t n = (size_t) p->ngrid * p->ntot;
    wgpuQueueWriteBuffer(gGpu.queue, p->bAxT, (size_t) im * n * 8, ax, n * 8);
}

int luc_dev_tau_slip (const luc_dev_slip_par *sp, char *reason, int reason_len)
{
    Impl *p = gImpl;
    if (p == nullptr) return refuse(reason, reason_len, "device not initialized");
    if (!p->spectral) return refuse(reason, reason_len, "the device was not initialized for the spectral propagator");
    if (sp->slot < 0 || sp->slot >= LUC_DEV_BANK_SLOTS) {
        char msg[128];
        snprintf(msg, sizeof(msg), "bank slot %d is outside the %d the device holds", sp->slot, LUC_DEV_BANK_SLOTS);
        return refuse(reason, reason_len, msg);
    }
    TauPar Q = p->tauPar();
    Q.s_a = (float) sp->s_a;
    Q.s_b = (float) sp->s_b;
    Q.n_cross = (uint32_t) (sp->n_cross > 0 ? 1 : 0);
    Q.slot = (uint32_t) sp->slot;
    Q.sponge = (uint32_t) (p->nsponge > 0 ? 1 : 0);
    p->flush();
    wgpuQueueWriteBuffer(gGpu.queue, p->uTau, 0, &Q, sizeof(Q));
    p->submit([&](WGPUComputePassEncoder pass) {
        dispatch(pass, p->kTau, (uint32_t) (p->nn / (size_t) p->tauB), (uint32_t) (p->nfield * p->npol));
    });
    return 0;
}

void luc_dev_download_bank (int im, int ip, int slot, float *e)
{
    Impl *p = gImpl;
    if (p == nullptr || p->bBank == nullptr) return;
    const size_t blk = ((size_t) im * p->npol + ip) * LUC_DEV_BANK_SLOTS + (size_t) slot;
    p->readOne(p->bBank, blk * p->nn * 8, p->nn * 8, e);
}

int luc_dev_unavg_remainder (int first, char *reason, int reason_len)
{
    Impl *p = gImpl;
    if (p == nullptr) return refuse(reason, reason_len, "device not initialized");
    if (!p->spectral) return refuse(reason, reason_len, "no transform along tau was planned for this run");
    const size_t nn = p->nn;
    FftPar fwd = {1.0f, 1.0f, 1.0f, 0.0f, (uint32_t) (p->npol * p->ntot), (uint32_t) p->npol,
                  (uint32_t) p->nplane, (uint32_t) p->ntot, {1.0f, 0.0f, 1.0f, 0.0f}};
    FftPar inv = fwd;
    inv.sgn = -1.0f;
    inv.scale = 1.0f / (float) nn;
    TauPar Q = p->tauPar();
    Q.first = (uint32_t) first;
    Q.transverse = 1;
    p->flush();
    wgpuQueueWriteBuffer(gGpu.queue, p->uFwd, 0, &fwd, sizeof(fwd));
    wgpuQueueWriteBuffer(gGpu.queue, p->uInv, 0, &inv, sizeof(inv));
    wgpuQueueWriteBuffer(gGpu.queue, p->uTau, 0, &Q, sizeof(Q));
    const uint32_t planes = (uint32_t) p->nplanes();
    const uint32_t rowG = (uint32_t) (p->ngrid / p->rowsPerTG);
    const uint32_t colG = (uint32_t) (p->ngrid / p->colsPerTG);
    // The forward transverse transform of every plane, the pass along tau with the
    // remainder's factors, and the inverse transverse transform with nothing added.
    p->submit([&](WGPUComputePassEncoder pass) {
        dispatch(pass, p->kRowField, rowG, planes);
        dispatch(pass, p->kColField, colG, planes);
        dispatch(pass, p->kTau, (uint32_t) (nn / (size_t) p->tauB), (uint32_t) (p->nfield * p->npol));
        dispatch(pass, p->kRowFieldInv, rowG, planes);
        dispatch(pass, p->kColFieldInv, colG, planes);
    });
    return 0;
}

int luc_dev_field_energy_mark (int which, char *reason, int reason_len)
{
    Impl *p = gImpl;
    if (p == nullptr || p->bUE == nullptr) return refuse(reason, reason_len, "no energy slots were allocated for this run");
    if (which < 0 || which > 1) return refuse(reason, reason_len, "the energy mark is 0 or 1");
    const uint32_t planes = (uint32_t) p->nplanes();
    const EnergyPar E = {(uint32_t) p->nn, (uint32_t) kSpontGroups, (uint32_t) which * planes * kSpontGroups, 0};
    p->flush();
    wgpuQueueWriteBuffer(gGpu.queue, p->uUE, 0, &E, sizeof(E));
    const bool was = p->stale;
    p->submit([&](WGPUComputePassEncoder pass) { dispatch(pass, p->kUE, (uint32_t) kSpontGroups, planes); });
    p->stale = was;   // the mark reads the field and changes nothing the host copies
    return 0;
}

void luc_dev_field_energy (int which, double *u_window, double *u_pad)
{
    Impl *p = gImpl;
    *u_window = 0;
    *u_pad = 0;
    if (p == nullptr || p->bUE == nullptr || which < 0 || which > 1) return;
    const size_t planes = p->nplanes();
    std::vector<float> a(planes * kSpontGroups);
    p->readOne(p->bUE, (size_t) which * planes * kSpontGroups * 4, a.size() * 4, a.data());
    // FP64 over the partials in index order, the window's planes and the pad's apart.
    for (size_t j = 0; j < planes; j++) {
        double tot = 0;
        for (int g = 0; g < kSpontGroups; g++) tot += (double) a[j * kSpontGroups + g];
        if ((int) (j % (size_t) p->ntot) < p->nplane) *u_window += tot;
        else *u_pad += tot;
    }
}

// ---------------- what the backend does not carry ----------------

int luc_dev_timing (int on, char *reason, int reason_len)
{
    if (on == 0) return 0;
    return refuse(reason, reason_len, "the WebGPU backend does not time its passes");
}
int luc_dev_pass_seconds (double *sec, int64_t *count, int n)
{
    for (int i = 0; i < n; i++) { sec[i] = 0;  count[i] = 0; }
    return 0;
}

}   // extern "C"
