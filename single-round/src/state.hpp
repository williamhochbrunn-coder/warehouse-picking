// The plan being searched, and the edits the search makes to it.
//
// Every route knows the least detour that adding a stop at each shelf of its zone would cost (its "field").
// Two levels are kept:
//   far:   all shelves of the zone, for every batch, refreshed when the search leaves a batch;
//   near:  only the copies that the promising orders of the batch at hand could use, kept up to date
//          through every edit, together with the price of each of those orders.
#pragma once
#include "fields.hpp"

struct Route {
    static constexpr int MAXS = 60;
    int n = 0, load = 0, b = 0, z = 0, lo = 99, hi = 0, paid = 0; u8 age = 0, nage = 0; bool changed = false, stale = false;
    u8 *F = nullptr, *A = nullptr;                     // far and near field; the leg numbers follow one stride later
    Stop s[MAXS + 4];                                  // stops 1..n, the depot at 0 and n+1; lo..hi: stops whose savings are out of date
    int room() const { return n < MAXS ? CART - load : 0; }
};
struct Hall { vector<Route *> r; u8 *merged = nullptr; bool stale = false; };   // the routes of one batch in one zone
struct View { const u8 *f; int room; int nr; int fee; };        // what far pricing needs to know about a hall

struct Pool {                                          // equal blocks of bytes, aligned to 64
    size_t one = 0; vector<vector<u8>> slab; vector<u8 *> left;
    void size(size_t bytes) { bytes = (bytes + 63) / 64 * 64; if (bytes <= one) return; one = bytes; slab.clear(); left.clear(); }
    u8 *get() {
        if (left.empty()) {
            size_t k = 128; slab.emplace_back(one * k + 64);
            u8 *p = (u8 *)((uintptr_t(slab.back().data()) + 63) / 64 * 64);
            for (size_t i = k; i-- > 0;) left.push_back(p + i * one);
        }
        u8 *p = left.back(); left.pop_back(); return p;
    }
    void put(u8 *p) { left.push_back(p); }
};
struct Bytes {                                         // a growing aligned array of bytes
    vector<u8> v; u8 *p = nullptr;
    void size(size_t n) { if (v.size() < n + 128) { v.assign(n + n / 4 + 128, 0); p = (u8 *)((uintptr_t(v.data()) + 63) / 64 * 64); } }
};
static_assert(sizeof(Stop) == 8);
inline void open_gap(Stop *p, int k) {                 // p[0..k) moves up by one; p[0] is left to be written
    u64 *q = (u64 *)p; for (int j = k; j > 0; j -= 2) { u64 a[2]; memcpy(a, q + j - 2, 16); memcpy(q + j - 1, a, 16); }
}
inline void close_gap(Stop *p, int k) {                // p[1..k] moves down by one
    u64 *q = (u64 *)p; for (int j = 0; j < k; j += 2) { u64 a[2]; memcpy(a, q + j + 1, 16); memcpy(q + j, a, 16); }
}

struct State {
    Instance &in; Rng rng;
    int nb, nz, limit, stride;
    vector<View> view; vector<Hall> hall;
    vector<vector<int>> member; vector<int> where, pos;     // orders of a batch; batch of an order (-1: waiting)
    vector<int> bound, sav, gain, lineOrder; vector<Route *> copyRoute;
    int fee[Route::MAXS + 4] = {}; long phi = 0;            // extra energy of the n-th stop of a route, falling with n: favours long routes while hot
    long walk = 0; int count = 0;                           // half units; items
    Plan best; long bestWalk = -1; int bestCount = 0;

