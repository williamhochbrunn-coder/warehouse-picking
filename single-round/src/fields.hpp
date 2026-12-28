// Detour fields. For one route and every shelf of its zone:
//   F = the least detour (half units) for adding a stop there, E = the leg of the route where it goes in.
// Shelves are stored in two blocks, y>0 first, so that each block needs only one form of the distance.
#pragma once
#include "base.hpp"
#if defined(__ARM_NEON)
#include <arm_neon.h>
typedef uint8x16_t V;
inline V load(const u8 *p) { return vld1q_u8(p); }
inline void store(u8 *p, V v) { vst1q_u8(p, v); }
inline V all(int x) { return vdupq_n_u8(u8(x)); }
inline V add(V a, V b) { return vaddq_u8(a, b); }
inline V sub(V a, V b) { return vsubq_u8(a, b); }
inline V vmin(V a, V b) { return vminq_u8(a, b); }
inline V vabd(V a, V b) { return vabdq_u8(a, b); }
inline V havg(V a, V b) { return vhaddq_u8(a, b); }           // floor((a+b)/2)
inline V eq(V a, V b) { return vceqq_u8(a, b); }
inline V gt(V a, V b) { return vcgtq_u8(a, b); }
inline V pick(V m, V a, V b) { return vbslq_u8(m, a, b); }    // m ? a : b
inline V vor(V a, V b) { return vorrq_u8(a, b); }
inline V vand(V a, V b) { return vandq_u8(a, b); }
inline u64 lanes(V m) { return vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(m), 4)), 0); }   // four bits for each byte of a mask
#else
typedef u8 V __attribute__((ext_vector_type(16)));
inline V load(const u8 *p) { V v; memcpy(&v, p, 16); return v; }
inline void store(u8 *p, V v) { memcpy(p, &v, 16); }
inline V all(int x) { return V(u8(x)); }
inline V add(V a, V b) { return a + b; }
inline V sub(V a, V b) { return a - b; }
inline V vmin(V a, V b) { return __builtin_elementwise_min(a, b); }
inline V vabd(V a, V b) { return __builtin_elementwise_max(a, b) - __builtin_elementwise_min(a, b); }
inline V havg(V a, V b) { return (a & b) + ((a ^ b) >> u8(1)); }
inline V eq(V a, V b) { return __builtin_convertvector(a == b, V); }
inline V gt(V a, V b) { return __builtin_convertvector(a > b, V); }
inline V pick(V m, V a, V b) { return (m & a) | (~m & b); }
inline V vor(V a, V b) { return a | b; }
inline V vand(V a, V b) { return a & b; }
inline u64 lanes(V m) { u64 d = 0; for (int i = 0; i < 16; i++) if (m[i]) d |= 15ull << (4 * i); return d; }
#endif

template <bool same> inline V vleg(V px, V py, V sx, V sy) {
    V dx = vabd(px, sx), s = add(py, sy);
    if constexpr (!same) return add(dx, s);
    else return add(dx, pick(eq(dx, all(0)), vabd(py, sy), vmin(s, sub(all(100), s))));
}

