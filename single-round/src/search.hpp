// Simulated annealing over whole plans. One move replaces an order: it leaves its batch, every promising
// order is priced for the open seat, and one is drawn with the probability its price gives it.
#pragma once
#include "state.hpp"

struct Search : State {
    const Settings &conf;
    int target = 0; double T = 25, lambda = 13, kappa = .09, knee = 160;
    long nReal = 0, nMove = 0, nSteal = 0, nStealOk = 0, nBack = 0, nMis = 0, nStint = 0; double nTry = 0;

    static int batches(const Instance &in, const Settings &c) {
        int n = c.get("nb", 0); if (n) return n;
        return max(1, int(ceil((in.goal + c.get("extra", 0)) / c.get("per", 2.3) / in.limit)));
    }
    Search(Instance &i, const Settings &c) : State(i, batches(i, c), u64(c.get("seed", 1701))), conf(c) { target = in.goal + int(c.get("extra", 0)); }

    // ---- energies
    double pen(double e) const { double a = fabs(e); return (a <= knee ? kappa * e * e : kappa * knee * (2 * a - knee)) - lambda * e; }
    int classes = 0; vector<int> lens, shiftOf;             // the sizes that occur; the price of a size, rounded
    // Weight of adding n items when the count is e above the target; tables made when first needed in a stint.
    static constexpr int SPAN = 400; vector<double> cm; vector<char> have; vector<int> used;
    const double *bias(int e) {
        int i = max(-SPAN, min(SPAN, e)) + SPAN; double *p = &cm[size_t(i) * classes];
        if (!have[i]) { have[i] = 1; used.push_back(i); double a = pen(i - SPAN); for (int n = 0; n < classes; n++) p[n] = exp(max(-400., min(400., (a - pen(i - SPAN + n) - shiftOf[n]) / T))); }
        return p;
    }
    void set_temperature(double t) { T = t; nobody = exp(max(-60., -worth / T)); for (int k = -LOW; k <= HIGH; k++) tab[k + LOW] = float(exp(min(60., -k / T)));
        for (size_t i = 0; i < noise.size(); i++) noise[i] = int16_t(max(-32000.f, min(32000.f, gumbel[i] * float(t * FINE)))); }
    void set_prices() {                                     // at the start of a stint
        for (int n = 0; n < classes; n++) shiftOf[n] = int(lround(lambda * n));
        for (int i : used) have[i] = 0;
        used.clear();
    }