    Pool farPool, nearPool; vector<Route *> freeR; vector<vector<Route>> rslabs;
    Route *newR(int b, int z) {
        if (freeR.empty()) { rslabs.emplace_back(256); for (auto &r : rslabs.back()) freeR.push_back(&r); }
        Route *r = freeR.back(); freeR.pop_back();
        r->n = r->load = r->age = r->nage = 0; r->changed = r->stale = false; r->F = r->A = nullptr; r->b = b; r->z = z; r->lo = 99; r->hi = 0;
        r->s[0] = r->s[1] = Stop{DEPOT.x, DEPOT.y, DEPOT.up, 0, -1};
        return r;
    }
    void drop(Route *r) { if (r->F) farPool.put(r->F); r->F = nullptr; freeR.push_back(r); }
    State(Instance &i, int batches, u64 seed) : in(i), rng(seed), nb(batches) {
        nz = in.nz; limit = in.limit; stride = in.stride; farPool.size(2 * size_t(stride));
        view.resize(size_t(nb) * nz); hall.resize(view.size());
        for (int h = 0; h < nb * nz; h++) sync(h);
        member.resize(nb); where.assign(in.no, -1); pos.assign(in.no, -1);
        bound.assign(in.items, -1); sav.assign(in.items, 0); gain.assign(in.no, 0); copyRoute.assign(in.copy.size(), nullptr);
        lineOrder.resize(in.items); for (int o = 0; o < in.no; o++) for (int l = in.first[o]; l < in.first[o + 1]; l++) lineOrder[l] = o;
        slot.assign(in.no, -1); nearOf.assign(in.ref.size(), -1); nzone.resize(nz); zBeg.assign(nz + 1, 0); zDirty.assign(nz, 0);
    }

    // ---- far prices
    int slow(int h, int site, int vol) const {
        if (vol > CART) return 400;
        int q = in.zone[h % nz].home[site] + fee[0];
        for (Route *r : hall[h].r) if (vol <= r->room()) q = min<int>(q, r->F[site] + fee[r->n]);
        return q;
    }
    inline int price_ref(int b, const Ref &e) const {
        const View &w = view[size_t(b) * nz + e.zone]; int site = e.at - in.base[e.zone];
        return e.vol <= w.room ? w.f[site] + w.fee : slow(b * nz + e.zone, site, e.vol);
    }
    inline int price(int b, int o) const {                  // each line on its own, cheapest copy
        const Ref *R = in.ref.data(); const int *rf = in.rfirst.data(); int sum = 0;
        for (int l = in.first[o], le = in.first[o + 1]; l < le; l++) {
            int q = 400; for (int r = rf[l], re = rf[l + 1]; r < re; r++) q = min(q, price_ref(b, R[r]));
            sum += q;
        }
        return sum;
    }
    int small(const Route *r) const { return min(254, r->room() / in.unit); }
    void sync(int h) {
        Hall &H = hall[h]; View &w = view[h]; H.stale = false;
        if (H.r.empty()) { w = View{in.zone[h % nz].home, CART, 0, fee[0]}; return; }
        if (H.r.size() == 1) { Route *r = H.r[0]; w = View{r->F, r->room(), 1, fee[r->n]}; return; }
        if (!H.merged) H.merged = farPool.get();
        const Zone &z = in.zone[h % nz]; int m = z.pu + z.pl, room = CART;
        for (size_t i = 0; i < H.r.size(); i++) {
            Route *r = H.r[i]; room = min(room, r->room());
            V f = all(fee[r->n]);
            if (i == 0) for (int k = 0; k < m; k += 16) store(H.merged + k, add(load(r->F + k), f));
            else for (int k = 0; k < m; k += 16) store(H.merged + k, vmin(load(H.merged + k), add(load(r->F + k), f)));
        }
        w = View{H.merged, room, (int)H.r.size(), 0};
    }

    // ---- the near level: promising orders ("slots") of batch cur, their lines, their copies k zone by zone
    int cur = -1, nS = 0, nL = 0, nK = 0, nstride = 0;
    vector<int> slot, nearOf;                               // order -> slot, reference to a shared copy -> k; -1 when absent
    vector<int> sOrd, sP, sShift, sW, sLine, sMore, sFail; vector<float> sImp, sMul;      // sMore: what its lines cost together beyond the sum, noted after sFail failures
    vector<int> lSlot, lK, kLine, kRef; vector<u16> kZone; vector<u8> lq;   // lK: the copies of a line, eight places each
    Bytes kx, ky, ku, kh, kv, kd, kp, kq;                   // x, y, half, tour to the copy alone, volume, 255 when held, price, price of its line
    vector<Zone> nzone; vector<int> zBeg, dirty; vector<u8> zDirty;
    static constexpr int LOW = 200, HIGH = 1600;
    float tab[LOW + HIGH + 1]; vector<float> W;             // weight of a price; weights by place, place 0 is a dump
    inline float weight(int c) const { return tab[c < -LOW ? 0 : c > HIGH ? LOW + HIGH : c + LOW]; }
    inline void set_weight(int s) { W[sW[s]] = weight(sP[s] + sMore[s] - sShift[s]) * sMul[s]; }
    inline void touch(int z) { if (!zDirty[z]) { zDirty[z] = 1; dirty.push_back(z); } }