// A stop goes in between p and q on leg i.
template <bool A, bool B, bool C>
inline void grow_block(const u8 *__restrict sx, const u8 *__restrict sy, int n, const u8 *__restrict F, const u8 *__restrict E,
                       u8 *__restrict G, u8 *__restrict H, Stop p, Stop c, Stop q, int i, int pc, int cq) {
    V px = all(p.x), py = all(p.y), cx = all(c.x), cy = all(c.y), qx = all(q.x), qy = all(q.y);
    V a2 = all(pc / 2), b2 = all(cq / 2), vi = all(i);
    for (int k = 0; k < n; k += 16) {
        V x = load(sx + k), y = load(sy + k), f = load(F + k), e = load(E + k);
        V dp = vleg<A>(px, py, x, y), dc = vleg<B>(cx, cy, x, y), dq = vleg<C>(qx, qy, x, y);
        V a = sub(havg(dp, dc), a2), b = sub(havg(dc, dq), b2);
        V m = vmin(a, b);
        V side = add(vi, sub(all(0), gt(a, b)));                               // gt gives 255 = -1, so this adds 1
        V old = vor(f, eq(e, vi));                                             // legs that are gone count as 255
        V better = gt(old, m);
        store(G + k, vmin(old, m));
        store(H + k, pick(better, side, sub(e, gt(e, vi))));                   // later legs move up by one
    }
}
// The stop between p and q goes; legs i and i+1 become leg i.
template <bool A, bool C>
inline void shrink_block(const u8 *__restrict sx, const u8 *__restrict sy, int n, const u8 *__restrict F, const u8 *__restrict E,
                         u8 *__restrict G, u8 *__restrict H, Stop p, Stop q, int i, int pq) {
    V px = all(p.x), py = all(p.y), qx = all(q.x), qy = all(q.y), h = all(pq / 2), vi = all(i), vj = all(i + 1);
    for (int k = 0; k < n; k += 16) {
        V x = load(sx + k), y = load(sy + k), f = load(F + k), e = load(E + k);
        V m = sub(havg(vleg<A>(px, py, x, y), vleg<C>(qx, qy, x, y)), h);
        V old = vor(f, vor(eq(e, vi), eq(e, vj)));
        V better = gt(old, m);
        store(G + k, vmin(old, m));
        store(H + k, pick(better, vi, add(e, gt(e, vi))));
    }
}
typedef void (*GrowFn)(const u8 *, const u8 *, int, const u8 *, const u8 *, u8 *, u8 *, Stop, Stop, Stop, int, int, int);
typedef void (*ShrinkFn)(const u8 *, const u8 *, int, const u8 *, const u8 *, u8 *, u8 *, Stop, Stop, int, int);
inline const GrowFn grow_fn[8] = {grow_block<0,0,0>, grow_block<0,0,1>, grow_block<0,1,0>, grow_block<0,1,1>,
                                  grow_block<1,0,0>, grow_block<1,0,1>, grow_block<1,1,0>, grow_block<1,1,1>};
inline const ShrinkFn shrink_fn[4] = {shrink_block<0,0>, shrink_block<0,1>, shrink_block<1,0>, shrink_block<1,1>};

// The same with both halves mixed, for small sets.
struct At { V x, y, up; explicit At(Stop p) : x(all(p.x)), y(all(p.y)), up(all(p.up)) {} };
inline V vleg_mixed(const At &p, V sx, V sy, V su) {
    V dx = vabd(p.x, sx), s = add(p.y, sy);
    return add(dx, pick(eq(p.up, su), pick(eq(dx, all(0)), vabd(p.y, sy), vmin(s, sub(all(100), s))), s));
}
inline void grow_mixed(const Zone &z, const u8 *__restrict F, const u8 *__restrict E, u8 *__restrict G, u8 *__restrict H, Stop p, Stop c, Stop q, int i, int pc, int cq) {
    At P(p), C(c), Q(q); V a2 = all(pc / 2), b2 = all(cq / 2), vi = all(i);
    for (int k = 0; k < z.pu; k += 16) {
        V x = load(z.x + k), y = load(z.y + k), u = load(z.up + k), f = load(F + k), e = load(E + k);
        V dc = vleg_mixed(C, x, y, u), a = sub(havg(vleg_mixed(P, x, y, u), dc), a2), b = sub(havg(dc, vleg_mixed(Q, x, y, u)), b2);
        V m = vmin(a, b), side = add(vi, sub(all(0), gt(a, b))), old = vor(f, eq(e, vi)), better = gt(old, m);
        store(G + k, vmin(old, m)); store(H + k, pick(better, side, sub(e, gt(e, vi))));
    }
}
inline void shrink_mixed(const Zone &z, const u8 *__restrict F, const u8 *__restrict E, u8 *__restrict G, u8 *__restrict H, Stop p, Stop q, int i, int pq) {
    At P(p), Q(q); V h = all(pq / 2), vi = all(i), vj = all(i + 1);
    for (int k = 0; k < z.pu; k += 16) {
        V x = load(z.x + k), y = load(z.y + k), u = load(z.up + k), f = load(F + k), e = load(E + k);
        V m = sub(havg(vleg_mixed(P, x, y, u), vleg_mixed(Q, x, y, u)), h), old = vor(f, vor(eq(e, vi), eq(e, vj))), better = gt(old, m);
        store(G + k, vmin(old, m)); store(H + k, pick(better, vi, add(e, gt(e, vi))));
    }
}
inline void full_mixed(const Zone &z, const Stop *s, int n, u8 *__restrict G, u8 *__restrict H) {
    for (int k = 0; k < z.pu; k += 16) {
        V x = load(z.x + k), y = load(z.y + k), u = load(z.up + k), home = load(z.home + k), prev = home, f = all(255), e = all(0);
        for (int i = 0; i <= n; i++) {
            V next = i < n ? vleg_mixed(At(s[i + 1]), x, y, u) : home, a = sub(havg(prev, next), all(s[i].d / 2)), better = gt(f, a);
            f = vmin(f, a); e = pick(better, all(i), e); prev = next;
        }
        store(G + k, f); store(H + k, e);
    }
}