    // ---- which orders are promising in batch b: every order gets a far price, then a random sample is drawn,
    //      likelier the better they fit (price less temperature times a random number, below a mark that yields about A orders)
    vector<u32> four, eight; vector<int> fourLine, eightLine;                    // lines with up to four and up to eight copies
    vector<int> zFirst; vector<u32> zLine; vector<u16> zSite; vector<u8> alone;  // the same by zone; and the price of a line in an empty batch
    vector<float> gumbel; vector<int16_t> noise; vector<u8> flat, price1; vector<int> lenFirst; float mark = 0;
    static constexpr int NOISE = 1 << 16, FINE = 32;
    void prepare() {
        gumbel.resize(NOISE + in.no + 64); for (int i = 0; i < NOISE; i++) gumbel[i] = -log(-log(rng.uniform()));
        for (size_t i = NOISE; i < gumbel.size(); i++) gumbel[i] = gumbel[i - NOISE];
        noise.resize(gumbel.size());
        flat.assign(in.base[nz] + 16, 255); rat.assign(in.no, 1); price1.assign(in.items + 64, 0); alone.assign(in.items + 64, 255);
        for (int l = 0; l < in.items; l++) {
            int a = in.rfirst[l], m = in.rfirst[l + 1] - a; auto &v = m <= 4 ? four : eight; (m <= 4 ? fourLine : eightLine).push_back(l);
            for (int i = 0; i < (m <= 4 ? 4 : 8); i++) v.push_back(m ? in.ref[a + min(i, m - 1)].at : in.base[nz]);      // base[nz]: always 255
            for (int r = a; r < a + m; r++) alone[l] = min(alone[l], in.spot[r].home);
        }
        zFirst.assign(nz + 1, 0); for (auto &r : in.ref) zFirst[r.zone + 1]++;
        for (int z = 0; z < nz; z++) zFirst[z + 1] += zFirst[z];
        zLine.resize(in.ref.size()); zSite.resize(in.ref.size()); vector<int> q(zFirst.begin(), zFirst.end() - 1);
        for (size_t r = 0; r < in.ref.size(); r++) { int z = in.ref[r].zone, i = q[z]++; zLine[i] = in.refLine[r]; zSite[i] = in.ref[r].at - in.base[z]; }
        classes = in.maxlen + 1; if (classes > 256) die("orders too long");
        shiftOf.assign(classes, 0); cm.resize(size_t(2 * SPAN + 1) * classes); have.assign(2 * SPAN + 1, 0);
        lenFirst.assign(classes + 1, 0); for (int n : in.len) lenFirst[n + 1]++;
        for (int n = 1; n < classes; n++) if (lenFirst[n + 1]) lens.push_back(n);
        for (int n = 0; n < classes; n++) lenFirst[n + 1] += lenFirst[n];
        list.resize(nb); seatValue.assign(nb, 1); seatSum.assign(size_t(nb) * classes, 0); seatShift.assign(size_t(nb) * classes, 0);
        mBeg.assign(classes, 0); mNum.assign(classes, 0);
        for (int n = 0; n < classes; n++) mBeg[n] = n * ((limit + 31) / 16 * 16);
        mW.assign(size_t(classes) * ((limit + 31) / 16 * 16) + 16, 0); mWho.assign(mW.size(), -1);
        stamp.assign(nb, 0);
    }
    inline int order_price(int o) const {
        int n = in.len[o]; const u8 *p = &price1[in.first[o]];
        if (n > 8) { int s = 0; for (int i = 0; i < n; i++) s += p[i]; return s; }
        u64 v; memcpy(&v, p, 8); if (n < 8) v &= (1ull << (8 * n)) - 1;
        v = (v & 0x00ff00ff00ff00ffull) + ((v >> 8) & 0x00ff00ff00ff00ffull);
        return (v * 0x0001000100010001ull) >> 48;
    }
    void line_prices(int b) {                               // the cheapest detour for every line, capacity and taken copies aside
        const View *w = &view[size_t(b) * nz]; u8 *out = price1.data(); size_t used = 0;
        for (int z = 0; z < nz; z++) if (w[z].nr) used += zFirst[z + 1] - zFirst[z];
        if (used * 1.5 < four.size() + eight.size()) {      // few zones in use: only their copies can beat a tour of their own
            V f0 = all(fee[0]); for (int l = 0; l < in.items; l += 16) store(out + l, add(load(&alone[l]), f0));
            for (int z = 0; z < nz; z++) if (w[z].nr) {
                const u8 *f = w[z].f; const int fe = w[z].fee; const u32 *a = zLine.data(); const u16 *s = zSite.data();
                for (int i = zFirst[z], e = zFirst[z + 1]; i < e; i++) { u8 &o = out[a[i]]; int q = f[s[i]] + fe, p = o; o = q < p ? q : p; }
            }
            return;
        }
        for (int z = 0; z < nz; z++) { int m = in.base[z + 1] - in.base[z]; u8 *to = &flat[in.base[z]]; V f = all(w[z].fee); for (int k = 0; k < m; k += 16) store(to + k, add(load(w[z].f + k), f)); }
        const u8 *f = flat.data();
        { const u32 *a = four.data(); for (int l : fourLine) { out[l] = min(min(f[a[0]], f[a[1]]), min(f[a[2]], f[a[3]])); a += 4; } }
        { const u32 *a = eight.data(); for (int l : eightLine) { out[l] = min(min(min(f[a[0]], f[a[1]]), min(f[a[2]], f[a[3]])), min(min(f[a[4]], f[a[5]]), min(f[a[6]], f[a[7]]))); a += 8; } }
    }
    // Waiting orders of n items whose price less their random number lies below the mark.
    void scan(int n, u32 at, float below_) {
        int o = lenFirst[n], e = lenFirst[n + 1]; const u8 *p = &price1[in.first[o]]; const int lim = int(max(-32000.f, min(32000.f, below_ * FINE)));
        auto take = [&](int k) { if (where[k] < 0) { act.push_back(k); key.push_back(0); } };
#ifdef __ARM_NEON
        if (n <= 4) {
            const int16x8_t H = vdupq_n_s16(lim); const uint16x8_t top = vdupq_n_u16(32767); const int16_t *g = &noise[at + o];
            for (; o + 16 <= e; o += 16, p += 16 * n, g += 16) {
                uint16x8_t a, b;
                if (n == 1) { uint8x16_t v = vld1q_u8(p); a = vmovl_u8(vget_low_u8(v)); b = vmovl_high_u8(v); }
                else if (n == 2) { uint8x16x2_t v = vld2q_u8(p); a = vaddl_u8(vget_low_u8(v.val[0]), vget_low_u8(v.val[1])); b = vaddl_high_u8(v.val[0], v.val[1]); }
                else if (n == 3) { uint8x16x3_t v = vld3q_u8(p); a = vaddw_u8(vaddl_u8(vget_low_u8(v.val[0]), vget_low_u8(v.val[1])), vget_low_u8(v.val[2])); b = vaddw_high_u8(vaddl_high_u8(v.val[0], v.val[1]), v.val[2]); }
                else { uint8x16x4_t v = vld4q_u8(p); a = vaddq_u16(vaddl_u8(vget_low_u8(v.val[0]), vget_low_u8(v.val[1])), vaddl_u8(vget_low_u8(v.val[2]), vget_low_u8(v.val[3]))); b = vaddq_u16(vaddl_high_u8(v.val[0], v.val[1]), vaddl_high_u8(v.val[2], v.val[3])); }
                int16x8_t x = vreinterpretq_s16_u16(vminq_u16(vshlq_n_u16(a, 5), top)), y = vreinterpretq_s16_u16(vminq_u16(vshlq_n_u16(b, 5), top));
                uint8x16_t m = vcombine_u8(vmovn_u16(vcltq_s16(x, vqaddq_s16(H, vld1q_s16(g)))), vmovn_u16(vcltq_s16(y, vqaddq_s16(H, vld1q_s16(g + 8)))));
                for (u64 d = lanes(m); d;) { int i = __builtin_ctzll(d) >> 2; d &= ~(15ull << (4 * i)); take(o + i); }
            }
        }
#endif
        for (; o < e; o++) if (min(32767, order_price(o) * FINE) < min(32767, lim + noise[at + o])) take(o);
    }
    int A = 300; vector<float> key, imp; vector<int> act; vector<long> stamp; long now = 0;
    void offers(int b, float cap, u32 from) {               // members of other batches, dearer by what refilling their seat would cost
        dkey.clear(); dbase.clear(); dwho.clear(); const float t = T;
        for (int c = 0; c < nb; c++) if (c != b) {
            const float v = -T * log(max(1e-12, sigma * seatValue[c]));
            for (int o : member[c]) { float a = order_price(o) - gain[o] + v, k = a - t * gumbel[from++ & (NOISE - 1)]; if (k < cap) { dbase.push_back(a); dkey.push_back(k); dwho.push_back(o); } }
        }
    }
    void promising(int b) {
        line_prices(b); const float t = T; const u32 at = rng.below(NOISE); const double *w = bias(count - 2 - target); vector<float> &lb = lb_; lb.resize(classes);
        for (int n = 0; n < classes; n++) lb[n] = -T * log(max(w[n], 1e-280)) - shiftOf[n];
        const u32 from = rng.below(NOISE); const bool everything = in.no <= A; float h = everything ? 900 : mark, cap = -1e30f; size_t idles = 0;
        for (int turn = 0;; turn++) {                       // move the mark until about A orders pass
            if (h > cap) { cap = h + 3 * t; offers(b, cap, from); }
            act.clear(); key.clear(); for (int n : lens) scan(n, at, h - lb[n]);
            idles = act.size(); for (size_t i = 0; i < dkey.size(); i++) if (dkey[i] < h) { act.push_back(dwho[i]); key.push_back(dbase[i]); }
            int k = act.size(); if (everything || turn == 40 || (k <= 1.6 * A && k >= .6 * A) || (k < A && h > 800)) { mark = h + .5f * t * logf(float(A) / (k + 1)); break; }
            h += t * max(-4.f, min(4.f, logf(float(A) / (k + .02f))));
        }
        now++; for (size_t i = idles; i < act.size(); i++) if (int c = where[act[i]]; stamp[c] != now) { stamp[c] = now; weigh(c, w, -1); }   // measured afresh
        imp.clear();
        for (size_t i = 0; i < act.size(); i++) {           // 1 / chance of being drawn
            double a = (h - (i < idles ? order_price(act[i]) + lb[in.len[act[i]]] : key[i])) / T, p = a > 8 ? 1 : a < -20 ? 2e-9 : 1 - exp(-exp(a));
            imp.push_back(float(1 / p));
        }
        for (int o : member[b]) { act.push_back(o); imp.push_back(1); }
    }
    vector<float> lb_, dkey, dbase; vector<int> dwho;