    inline void change(int k) {                             // the price of a copy that matters to its line has changed
        int j = kLine[k]; const int *q = &lK[8 * size_t(j)]; const u8 *v = kp.p; u8 *w = kq.p;
        u8 a = min(v[q[0]], v[q[1]]), b = min(v[q[2]], v[q[3]]), c = min(v[q[4]], v[q[5]]), d = min(v[q[6]], v[q[7]]);
        a = min(min(a, b), min(c, d)); int by = int(a) - int(lq[j]); if (!by) return;
        lq[j] = a; for (int i = 0; i < 8; i++) w[q[i]] = a;
        int s = lSlot[j]; sP[s] += by; set_weight(s);
    }
    // Prices of all copies in zone z; tell: pass every change that matters on to the orders.
    template <int R, bool tell> void value(int z) {
        const Zone &g = nzone[z]; int m = g.pu + g.pl, z0 = zBeg[z]; const Hall &H = hall[size_t(cur) * nz + z];
        const u8 *home = kh.p + z0, *vol = kv.p + z0, *held = kd.p + z0, *line = kq.p + z0; u8 *val = kp.p + z0;
        int nr = R < 3 ? R : (int)H.r.size(); const u8 *A[64]; V room[64], fe[64], f0 = all(fee[0]);
        if (nr > 64) die("too many routes in one zone");
        for (int i = 0; i < nr; i++) { Route *r = H.r[i]; A[i] = r->A; room[i] = all(small(r)); fe[i] = all(fee[r->n]); }
        for (int k = 0; k < m; k += 16) {
            V v = add(load(home + k), f0), w = load(vol + k);
            for (int i = 0; i < (R < 3 ? R : nr); i++) v = vmin(v, vor(add(load(A[i] + k), fe[i]), gt(w, room[i])));
            v = vor(v, load(held + k));
            if constexpr (!tell) store(val + k, v);
            else {
                V old = load(val + k), q = load(line + k); store(val + k, v);
                u64 d = lanes(vor(gt(q, v), vand(eq(old, q), gt(v, q))));       // cheaper than the line was, or the line's cheapest went up
                while (d) { int i = __builtin_ctzll(d) >> 2; d &= ~(15ull << (4 * i)); change(z0 + k + i); }
            }
        }
    }
    template <bool tell> void value_zone(int z) {
        switch (hall[size_t(cur) * nz + z].r.size()) { case 0: value<0, tell>(z); break; case 1: value<1, tell>(z); break; case 2: value<2, tell>(z); break; default: value<3, tell>(z); }
    }
    void flush() { for (int z : dirty) { zDirty[z] = 0; value_zone<true>(z); } dirty.clear(); }