inline void field_grow(const Zone &z, const u8 *F, const u8 *E, u8 *G, u8 *H, Stop p, Stop c, Stop q, int i, int pc, int cq) {
    if (z.mixed) { grow_mixed(z, F, E, G, H, p, c, q, i, pc, cq); return; }
    if (z.pu) grow_fn[(p.up == 1) * 4 + (c.up == 1) * 2 + (q.up == 1)](z.x, z.y, z.pu, F, E, G, H, p, c, q, i, pc, cq);
    if (z.pl) grow_fn[(p.up == 0) * 4 + (c.up == 0) * 2 + (q.up == 0)](z.x + z.pu, z.y + z.pu, z.pl, F + z.pu, E + z.pu, G + z.pu, H + z.pu, p, c, q, i, pc, cq);
}
inline void field_shrink(const Zone &z, const u8 *F, const u8 *E, u8 *G, u8 *H, Stop p, Stop q, int i, int pq) {
    if (z.mixed) { shrink_mixed(z, F, E, G, H, p, q, i, pq); return; }
    if (z.pu) shrink_fn[(p.up == 1) * 2 + (q.up == 1)](z.x, z.y, z.pu, F, E, G, H, p, q, i, pq);
    if (z.pl) shrink_fn[(p.up == 0) * 2 + (q.up == 0)](z.x + z.pu, z.y + z.pu, z.pl, F + z.pu, E + z.pu, G + z.pu, H + z.pu, p, q, i, pq);
}

// From scratch: legs 0..n over the stops s[0] = depot, s[1..n], s[n + 1] = depot; s[i].d is the length of leg i.
template <bool same> inline void leg_row(const u8 *__restrict sx, const u8 *__restrict sy, int n, Stop p, u8 *__restrict out) {
    V px = all(p.x), py = all(p.y);
    for (int k = 0; k < n; k += 16) store(out + k, vleg<same>(px, py, load(sx + k), load(sy + k)));
}
inline void field_full(const Zone &z, const Stop *s, int n, u8 *G, u8 *H) {
    if (z.mixed) { full_mixed(z, s, n, G, H); return; }
    alignas(16) static thread_local u8 row[2][65536];
    int m = z.pu + z.pl;
    const u8 *prev = z.home;
    for (int i = 0; i <= n; i++) {
        const u8 *next = z.home;
        if (i < n) {
            Stop p = s[i + 1]; u8 *out = row[i & 1];
            if (p.up == 1) { leg_row<true>(z.x, z.y, z.pu, p, out); leg_row<false>(z.x + z.pu, z.y + z.pu, z.pl, p, out + z.pu); }
            else { leg_row<false>(z.x, z.y, z.pu, p, out); leg_row<true>(z.x + z.pu, z.y + z.pu, z.pl, p, out + z.pu); }
            next = out;
        }
        V h = all(s[i].d / 2), vi = all(i);
        if (i == 0) for (int k = 0; k < m; k += 16) { store(G + k, sub(havg(load(prev + k), load(next + k)), h)); store(H + k, vi); }
        else for (int k = 0; k < m; k += 16) {
            V a = sub(havg(load(prev + k), load(next + k)), h), f = load(G + k);
            V better = gt(f, a);
            store(G + k, vmin(f, a)); store(H + k, pick(better, vi, load(H + k)));
        }
        prev = next;
    }
}