    // ---- weights of the promising orders, side by side by class: 0 seated elsewhere, n waiting with n items;
    //      and of the members of the batch, by their size
    vector<int> cBeg, cNum, who, klass; vector<double> sum; vector<int> mBeg, mNum, mWho; vector<float> mW;
    vector<int> sPlace;                                     // place of a member among the members
    void settle(int s) {                                    // after an order changed its place in the plan
        int o = sOrd[s], w = where[o], n = in.len[o];
        if (sPlace[s] >= 0) { int p = sPlace[s], q = mBeg[n] + --mNum[n], u = mWho[q]; mW[p] = mW[q]; mWho[p] = u; sPlace[u] = p; mW[q] = 0; sPlace[s] = -1; }
        else if (sW[s]) { int c = klass[s], p = sW[s], q = cBeg[c] + --cNum[c], u = who[q]; W[p] = W[q]; who[p] = u; sW[u] = p; W[q] = 0; sW[s] = 0; }
        if (w == cur) { int p = mBeg[n] + mNum[n]++; sPlace[s] = p; mWho[p] = s; mW[p] = weight(gain[o] - shiftOf[n]) / rat[o]; return; }
        int c = w < 0 ? n : 0, p = cBeg[c] + cNum[c]++; klass[s] = c; who[p] = s; sW[s] = p;
        if (w < 0) { sShift[s] = shiftOf[n]; sMul[s] = sImp[s]; } else { sShift[s] = gain[o]; sMul[s] = float(sigma * sImp[s] * seatValue[w]); }
        set_weight(s);
    }
    void regain() {                                         // orders whose savings changed in the last commit
        for (int o : regained) {
            int s = slot[o]; if (s < 0) continue;
            if (sPlace[s] >= 0) mW[sPlace[s]] = weight(gain[o] - shiftOf[in.len[o]]) / rat[o];
            else if (sW[s] && klass[s] == 0) { sShift[s] = gain[o]; set_weight(s); }
        }
        regained.clear();
    }
    void open(int b) {
        set_prices(); seated = -1;
        value_seats();
        promising(b); enter(b, act, imp); regained.clear();
        klass.assign(nS, 0); sPlace.assign(nS, -1); cBeg.assign(classes, 0); cNum.assign(classes, 0); sum.assign(classes, 0); room_.assign(classes, 0);
        for (int n : lens) { fill_n(mW.begin() + mBeg[n], (mNum[n] + 15) / 16 * 16, 0.f); mNum[n] = 0; }
        room_[0] = nS; for (int s = 0; s < nS; s++) room_[in.len[sOrd[s]]]++;
        int at = 16; for (int c = 0; c < classes; c++) { cBeg[c] = at; at += (room_[c] + 15) / 16 * 16; }
        W.assign(at, 0); who.assign(at, 0);
        for (int s = 0; s < nS; s++) settle(s);
    }
    vector<int> room_;
    static double add_up(const float *p, int n) {
        float s[16] = {}; for (int i = 0; i < n; i += 16) for (int j = 0; j < 16; j++) s[j] += p[i + j];
        double t = 0; for (float x : s) t += x;
        return t;
    }
    void sums() { sum[0] = add_up(&W[cBeg[0]], cNum[0]); for (int c : lens) sum[c] = add_up(&W[cBeg[c]], cNum[c]); }
    double nobody = 1, worth = 0;                            // weight of leaving a seat empty; half units an order is worth besides its items
    double total(const double *w) const { double z = nobody + sum[0]; for (int c : lens) z += w[c] * sum[c]; return z; }
    int draw(const double *w, double u) const {             // -1: nobody, else a slot
        if (u < nobody) return -1;
        u -= nobody;
        for (int c = 0; c < classes; c++) {
            if (!cNum[c]) continue;
            double t = c ? w[c] * sum[c] : sum[0];
            if (u >= t) { u -= t; continue; }
            const float *p = &W[cBeg[c]]; float v = c ? u / w[c] : u; int n = cNum[c], i = 0;
            for (; i + 16 < n; i += 16) { float s = 0; for (int j = 0; j < 16; j++) s += p[i + j]; if (v < s) break; v -= s; }
            for (; i < n - 1; i++) { if (v < p[i]) break; v -= p[i]; }
            return who[cBeg[c] + i];
        }
        return -1;
    }
    static double leavers(const float *p, int n, float r) { // sum of the chances to leave of n members
        float s[16] = {}; int i = 0;
        for (; i + 16 <= n; i += 16) for (int j = 0; j < 16; j++) s[j] += 1 / (1 + p[i + j] * r);
        float t = 0; for (float x : s) t += x;
        for (; i < n; i++) t += 1 / (1 + p[i] * r);
        return t;
    }