    // Takes batch b to the near level with these orders; ords must contain all members of b.
    vector<int> fill;
    void enter(int b, const vector<int> &ords, const vector<float> &imp) {
        cur = b; nS = ords.size(); nL = 0;
        sOrd.assign(ords.begin(), ords.end()); sImp.assign(imp.begin(), imp.end());
        sP.resize(nS); sShift.resize(nS); sW.assign(nS, 0); sMore.assign(nS, 0); sFail.assign(nS, 0); sLine.resize(nS + 1); sMul.resize(nS);
        fill.assign(2 * nz + 2, 0);
        const Spot *spot = in.spot.data(); const int *rf = in.rfirst.data();
        for (int s = 0; s < nS; s++) {
            int o = sOrd[s]; slot[o] = s; sLine[s] = nL; nL += in.len[o];
            for (int r = rf[in.first[o]], e = rf[in.first[o + 1]]; r < e; r++) fill[2 * spot[r].zone + (spot[r].up == 0)]++;
        }
        sLine[nS] = nL; lSlot.resize(nL); lK.resize(8 * size_t(nL)); lq.resize(nL);
        int at = 0; nstride = 16;
        for (int z = 0; z < nz; z++) {
            int u = fill[2 * z], l = fill[2 * z + 1]; Zone &g = nzone[z]; g.mixed = u + l <= 128;
            if (g.mixed) { g.pu = (u + l + 15) / 16 * 16; g.pl = 0; fill[2 * z] = at; fill[2 * z + 1] = at + u; }
            else { g.pu = (u + 15) / 16 * 16; g.pl = (l + 15) / 16 * 16; fill[2 * z] = at; fill[2 * z + 1] = at + g.pu; }
            zBeg[z] = at; at += g.pu + g.pl; nstride = max(nstride, g.pu + g.pl);
        }
        zBeg[nz] = nK = at;
        if (nstride > 65536) die("too many promising copies in one zone");
        for (Bytes *a : {&kx, &ky, &ku, &kh, &kv, &kd, &kp, &kq}) a->size(nK + 1);
        memset(kx.p, 50, nK); memset(ky.p, 1, nK); memset(ku.p, 1, nK); memset(kh.p, 51, nK); memset(kv.p, 255, nK); memset(kd.p, 255, nK); memset(kq.p, 0, nK);
        if ((int)kLine.size() <= nK) { size_t n = nK + nK / 4 + 1; kLine.resize(n); kRef.resize(n); kZone.resize(n); }
        for (int z = 0; z < nz; z++) { Zone &g = nzone[z]; g.x = kx.p + zBeg[z]; g.y = ky.p + zBeg[z]; g.up = ku.p + zBeg[z]; g.home = kh.p + zBeg[z]; }
        int j = 0; int *lk = lK.data();
        for (int s = 0; s < nS; s++) {
            int o = sOrd[s];
            for (int l = in.first[o]; l < in.first[o + 1]; l++, j++, lk += 8) {
                lSlot[j] = s; int i = 0;
                for (int r = rf[l], e = rf[l + 1]; r < e; r++, i++) {
                    const Spot &t = spot[r]; int k = fill[2 * t.zone + (t.up == 0)]++;
                    kx.p[k] = t.x; ky.p[k] = t.y; ku.p[k] = t.up; kh.p[k] = t.home; kv.p[k] = t.vol; kd.p[k] = t.shared && (in.ref[r].vol & HELD) ? 255 : 0;
                    kLine[k] = j; kRef[k] = r; kZone[k] = t.zone; lk[i] = k; if (t.shared) nearOf[r] = k;
                }
                for (; i < 8; i++) lk[i] = nK;
            }
        }
        kp.p[nK] = 255;
        nearPool.size(2 * size_t(nstride));
        for (int z = 0; z < nz; z++) {
            for (Route *r : hall[size_t(b) * nz + z].r) { r->A = nearPool.get(); field_full(nzone[z], r->s, r->n, r->A, r->A + nstride); r->nage = 0; }
            value_zone<false>(z);
        }
        for (int s = 0, l = 0; s < nS; s++) {
            int sum = 0;
            for (; l < sLine[s + 1]; l++) {
                const int *q = &lK[8 * size_t(l)]; u8 a = 255; for (int i = 0; i < 8; i++) a = min(a, kp.p[q[i]]);
                for (int i = 0; i < 8; i++) kq.p[q[i]] = a;
                lq[l] = a; sum += a;
            }
            sP[s] = sum;
        }
    }
    void leave() {                                          // back to the far level
        for (int z = 0; z < nz; z++) for (Route *r : hall[size_t(cur) * nz + z].r) { nearPool.put(r->A); r->A = nullptr; }
        for (int s = 0; s < nS; s++) {
            int o = sOrd[s]; slot[o] = -1;
            for (int r = in.rfirst[in.first[o]], e = in.rfirst[in.first[o + 1]]; r < e; r++) if (in.spot[r].shared) nearOf[r] = -1;
        }
        for (int z : dirty) zDirty[z] = 0;
        dirty.clear();
        int b = cur; cur = -1;
        for (int z = 0; z < nz; z++) tidy_hall(b * nz + z);
    }

