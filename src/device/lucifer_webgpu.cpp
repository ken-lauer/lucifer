// A WebGPU implementation of the device seam (lucifer_device.h), written against the
// standard webgpu.h: it builds natively with Dawn and for the browser with Emscripten's
// emdawnwebgpu port, where a wait on the device suspends the WebAssembly stack (JSPI).
//
// It carries the averaged step under the slices propagator: the field set (harmonic
// members, or two polarization planes), the chamber wake and the source filter, one
// plane a slice. What else the Metal backend carries is refused with a reason: the
// spectral propagator, the unaveraged mode and per-pass timing.
//
// The kernels are lucifer_metal.mm's, transcribed to WGSL: trk_half, push, zero_src,
// deposit and the four-pass transform, with the same shapes. Three things differ from
// that file, and they are what a reader should check first.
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
@group(0) @binding(0) var<storage, read_write> X: array<f32>;
@group(0) @binding(1) var<storage, read_write> PX: array<f32>;
@group(0) @binding(2) var<storage, read_write> Y: array<f32>;
@group(0) @binding(3) var<storage, read_write> PY: array<f32>;
@group(0) @binding(4) var<storage, read> G: array<f32>;
@group(0) @binding(5) var<uniform> P: TrkPar;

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
  var x = X[gid];
  var px = PX[gid];
  var y = Y[gid];
  var py = PY[gid];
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
  X[gid] = x;  PX[gid] = px;
  Y[gid] = y;  PY[gid] = py;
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
}
@group(0) @binding(0) var<storage, read_write> G: array<f32>;
@group(0) @binding(1) var<storage, read_write> U: array<u32>;
@group(0) @binding(2) var<storage, read> X: array<f32>;
@group(0) @binding(3) var<storage, read> Y: array<f32>;
@group(0) @binding(4) var<storage, read> PX: array<f32>;
@group(0) @binding(5) var<storage, read> PY: array<f32>;
@group(0) @binding(6) var<storage, read> F: array<vec2f>;
// The rotators, member-major over slices, and after them the chamber wake's decrement of
// gamma a slice in the x of one more entry each. The wake rides here so that the push
// binds eight storage buffers, the number WebGPU promises.
@group(0) @binding(7) var<storage, read> BASE: array<vec2f>;
@group(0) @binding(8) var<uniform> P: PushPar;
@group(0) @binding(9) var<uniform> S: SetPar;

struct Acc { gg: f32, pp: f32 }
alias RP = array<vec2f, 9>;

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

fn gather4(b: u32, wx: f32, wy: f32) -> vec2f {
  return F[b] * (wx * wy)
       + F[b + 1u] * ((1.0 - wx) * wy)
       + F[b + P.ngrid] * (wx * (1.0 - wy))
       + F[b + P.ngrid + 1u] * ((1.0 - wx) * (1.0 - wy));
}

@compute @workgroup_size(256)
fn push(@builtin(global_invocation_id) id: vec3u) {
  let gid = id.x;
  if (gid >= P.n) { return; }
  let is = gid / P.npart;
  let x = X[gid];
  let y = Y[gid];
  let px = PX[gid];
  let py = PY[gid];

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
      let fs = (is + P.first) % P.nplane;
      let nn = P.ngrid * P.ngrid;
      let cell = u32(jy) * P.ngrid + u32(jx);
      for (var m = 0u; m < P.nf; m++) {
        // Two live planes couple as conj(pol).E. One plane takes the field untouched.
        var c = gather4((m * P.npol * P.nplane + fs) * nn + cell, wx, wy);
        if (P.npol == 2u) {
          let c1 = gather4(((m * 2u + 1u) * P.nplane + fs) * nn + cell, wx, wy);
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
}
@group(0) @binding(0) var<storage, read_write> S: array<atomic<u32>>;
@group(0) @binding(1) var<storage, read> X: array<f32>;
@group(0) @binding(2) var<storage, read> Y: array<f32>;
@group(0) @binding(3) var<storage, read> G: array<f32>;
@group(0) @binding(4) var<storage, read> U: array<u32>;
@group(0) @binding(5) var<storage, read> W: array<f32>;
@group(0) @binding(6) var<storage, read> BASE: array<vec2f>;
@group(0) @binding(7) var<uniform> P: DepPar;
@group(0) @binding(8) var<storage, read_write> FAULT: array<atomic<u32>>;
@group(0) @binding(9) var<uniform> SP: SetPar;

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
  let x = X[gid];
  let y = Y[gid];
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

  let fs = (is + P.first) % P.nplane;
  let cell = u32(jy) * P.ngrid + u32(jx);
  // Every member is written from the one particle at its own phase h*theta and scale,
  // into its own source plane.
  for (var m = 0u; m < P.nf; m++) {
    let ppart = sq * SP.f[m].scl * W[gid] / gam;
    let dm = SP.f[m].h * d;
    let b = BASE[m * P.nslice + is];
    let cp = cmul(vec2f(-b.y, b.x), vec2f(cos(dm), -sin(dm))) * ppart;
    scatter4((m * P.nplane + fs) * P.ngrid * P.ngrid + cell, wx, wy, cp);
  }
}
)WGSL";