    // ---- short lists for refilling a seat in another batch
    struct List { vector<int> ord; vector<float> fac; };
    vector<List> list; vector<double> seatValue, seatSum; vector<int> seatShift; int K = 48;
    vector<pair<float, int>> best_;
    void keep_list() {                                      // on leaving batch cur
        const double *w = bias(count - 2 - target); List &L = list[cur]; L.ord.clear(); L.fac.clear(); auto &v = best_; v.clear();
        for (int c : lens) for (int i = 0; i < cNum[c]; i++) {
            double x = w[c] * W[cBeg[c] + i]; if (x < 1e-12) continue;
            v.push_back({float(-log(x) - gumbel[rng.below(NOISE)]), who[cBeg[c] + i]});
        }
        float h = 1e30f;
        if ((int)v.size() > K) { nth_element(v.begin(), v.begin() + K, v.end()); h = v[K].first; v.resize(K); }
        double *raw = &seatSum[size_t(cur) * classes]; for (int c = 0; c < classes; c++) { raw[c] = 0; seatShift[size_t(cur) * classes + c] = shiftOf[c]; }
        for (auto &[k, s] : v) {
            double x = w[klass[s]] * W[sW[s]], p = 1 - exp(-exp(min(20., h + log(x)))), f = sMul[s] / max(p, 1e-9);
            L.ord.push_back(sOrd[s]); L.fac.push_back(f); raw[klass[s]] += W[sW[s]] / sMul[s] * f;
        }
    }
    void value_seats() {                                    // what an open seat in each batch is worth at today's prices
        const double *w = bias(count - 2 - target);
        for (int b = 0; b < nb; b++) {
            double z = nobody; for (int c : lens) { size_t i = size_t(b) * classes + c; if (seatSum[i] > 0) z += w[c] * seatSum[i] * exp((shiftOf[c] - seatShift[i]) / T); }
            seatValue[b] = z;
        }
    }
    vector<double> cum; vector<int> cst;
    double weigh(int b, const double *w, int x) {           // far weights of the list of b, and of order x
        List &L = list[b]; int n = L.ord.size(); double z = nobody; cum.resize(n + 1); cst.resize(n + 1);
        double *raw = &seatSum[size_t(b) * classes]; for (int c = 0; c < classes; c++) { raw[c] = 0; seatShift[size_t(b) * classes + c] = shiftOf[c]; }
        for (int i = 0; i < n; i++) {
            int o = L.ord[i]; cst[i] = 0;
            if (where[o] < 0 && o != x) { int c = price(b, o), k = in.len[o]; cst[i] = c; double v = weight(c - shiftOf[k]) * L.fac[i]; raw[k] += v; z += v * w[k]; }
            cum[i] = z;
        }
        seatValue[b] = z;
        if (cur >= 0) for (int o : member[b]) if (int q = slot[o]; q >= 0 && klass[q] == 0 && sW[q]) { sMul[q] = float(sigma * sImp[q] * z); set_weight(q); }
        cst[n] = 0; if (x >= 0) { cst[n] = price(b, x); z += weight(cst[n] - shiftOf[in.len[x]]) * w[in.len[x]]; }
        cum[n] = z;
        return z;
    }
    double chance(int over) const { return over <= 0 ? 1 : exp(-over / T); }
    void failed(int s, int c) {                             // an order whose lines are cheap one by one but dear together (the same product twice, or no
        nMis++;                                             // room for both) would be drawn again and again: from the third failure on it gets its true price
        if (++sFail[s] >= 3 && (c < 0 || c - sP[s] > sMore[s])) { sMore[s] = c < 0 ? 400 : c - sP[s]; set_weight(s); }
    }