    // ---- edits, all undoable until commit()
    struct Edit { Route *r; u8 *old; int copy, line; short at; u8 age; bool add, made; };
    vector<Edit> edits;
    int below = 5, every = 8;                               // routes shorter than this, and every so many edits, get a field from scratch
    void hold(int c, int line) {                            // the copy is taken: no other line may price it
        in.copy[c].line = line; int i = in.cfirst[c], e = in.cfirst[c + 1]; if (e - i == 1) return;
        for (; i < e; i++) {
            int r = in.cref[i]; if (in.refLine[r] == line) continue;
            in.ref[r].vol |= HELD; if (nearOf[r] >= 0) { kd.p[nearOf[r]] = 255; touch(in.ref[r].zone); }
        }
    }
    void release(int c) {
        int line = in.copy[c].line, i = in.cfirst[c], e = in.cfirst[c + 1]; in.copy[c].line = -1; if (e - i == 1) return;
        for (; i < e; i++) {
            int r = in.cref[i]; if (in.refLine[r] == line) continue;
            in.ref[r].vol &= u16(~HELD); if (nearOf[r] >= 0) { kd.p[nearOf[r]] = 0; touch(in.ref[r].zone); }
        }
    }
    static void put_stop(Route *r, int i, const Copy &k, int c) {      // on leg i
        open_gap(r->s + i + 1, r->n - i + 1); Stop &t = r->s[i + 1]; t = Stop{k.p.x, k.p.y, k.p.up, 0, c}; r->n++; r->load += k.vol;
        r->s[i].d = leg(r->s[i], t); t.d = leg(t, r->s[i + 2]);
        int p = i + 1; if (r->hi >= p) r->hi++;
        r->lo = min(r->lo, p - 1); r->hi = max(r->hi, p + 1);
    }
    static void cut_stop(Route *r, int p, int vol) {                   // stop p
        r->load -= vol; close_gap(r->s + p, r->n + 1 - p); r->n--; r->s[p - 1].d = leg(r->s[p - 1], r->s[p]);
        if (r->hi > p) r->hi--;
        r->lo = min(r->lo, p - 1); r->hi = max(r->hi, p);
    }
    int add_copy(int b, int z, Route *r, int c, int line, int i) {     // on leg i of route r, or on a new route; returns the exact detour
        bool made = !r, near = b == cur;
        if (made) { r = newR(b, z); hall[size_t(b) * nz + z].r.push_back(r); i = 0; }
        int before = made ? 0 : r->s[i].d; u8 *old = near ? r->A : r->F, *G = near ? nearPool.get() : farPool.get();
        u8 &a = near ? r->nage : r->age, age = a; int st = near ? nstride : stride; const Zone &g = near ? nzone[z] : in.zone[z];
        put_stop(r, i, in.copy[c], c);
        int cost = (r->s[i].d + r->s[i + 1].d - before) / 2;
        if (r->n < below || ++a >= every) { field_full(g, r->s, r->n, G, G + st); a = 0; }
        else field_grow(g, old, old + st, G, G + st, r->s[i], r->s[i + 1], r->s[i + 2], i, r->s[i].d, r->s[i + 1].d);
        edits.push_back({r, old, c, line, short(i + 1), age, true, made});
        hold(c, line); copyRoute[c] = r; bound[line] = c; walk += cost; r->changed = true; phi += fee[r->n - 1]; cost += fee[r->n - 1];
        if (near) { r->A = G; r->stale = hall[size_t(b) * nz + z].stale = true; touch(z); } else { r->F = G; sync(b * nz + z); }
        return cost;
    }
    int cut_copy(int line) {                                // returns the exact saving
        int c = bound[line], k = 1; Route *r = copyRoute[c]; int z = r->z; size_t h = size_t(r->b) * nz + z; bool near = r->b == cur;
        while (r->s[k].c != c) k++;
        int before = r->s[k - 1].d + r->s[k].d; u8 *old = near ? r->A : r->F, *G = nullptr; u8 &a = near ? r->nage : r->age, age = a;
        cut_stop(r, k, in.copy[c].vol);
        bool gone = r->n == 0; int save = gone ? before / 2 : (before - r->s[k - 1].d) / 2, st = near ? nstride : stride;
        if (gone) { auto &v = hall[h].r; v.erase(find(v.begin(), v.end(), r)); }
        else {
            const Zone &g = near ? nzone[z] : in.zone[z]; G = near ? nearPool.get() : farPool.get();
            if (r->n < below || ++a >= every) { field_full(g, r->s, r->n, G, G + st); a = 0; }
            else field_shrink(g, old, old + st, G, G + st, r->s[k - 1], r->s[k], k - 1, r->s[k - 1].d);
        }
        edits.push_back({r, old, c, line, short(k), age, false, gone});
        release(c); bound[line] = -1; copyRoute[c] = nullptr; walk -= save; r->changed = true; phi -= fee[r->n]; save += fee[r->n];
        if (near) { r->A = G; r->stale = hall[h].stale = true; touch(z); } else { r->F = G; sync(h); }
        return save;
    }
    void undo() {
        while (!edits.empty()) {
            Edit e = edits.back(); edits.pop_back(); Route *r = e.r; size_t h = size_t(r->b) * nz + r->z; auto &v = hall[h].r; bool near = r->b == cur; int z = r->z;
            u8 *&f = near ? r->A : r->F; Pool &pool = near ? nearPool : farPool;
            if (f) pool.put(f);
            f = e.old; (near ? r->nage : r->age) = e.age;
            if (e.add) {
                int before = r->s[e.at - 1].d + r->s[e.at].d;
                cut_stop(r, e.at, in.copy[e.copy].vol); walk -= (before - (r->n ? r->s[e.at - 1].d : 0)) / 2; phi -= fee[r->n];
                release(e.copy); bound[e.line] = -1; copyRoute[e.copy] = nullptr;
                if (e.made) { v.erase(find(v.begin(), v.end(), r)); drop(r); }
            } else {
                int before = r->n ? r->s[e.at - 1].d : 0;
                put_stop(r, e.at - 1, in.copy[e.copy], e.copy); walk += (r->s[e.at - 1].d + r->s[e.at].d - before) / 2; phi += fee[r->n - 1];
                hold(e.copy, e.line); bound[e.line] = e.copy; copyRoute[e.copy] = r;
                if (e.made) v.push_back(r);
            }
            if (near) touch(z); else sync(h);
        }
    }
    vector<int> regained;                                   // orders whose savings changed since the last look
    void savings(Route *r, int lo, int hi) {                // what the stops of each order save, neighbours of one order taken together
        Stop *s = r->s; int n = r->n; lo = max(1, lo); hi = min(n, hi); if (lo > hi) return;
        auto whose = [&](int k) { return lineOrder[in.copy[s[k].c].line]; };
        int o = whose(lo); while (lo > 1 && whose(lo - 1) == o) lo--;
        for (int k = lo; k <= hi;) {
            int l = in.copy[s[k].c].line, j = k + 1, w = s[k - 1].d + s[k].d, by = 0, f = fee[n - 1]; o = lineOrder[l];
            while (j <= n && whose(j) == o) { int m = in.copy[s[j].c].line; by -= sav[m]; sav[m] = 0; w += s[j].d; j++; f += fee[max(0, n - (j - k))]; }
            w = (w - leg(s[k - 1], s[j])) / 2 + f; by += w - sav[l]; sav[l] = w; k = j;
            if (by) { gain[o] += by; regained.push_back(o); }
        }
    }
    void commit() {
        for (Edit &e : edits) if (!e.add) { gain[lineOrder[e.line]] -= sav[e.line]; sav[e.line] = 0; }
        for (Edit &e : edits) {
            Route *r = e.r; if (e.old) (r->b == cur ? nearPool : farPool).put(e.old);
            if (r->n) { if (r->hi) { bool same = true; if (r->paid != r->n) for (int i = 1; i <= in.maxlen && same; i++) same = fee[max(0, r->n - i)] == fee[max(0, r->paid - i)];
                if (!same) { r->lo = 1; r->hi = r->n; } r->paid = r->n; savings(r, r->lo, r->hi); r->lo = 99; r->hi = 0; } }
            else if (r->lo != -1) { r->lo = -1; gone.push_back(r); }
        }
        for (Route *r : gone) drop(r);
        gone.clear(); edits.clear();
    }
    vector<Route *> gone;