// The transform, lucifer_metal.mm's four-step Cooley-Tukey N = REGS x LANES with the
// shapes written in as constants. The register arrays are 32 long for every shape, since
// a WGSL function takes a pointer to one array type.
const char *kFft = R"WGSL(
alias A32 = array<vec2f, 32>;

// ppm is the planes of D a member has, npol times nplane for the field and nplane for
// the source, which is per member. pol is the polarization pair the field add writes.
struct FftPar { sgn: f32, scale: f32, sinv: f32, pad: f32, ppm: u32, npol: u32, nplane: u32, pad2: u32, pol: vec4f }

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
  let is = (plane % FP.ppm) % FP.nplane;
  return (m * FP.nplane + is) * NG * NG;
}
fn src_pol(plane: u32, v: vec2f) -> vec2f {
  if (FP.npol != 2u) { return v; }
  if ((plane % FP.ppm) / FP.nplane == 0u) { return cmul(FP.pol.xy, v); }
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
  var a: A32;
  for (var n1 = 0u; n1 < REGS; n1++) { a[n1] = D[b + (LANES * n1 + lane) * NG]; }
  fftN(&a, c * NG, lane, FP.sgn);
  for (var cc = 0u; cc < CHUNK; cc++) {
    for (var j = 0u; j < LANES; j++) {
      let q = outk(lane, cc, j) * NG;
      D[b + q] = a[cc * LANES + j] * FP.scale + 2.0 * src_pol(tg.y, SRC[sb + q]);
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
  var a: A32;
  for (var n1 = 0u; n1 < REGS; n1++) { a[n1] = D[b + (LANES * n1 + lane) * NG]; }
  fftN(&a, c * NG, lane, FP.sgn);
  for (var cc = 0u; cc < CHUNK; cc++) {
    for (var j = 0u; j < LANES; j++) {
      let q = outk(lane, cc, j) * NG;
      D[b + q] = a[cc * LANES + j] * FP.scale + 2.0 * src_pol(tg.y, dec_fixed(sb + q));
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
    uint32_t ngrid, npart, nslice, first, nplane, n, ncret_lo, ncret_hi, nf, npol, wake;
};
struct DepPar {
    float gridmax, dgrid, kx, ky, ax, ay, cos_t, sin_t, gam0, dscale, gam_floor;
    uint32_t ngrid, npart, nslice, first, mutate, nplane, n, nf;
};
struct SetPar {
    float f[LUC_DEV_MAX_FIELD][4];   // h, rtmp, scl, pad
    float polc[4], pol[4];
};
struct FftPar {
    float sgn, scale, sinv, pad;
    uint32_t ppm, npol, nplane, pad2;
    float pol[4];
};
struct WrapPar { uint32_t lo, hi, n, pad; };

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

    bool wait (WGPUFuture f)
    {
        WGPUFutureWaitInfo info {f, 0};
        return wgpuInstanceWaitAny(instance, 1, &info, UINT64_MAX) == WGPUWaitStatus_Success;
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
        return true;
    }
};

Gpu gGpu;

double now ()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Bound { uint32_t binding; WGPUBuffer buffer; };

struct Kernel {
    WGPUComputePipeline pipeline {nullptr};
    WGPUBindGroup group {nullptr};
};

struct Impl {
    int nslice {0}, npart {0}, ngrid {0}, nfield {1}, npol {1};
    int lanes {0}, regs {0}, rowsPerTG {0}, colsPerTG {0};
    size_t np {0}, nn {0};

    // The member-major set, lucifer_metal.mm's arithmetic: a plane is one slice of one
    // member's one polarization, and the source is one plane a slice of one member.
    size_t plane (int im, int ip, int is) const { return ((size_t) im * npol + ip) * nslice + is; }
    size_t nplanes () const { return (size_t) nfield * npol * nslice; }
    size_t nsrc () const { return (size_t) nfield * nslice; }

    WGPUBuffer bX {}, bPX {}, bY {}, bPY {}, bG {}, bU {}, bW {};
    WGPUBuffer bField {}, bSrc {}, bSrcI {}, bExpK {}, bSig {}, bTw {}, bBase {}, bBaseDep {};
    WGPUBuffer bProbe {}, bPh {}, bFault {}, bStage {};
    WGPUBuffer uTrk[2] {}, uPush {}, uDep {}, uSet {}, uFwd {}, uInv {}, uSrcFwd {}, uSrcInv {}, uWrap {};

    // The host's copy of what a transfer touches (the header comment's second point).
    std::vector<float> hX, hPX, hY, hPY, hG, hW, hField, hExpK, hSig, hBase, hBaseDep;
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
            e.size = WGPU_WHOLE_SIZE;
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
        bX = storage(np * 4);  bPX = storage(np * 4);
        bY = storage(np * 4);  bPY = storage(np * 4);
        bG = storage(np * 4);  bU = storage(np * 8);  bW = storage(np * 4);
        hX.assign(np, 0.0f);  hPX.assign(np, 0.0f);  hY.assign(np, 0.0f);  hPY.assign(np, 0.0f);
        hG.assign(np, 0.0f);  hW.assign(np, 0.0f);  hU.assign(np, 0);
        dirtySlice.assign((size_t) nslice, 0);
        // One buffer the whole readback lands in: the particles, the field, the fault.
        const size_t stage = np * (6 * 4 + 8) + nplanes() * nn * 8 + 4;
        bStage = alloc(stage, WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst);
    }

    void bindParticles ()
    {
        kTrk0 = bind(kTrk0.pipeline, {{0, bX}, {1, bPX}, {2, bY}, {3, bPY}, {4, bG}, {5, uTrk[0]}});
        kTrk1 = bind(kTrk1.pipeline, {{0, bX}, {1, bPX}, {2, bY}, {3, bPY}, {4, bG}, {5, uTrk[1]}});
        kPush = bind(kPush.pipeline, {{0, bG}, {1, bU}, {2, bX}, {3, bY}, {4, bPX}, {5, bPY},
                                      {6, bField}, {7, bBase}, {8, uPush}, {9, uSet}});
        kDep = bind(kDep.pipeline, {{0, bSrcI}, {1, bX}, {2, bY}, {3, bG}, {4, bU}, {5, bW},
                                    {6, bBaseDep}, {7, uDep}, {8, bFault}, {9, uSet}});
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
            wgpuQueueWriteBuffer(q, bX, o * 4, &hX[o], nb);
            wgpuQueueWriteBuffer(q, bPX, o * 4, &hPX[o], nb);
            wgpuQueueWriteBuffer(q, bY, o * 4, &hY[o], nb);
            wgpuQueueWriteBuffer(q, bPY, o * 4, &hPY[o], nb);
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
        read(bStage, {{bX, 0, np * 4, hX.data()}, {bPX, 0, np * 4, hPX.data()},
                      {bY, 0, np * 4, hY.data()}, {bPY, 0, np * 4, hPY.data()},
                      {bG, 0, np * 4, hG.data()}, {bU, 0, np * 8, hU.data()},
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
        read(bStage, {{bX, o * 4, nb, &hX[o]}, {bPX, o * 4, nb, &hPX[o]},
                      {bY, o * 4, nb, &hY[o]}, {bPY, o * 4, nb, &hPY[o]},
                      {bG, o * 4, nb, &hG[o]}, {bU, o * 8, nb * 2, &hU[o]}});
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
        for (WGPUBuffer b : {bX, bPX, bY, bPY, bG, bU, bW, bStage}) if (b != nullptr) wgpuBufferRelease(b);
    }

    ~Impl ()
    {
        releaseParticles();
        for (WGPUBuffer b : {bField, bSrc, bSrcI, bExpK, bSig, bTw, bBase, bBaseDep, bProbe, bPh, bFault,
                             uTrk[0], uTrk[1], uPush, uDep, uSet, uFwd, uInv, uSrcFwd, uSrcInv, uWrap})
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

const char *kCovers = "the WebGPU backend carries the averaged step under the slices propagator, one "
                      "plane a slice";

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
    if (spectral != 0 || nplane != nslice) {
        char msg[256];
        snprintf(msg, sizeof(msg), "%s (asked: %d record planes for %d slices%s)",
                 kCovers, nplane, nslice, spectral ? ", the spectral propagator" : "");
        return refuse(reason, reason_len, msg);
    }
    (void) nfree;  (void) nsponge;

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
    p->nn = (size_t) ngrid * ngrid;
    const size_t nn = p->nn;
    if (p->nplanes() * nn * 16 > gGpu.limits.maxStorageBufferBindingSize ||
        (size_t) nslice * npart > (size_t) 65535 * 256) {
        delete p;
        return refuse(reason, reason_len, "the record is larger than one WebGPU buffer binding or dispatch");
    }

    p->bField = p->storage(p->nplanes() * nn * 8);
    p->bSrc = p->storage(p->nsrc() * nn * 8);
    p->bSrcI = p->storage(p->nsrc() * nn * 16);
    p->bExpK = p->storage((size_t) nfield * nn * 8);
    p->bSig = p->storage((size_t) nfield * nn * 8);
    p->bTw = p->storage((size_t) ngrid * 8);
    // The rotators, and after the push's the wake's decrement a slice (kPush).
    p->bBase = p->storage((p->nsrc() + (size_t) nslice) * 8);
    p->bBaseDep = p->storage(p->nsrc() * 8);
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
    p->hField.assign(p->nplanes() * nn * 2, 0.0f);
    p->hExpK.assign((size_t) nfield * nn * 2, 0.0f);
    p->hSig.assign((size_t) nfield * nn * 2, 0.0f);
    p->hBase.assign((p->nsrc() + (size_t) nslice) * 2, 0.0f);
    p->hBaseDep.assign(p->nsrc() * 2, 0.0f);
    p->dirtyPlane.assign(p->nplanes(), 0);
    p->allocParticles();

    // The twiddle table, W_N = e^{-2 pi i m / N}, FP64 host trig rounded once.
    std::vector<float> tw((size_t) ngrid * 2);
    for (int m = 0; m < ngrid; m++) {
        const double a = -2.0 * M_PI * m / ngrid;
        tw[2*m] = (float) cos(a);
        tw[2*m + 1] = (float) sin(a);
    }
    wgpuQueueWriteBuffer(gGpu.queue, p->bTw, 0, tw.data(), tw.size() * 4);

    char shape[512];
    snprintf(shape, sizeof(shape),
             "const NG: u32 = %du;\nconst LANES: u32 = %du;\nconst REGS: u32 = %du;\n"
             "const CHUNK: u32 = %du;\nconst RF_ROWS: u32 = %du;\nconst CC_COLS: u32 = %du;\n"
             "const SH_N: u32 = %du;\nconst ROW_T: u32 = %du;\nconst COL_T: u32 = %du;\n",
             ngrid, p->lanes, p->regs, p->regs / p->lanes, p->rowsPerTG, p->colsPerTG,
             std::max(p->rowsPerTG, p->colsPerTG) * ngrid, p->rowsPerTG * p->lanes, p->colsPerTG * p->lanes);
    std::string fft = std::string(shape) + kCommon + kFft;
    auto replace = [&](const std::string &from, const std::string &to) {
        for (size_t at = 0; (at = fft.find(from, at)) != std::string::npos; at += to.size())
            fft.replace(at, from.size(), to);
    };
    replace("DFT_REGS", "dft" + std::to_string(p->regs));
    replace("DFT_LANES", "dft" + std::to_string(p->lanes));
    replace("PERM_REGS", "perm" + std::to_string(p->regs));
    replace("PERM_LANES", "perm" + std::to_string(p->lanes));

    gGpu.error.clear();
    const std::string common = kCommon;
    WGPUComputePipeline trk = p->pipeline(common + kTrk, "trk_half");
    p->kTrk0.pipeline = trk;
    p->kTrk1.pipeline = trk;
    p->kPush.pipeline = p->pipeline(common + kPush, "push");
    p->kDep.pipeline = p->pipeline(common + kDep, "deposit");
    p->kZero = p->bind(p->pipeline(kZero, "zero_src"), {{0, p->bSrcI}});
    WGPUComputePipeline rows = p->pipeline(fft, "fft_rows");
    WGPUComputePipeline rowsFix = p->pipeline(fft, "fft_rows_fix");
    WGPUComputePipeline rowsMul = p->pipeline(fft, "fft_rows_mul");
    WGPUComputePipeline cols = p->pipeline(fft, "fft_cols");
    WGPUComputePipeline colsAdd = p->pipeline(fft, "fft_cols_add");
    WGPUComputePipeline colsAddFix = p->pipeline(fft, "fft_cols_add_fix");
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
    p->kRowMulField = p->bind(rowsMul, {{0, p->bField}, {1, p->bTw}, {2, p->uInv}, {4, p->bExpK}});
    p->kColAdd = p->bind(colsAdd, {{0, p->bField}, {1, p->bTw}, {2, p->uInv}, {5, p->bSrc}});
    p->kColAddFix = p->bind(colsAddFix, {{0, p->bField}, {1, p->bTw}, {2, p->uInv}, {3, p->bSrcI}});
    p->kRowFixSrc = p->bind(rowsFix, {{0, p->bSrc}, {1, p->bTw}, {2, p->uSrcFwd}, {3, p->bSrcI}});
    p->kColSrc = p->bind(cols, {{0, p->bSrc}, {1, p->bTw}, {2, p->uSrcFwd}});
    p->kRowMulSrc = p->bind(rowsMul, {{0, p->bSrc}, {1, p->bTw}, {2, p->uSrcInv}, {4, p->bSig}});
    p->kColSrcInv = p->bind(cols, {{0, p->bSrc}, {1, p->bTw}, {2, p->uSrcInv}});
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
    memcpy(&p->hX[o], x, nb);
    memcpy(&p->hPX[o], px, nb);
    memcpy(&p->hY[o], y, nb);
    memcpy(&p->hPY[o], py, nb);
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
    memcpy(x, &p->hX[o], nb);
    memcpy(px, &p->hPX[o], nb);
    memcpy(y, &p->hY[o], nb);
    memcpy(py, &p->hPY[o], nb);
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
    p->readOne(p->bSrcI, ((size_t) im * p->nslice + is) * nn * 16, nn * 16, w.data());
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
    memcpy(p->hBase.data(), base, p->nsrc() * 8);
    memcpy(p->hBaseDep.data(), base_dep, p->nsrc() * 8);
    p->dirtyBase = true;
}

void luc_dev_set_wake (const float *dg)
{
    Impl *p = gImpl;
    if (p == nullptr) return;
    for (int is = 0; is < p->nslice; is++) p->hBase[(p->nsrc() + is) * 2] = dg[is];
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
    if (par->spectral != 0 || par->n_per > 1) return refuse(reason, reason_len, kCovers);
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
    P.nplane = (uint32_t) p->nslice;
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
    D.nplane = (uint32_t) p->nslice;
    D.n = n;
    D.nf = (uint32_t) par->nfield;

    // The field's planes are npol times nslice a member and the source's nslice.
    FftPar fwd = {1.0f, 1.0f, 1.0f / dscale, 0.0f, (uint32_t) (p->npol * p->nslice), (uint32_t) p->npol,
                  (uint32_t) p->nslice, 0, {S.pol[0], S.pol[1], S.pol[2], S.pol[3]}};
    FftPar inv = fwd;
    inv.sgn = -1.0f;
    inv.scale = 1.0f / (float) nn;
    FftPar srcFwd = fwd, srcInv = inv;
    srcFwd.ppm = srcInv.ppm = (uint32_t) p->nslice;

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
    dispatch(pass, p->kRowMulField, rowG, planes);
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
int luc_dev_tau_lines (void) { return 1; }

// ---------------- what the backend does not carry ----------------

void luc_dev_set_tau_kernel (int im, const float *ax) { (void) im;  (void) ax; }
void luc_dev_download_bank (int im, int ip, int slot, float *e) { (void) im;  (void) ip;  (void) slot;  (void) e; }
void luc_dev_download_g0 (int is, int n, float *g0) { (void) is;  (void) n;  (void) g0; }
void luc_dev_field_energy (int which, double *u_window, double *u_pad)
{
    (void) which;
    *u_window = 0;
    *u_pad = 0;
}
double luc_dev_unavg_spont (void) { return 0; }

int luc_dev_tau_slip (const luc_dev_slip_par *sp, char *reason, int reason_len)
{
    (void) sp;
    return refuse(reason, reason_len, kCovers);
}
int luc_dev_unavg_begin (int nsub, char *reason, int reason_len)
{
    (void) nsub;
    return refuse(reason, reason_len, kCovers);
}
int luc_dev_unavg_step (const luc_dev_unavg_par *par, const float *fq, const float *cbase,
                        char *reason, int reason_len)
{
    (void) par;  (void) fq;  (void) cbase;
    return refuse(reason, reason_len, kCovers);
}
int luc_dev_unavg_remainder (int first, char *reason, int reason_len)
{
    (void) first;
    return refuse(reason, reason_len, kCovers);
}
int luc_dev_field_energy_mark (int which, char *reason, int reason_len)
{
    (void) which;
    return refuse(reason, reason_len, kCovers);
}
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