    int seated = -1; double seatedSum = 0; vector<float> rat;
    void remember(int s, double r) {                        // the draw sum without member s, over the sum with it
        int o = sOrd[s]; rat[o] = max(.1, min(1e6, r)); if (sPlace[s] >= 0) mW[sPlace[s]] = weight(gain[o] - shiftOf[in.len[o]]) / rat[o];
    }
    // ---- one replacement in batch cur, chosen so that something is likely to change
    bool step() {
        flush(); sums();
        int m = member[cur].size(); const double *ws[256]; double zs[256], part[256], all = 0, empty = 0;
        for (int n : lens) { ws[n] = bias(count - n - target); zs[n] = total(ws[n]); }
        if (seated >= 0) { if (sPlace[seated] >= 0) remember(seated, seatedSum / zs[in.len[sOrd[seated]]]); seated = -1; }
        for (int n : lens) all += part[n] = leavers(&mW[mBeg[n]], mNum[n], float(ws[n][n] / zs[n]));
        if (m < limit) { ws[0] = bias(count - target); zs[0] = total(ws[0]); empty = (limit - m) * (zs[0] - nobody) / zs[0]; }
        if (all + empty < 1e-7) { nTry += 1e7; tries += 1e7; return false; }
        tries += limit / (all + empty); nTry += limit / (all + empty); nReal++;
        double u = rng.uniform() * (all + empty); int x = -1, nx = 0, sx = -1;
        if (u < all || m == limit) {
            for (int n : lens) { if (!mNum[n]) continue; nx = n; if (u < part[n]) break; u -= part[n]; }
            const float *p = &mW[mBeg[nx]], r = float(ws[nx][nx] / zs[nx]); int j = 0; float v = u;
            for (; j < mNum[nx] - 1; j++) { float q = 1 / (1 + p[j] * r); if (v < q) break; v -= q; }
            sx = mWho[mBeg[nx] + j]; x = sOrd[sx];
        }
        const double *w = ws[nx]; double z = zs[nx];
        if (x >= 0) {
            double w0 = double(weight(gain[x] - shiftOf[nx])) * w[nx], z0 = z, p0 = z * rat[x] / (z * rat[x] + w0);
            take_out(x); flush(); sums(); z = total(w);
            double p1 = z / (z + w0);
            remember(sx, z / z0);
            if (p1 < p0 && rng.uniform() * p0 >= p1) { nBack++; undo(); return false; }
        }
        int s = draw(w, x >= 0 ? rng.uniform() * z : nobody + rng.uniform() * (z - nobody));
        seated = s; seatedSum = z;
        if (s < 0) { if (x < 0) return false; commit(); unseat(x); settle(sx); regain(); nMove++; return true; }
        int y = sOrd[s], from = where[y], guess = sP[s] + sMore[s];
        if (from < 0) {
            int c = put_near(y);
            if (c < 0 || rng.uniform() >= chance(c - guess)) { failed(s, c); undo(); return false; }
            sMore[s] = sFail[s] = 0; commit(); if (x >= 0) { unseat(x); settle(sx); }
            seat_order(cur, y); settle(s); regain(); nMove++; return true;
        }
        // y sits in another batch, whose seat is then refilled in the same way
        nSteal++;
        int g = gain[y]; g -= take_out(y); int c = put_near(y);
        if (c < 0) { failed(s, c); undo(); return false; }
        int over = c - guess + g; double was = seatValue[from], z2 = weigh(from, w, x), a = z2 / was * exp(-over / T);
        if (a < 1 && rng.uniform() >= a) { failed(s, c); undo(); return false; }
        double v = rng.uniform() * z2; int k = -1, t = -1; List &L = list[from];
        if (v >= nobody) {
            k = lower_bound(cum.begin(), cum.end(), v) - cum.begin(); k = min(k, (int)L.ord.size()); t = k == (int)L.ord.size() ? x : L.ord[k];
            if (t < 0) { nMis++; undo(); return false; }
            int c2 = put_far(from, t);
            if (c2 < 0 || rng.uniform() >= chance(c2 - cst[k])) { nMis++; undo(); return false; }
        }
        sMore[s] = sFail[s] = 0; commit(); nStealOk++; nMove++;
        unseat(y); if (x >= 0) unseat(x);
        seat_order(cur, y); if (t >= 0) { seat_order(from, t); rat[t] = 1; }
        if (x >= 0) settle(sx);
        settle(s);
        if (t >= 0 && t != x && slot[t] >= 0) settle(slot[t]);
        regain();
        return true;
    }