    // ---- whole orders
    int take_out(int o) {
        int g = 0; for (int l = in.first[o + 1] - 1; l >= in.first[o]; l--) g += cut_copy(l);
        return g;
    }
    int put_near(int o) {                                   // greedy, line by line, from a random line on; -1: impossible
        int n = in.len[o], i = rng.below(n), cost = 0, s = sLine[slot[o]];
        for (int j = 0; j < n; j++, i = i + 1 == n ? 0 : i + 1) {
            const int *p = &lK[8 * size_t(s + i)]; int q = 255, at = -1;
            for (int t = 0; t < 8; t++) {
                int k = p[t]; if (k == nK) break;
                int v = kp.p[k], z = kZone[k];
                if (zDirty[z]) {                            // an earlier line of this order changed the zone
                    if (kd.p[k]) v = 255;
                    else { v = kh.p[k] + fee[0]; for (Route *r : hall[size_t(cur) * nz + z].r) if (kv.p[k] <= small(r)) v = min<int>(v, r->A[k - zBeg[z]] + fee[r->n]); }
                }
                if (v < q) { q = v; at = k; }
            }
            if (at < 0) return -1;
            int z = kZone[at], site = at - zBeg[z]; Route *to = nullptr;
            for (Route *r : hall[size_t(cur) * nz + z].r) if (r->A[site] + fee[r->n] == q && kv.p[at] <= small(r)) { to = r; break; }
            cost += add_copy(cur, z, to, in.refCopy[kRef[at]], in.first[o] + i, to ? to->A[nstride + site] : 0);
        }
        return cost;
    }
    int put_far(int b, int o) {
        int n = in.len[o], k = rng.below(n), cost = 0;
        for (int j = 0; j < n; j++, k = k + 1 == n ? 0 : k + 1) {
            int l = in.first[o] + k, q = 400, at = -1; Route *to = nullptr;
            for (int r = in.rfirst[l]; r < in.rfirst[l + 1]; r++) { int v = price_ref(b, in.ref[r]); if (v < q) { q = v; at = r; } }
            if (at < 0) return -1;
            const Ref &e = in.ref[at]; int site = e.at - in.base[e.zone], low = in.zone[e.zone].home[site] + 1 + fee[0];
            for (Route *r : hall[size_t(b) * nz + e.zone].r) if (e.vol <= r->room() && r->F[site] + fee[r->n] < low) { low = r->F[site] + fee[r->n]; to = r; }
            cost += add_copy(b, e.zone, to, in.refCopy[at], l, to ? to->F[stride + site] : 0);
        }
        return cost;
    }
    static void off(vector<int> &m, vector<int> &pos, int o) { int p = pos[o], q = m.back(); m[p] = q; pos[q] = p; m.pop_back(); }
    void seat_order(int b, int o) { where[o] = b; pos[o] = member[b].size(); member[b].push_back(o); count += in.len[o]; }
    void unseat(int o) { off(member[where[o]], pos, o); where[o] = -1; count -= in.len[o]; }