    // ---- the run
    void start(bool longest = false) {                      // seats filled at random, a little biased to cheap orders; or longest orders first
        vector<pair<float, int>> v(in.no);
        for (int o = 0; o < in.no; o++) {
            int c = 0; for (int l = in.first[o]; l < in.first[o + 1]; l++) { int r = in.rfirst[l]; if (r == in.rfirst[l + 1]) { c = 1 << 20; break; } c += in.spot[r].home; }
            v[o] = {longest ? c - 1e6f * in.len[o] : c / float(in.len[o]) - 8 * gumbel[rng.below(NOISE)], o};
        }
        sort(v.begin(), v.end());
        int b = 0;
        for (auto &[e, o] : v) {
            if (count >= target) break;
            int k = 0; while (k < nb && (int)member[b].size() >= limit) { b = (b + 1) % nb; k++; }
            if (k == nb) break;
            if (put_far(b, o) < 0) { undo(); continue; }
            commit(); seat_order(b, o); b = (b + 1) % nb;
        }
        regained.clear();
    }
    void plain_fill() {                                     // a valid plan without any search, for inputs the search cannot handle
        prepare(); start(true); for (int h = 0; h < nb * nz; h++) tidy_hall(h);
        audit(); if (count >= target) snapshot();
    }
    double tries = 0, sigma = .003;
    void run() {
        auto t0 = chrono::steady_clock::now();
        auto secs = [&]() { return chrono::duration<double>(chrono::steady_clock::now() - t0).count(); };
        A = conf.get("A", 150); K = conf.get("K", 24); kappa = conf.get("kappa", .06); lambda = conf.get("lambda", 5); knee = conf.get("knee", 15 / kappa); sigma = conf.get("sigma", .0018);
        const double hot = conf.get("hot", 5), cold = conf.get("cold", 1.5), tail = conf.get("tail", .12), end = conf.get("end", .3), eta = conf.get("eta", .003), most = conf.get("most", 30) * limit;
        worth = conf.get("worth", 0);
        const double feeTop = conf.get("fee", 1), feeSpan = conf.get("feespan", 30);
        const long steps = conf.get("steps", 1000000); const int stint = conf.get("stint", 200), over = conf.get("over", 60), epochs = conf.get("epochs", 400), verbose = conf.get("verbose", 1), check = conf.get("check", 0);
        prepare();
        start(); audit(); regained.clear();
        vector<int> turn(nb); iota(turn.begin(), turn.end(), 0); int at = nb, ep = -1, shown = -1; long done = 0, l1 = 0, l2 = 0, l3 = 0; double l0 = 0;
        while (done < steps) {
            double f = double(done) / steps; int e = min(epochs - 1, int(f * epochs));
            if (e != ep) {
                if (verbose && e * 20 / epochs != shown) {
                    shown = e * 20 / epochs; int os = 0; for (auto &m : member) os += m.size();
                    fprintf(stderr, "%6.2fs T=%6.3f walk=%ld items=%d orders=%d lambda=%.2f  tries=%.0f real=%ld moves=%ld steals=%ld back=%ld mis=%ld best=%ld\n", secs(), T, 2 * walk, count, os, lambda, nTry - l0, nReal - l1, nMove - l2, nStealOk - l3, nBack, nMis, 2 * bestWalk);
                    l0 = nTry; l1 = nReal; l2 = nMove; l3 = nStealOk;
                }
                ep = e; double g = e / (epochs - 1.), m = 1 - tail;
                set_temperature(g <= m ? hot * pow(cold / hot, g / m) : cold * pow(end / cold, (g - m) / tail));
            }
            if (at == nb) { for (int i = nb - 1; i > 0; i--) swap(turn[i], turn[rng.below(i + 1)]); at = 0; }
            int b = turn[at++];
            { double x = max(0., (T - 1) / max(.1, hot - 1)); set_fees(feeTop * x * x, feeSpan); }
            open(b); tries = 0; nStint++;
            int k = 0; for (; k < stint && tries < most; k++) { step(); if (check && k % check == 0) audit_near(); }
            flush(); keep_list(); leave(); regained.clear();
            done += k + over;
            lambda = clamp(lambda + eta * T * max(-20., min(20., double(target - count))), .2, 100.);
            if (count >= target && f > 1 - tail && (bestWalk < 0 || walk < bestWalk)) snapshot();
            if (check) audit();
        }
        if (count >= target && (bestWalk < 0 || walk < bestWalk)) snapshot();
        const int sweeps = conf.get("sweeps", 4);
        for (int i = 0; i < sweeps * nb || (bestWalk < 0 && i < (sweeps + 40) * nb); i++) {      // cool down fully, batch by batch
            if (i >= sweeps * nb) lambda += .2;             // no plan with enough items yet: raise the price of an item until there is one
            set_temperature(.12); int b = i % nb;
            open(b); tries = 0; for (int k = 0; k < stint && tries < most; k++) step();
            flush(); keep_list(); leave(); regained.clear();
            lambda = clamp(lambda + eta * T * max(-20., min(20., double(target - count))), .2, 100.);
            if (count >= target && (bestWalk < 0 || walk < bestWalk)) snapshot();
        }
        audit();
        if (verbose) fprintf(stderr, "%6.2fs end walk=%ld items=%d best=%ld items=%d real=%ld stints=%ld active=%d steals tried %ld done %ld\n", secs(), 2 * walk, count, 2 * bestWalk, bestCount, nReal, nStint, nS, nSteal, nStealOk);
    }
    Plan result() { return best; }
};