    // ---- the order of stops within one route: 2-opt and moves of up to three stops
    bool shorten(Route *r) {
        int n = r->n; if (n < 4) return false;
        static thread_local u8 m[Route::MAXS + 2][Route::MAXS + 2]; int id[Route::MAXS + 2];
        for (int i = 0; i <= n; i++) for (int j = i; j <= n; j++) m[i][j] = m[j][i] = leg(r->s[i], r->s[j]);   // 0: depot
        for (int i = 0; i <= n; i++) id[i] = i;
        id[n + 1] = 0;
        bool any = false, more = true;
        while (more) {
            more = false;
            for (int i = 0; i + 1 < n + 1 && !more; i++) for (int j = i + 2; j <= n; j++) {      // reverse i+1..j
                int a = id[i], b = id[i + 1], c = id[j], d = id[j + 1];
                if (m[a][c] + m[b][d] < m[a][b] + m[c][d]) { reverse(id + i + 1, id + j + 1); more = true; break; }
            }
            if (more) { any = true; continue; }
            for (int i = 1; i <= n && !more; i++) for (int j = i; j <= min(n, i + 2) && !more; j++) {   // move i..j
                int a = id[i - 1], b = id[i], c = id[j], d = id[j + 1], save = m[a][b] + m[c][d] - m[a][d];
                if (save <= 0) continue;
                for (int k = 0; k <= n; k++) {
                    if (k >= i - 1 && k <= j) continue;
                    int p = id[k], q = id[k + 1], f = m[p][b] + m[c][q], v = m[p][c] + m[b][q];
                    if (min(f, v) - m[p][q] < save) {
                        int seg[3], len = j - i + 1; for (int t = 0; t < len; t++) seg[t] = v < f ? id[j - t] : id[i + t];
                        if (k > j) { for (int t = j + 1; t <= k; t++) id[t - len] = id[t]; for (int t = 0; t < len; t++) id[k - len + 1 + t] = seg[t]; }
                        else { for (int t = i - 1; t > k; t--) id[t + len] = id[t]; for (int t = 0; t < len; t++) id[k + 1 + t] = seg[t]; }
                        more = true; break;
                    }
                }
            }
            if (more) any = true;
        }
        if (!any) return false;
        Stop s[Route::MAXS + 4]; memcpy(s, r->s, sizeof s);
        int before = 0, after = 0; for (int i = 0; i <= n; i++) before += s[i].d;
        for (int i = 1; i <= n; i++) r->s[i] = s[id[i]];
        for (int i = 0; i <= n; i++) { r->s[i].d = leg(r->s[i], r->s[i + 1]); after += r->s[i].d; }
        walk -= (before - after) / 2;
        return true;
    }
    void tidy_hall(int h) {
        bool any = hall[h].stale;
        for (Route *r : hall[h].r) if (r->changed) {
            r->changed = false;
            bool s = shorten(r);
            if (s || r->age || r->stale || !r->F) { if (!r->F) r->F = farPool.get(); field_full(in.zone[r->z], r->s, r->n, r->F, r->F + stride); r->age = 0; r->stale = false; any = true; }
            if (s) savings(r, 1, r->n);
        }
        if (any) sync(h);
    }
    void set_fees(double a, double span) {                  // between stints only
        int was[Route::MAXS + 4]; memcpy(was, fee, sizeof was);
        for (int n = 0; n < Route::MAXS + 4; n++) fee[n] = int(lround(a * max(0., 1 - n / span)));
        if (!memcmp(was, fee, sizeof was)) return;
        phi = 0;
        for (int h = 0; h < nb * nz; h++) { for (Route *r : hall[h].r) { for (int i = 0; i < r->n; i++) phi += fee[i]; r->paid = r->n; savings(r, 1, r->n); } sync(h); }
        regained.clear();
    }
    void snapshot() {
        bestWalk = walk; bestCount = count; best.assign(nb, {});
        for (int b = 0; b < nb; b++) {
            best[b].orders = member[b];
            for (int z = 0; z < nz; z++) for (Route *r : hall[size_t(b) * nz + z].r) { best[b].routes.push_back({}); for (int k = 1; k <= r->n; k++) best[b].routes.back().push_back(r->s[k].c); }
        }
    }
    void audit() {                                          // every number kept is worked out again
        long w = 0; int c = 0;
        for (int b = 0; b < nb; b++) {
            if ((int)member[b].size() > limit) die("audit: too many orders");
            for (int z = 0; z < nz; z++) for (Route *r : hall[size_t(b) * nz + z].r) {
                int l = 0, s = 0; for (int k = 1; k <= r->n; k++) l += in.copy[r->s[k].c].vol;
                for (int k = 0; k <= r->n; k++) { if (r->s[k].d != leg(r->s[k], r->s[k + 1])) die("audit: leg"); s += r->s[k].d; }
                if (l != r->load || l > CART || r->b != b || r->z != z) die("audit: load");
                w += s;
                vector<pair<int, int>> was; for (int k = 1; k <= r->n; k++) { int q = in.copy[r->s[k].c].line; was.push_back({q, sav[q]}); }
                size_t g = regained.size(); r->paid = r->n; savings(r, 1, r->n); for (auto [q, v] : was) if (sav[q] != v) die("audit: savings");
                if (regained.size() != g) die("audit: savings");
            }
            for (int o : member[b]) {
                c += in.len[o]; if (where[o] != b) die("audit: seat");
                int g = 0;
                for (int l = in.first[o]; l < in.first[o + 1]; l++) { g += sav[l]; if (bound[l] < 0 || in.copy[bound[l]].line != l || copyRoute[bound[l]]->b != b) die("audit: copy"); }
                if (g != gain[o]) die("audit: gain");
            }
        }
        if (w != 2 * walk || c != count) { fprintf(stderr, "walk %ld kept %ld, items %d kept %d\n", w, 2 * walk, c, count); die("audit"); }
    }
    void audit_near() {                                     // near prices against a fresh calculation
        flush();
        for (int s = 0; s < nS; s++) {
            int sum = 0;
            for (int j = sLine[s]; j < sLine[s + 1]; j++) {
                int q = 255;
                for (int i = 0; i < 8; i++) {
                    int k = lK[8 * size_t(j) + i]; if (k == nK) break;
                    int z = in.ref[kRef[k]].zone, v = kh.p[k] + fee[0]; if (kZone[k] != z || kLine[k] != j) die("audit: near tables");
                    for (Route *r : hall[size_t(cur) * nz + z].r) if (kv.p[k] <= small(r)) v = min<int>(v, r->A[k - zBeg[z]] + fee[r->n]);
                    if (in.ref[kRef[k]].vol & HELD) v = 255;
                    if (v != kp.p[k] || kq.p[k] != lq[j]) die("audit: near price");
                    q = min(q, v);
                }
                if (q != lq[j]) die("audit: line price");
                sum += q;
            }
            if (sum != sP[s]) die("audit: order price");
        }
    }
};
