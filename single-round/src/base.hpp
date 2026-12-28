// Input, distances, random numbers, settings, plan output.
#pragma once
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numeric>
#include <string>
#include <vector>
using namespace std;
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
constexpr int CART = 1000;      // volume of one cart
[[noreturn]] inline void die(const char *m) { fprintf(stderr, "pick: %s\n", m); exit(1); }

struct Rng {
    u64 s = 0x9E3779B97F4A7C15ull;
    explicit Rng(u64 seed = 1701) { s ^= seed * 0xD1342543DE82EF95ull; for (int i = 0; i < 8; i++) next(); }
    inline u64 next() {             // xorshift64*
        s ^= s >> 12; s ^= s << 25; s ^= s >> 27;
        return s * 2685821657736338717ull;
    }
    inline u32 below(u32 n) { return u32((u64(u32(next() >> 32)) * n) >> 32); }
    inline double uniform() { return (double(next() >> 11) + .5) * 0x1p-53; }
};

struct Settings {
    vector<pair<string, double>> v;
    void set(const char *a) {
        const char *e = strchr(a, '=');
        if (!e) die("settings are name=value");
        string k(a, e - a); double x = atof(e + 1);
        for (auto &p : v) if (p.first == k) { p.second = x; return; }
        v.push_back({k, x});
    }
    double get(const char *k, double d) const { for (auto &p : v) if (p.first == k) return p.second; return d; }
};

// A shelf position as the program keeps it: x shifted by 50, |y|, and the half (1: y>0, 0: y<0, 2: depot).
struct Pt { u8 x, y, up; };
constexpr Pt DEPOT{50, 0, 2};
template <class A, class B> inline int leg(const A &a, const B &b) {
    int dx = abs(int(a.x) - int(b.x)), s = int(a.y) + int(b.y);
    if (a.up == b.up && a.up != 2) {
        if (!dx) return abs(int(a.y) - int(b.y));
        return dx + min(s, 100 - s);
    }
    return dx + s;
}

struct Stop { u8 x, y, up, d; int c; };          // a stop of a route: place, length of the leg to the next stop, copy
constexpr int MOST = 8;                          // copies considered per order line, nearest to the depot first
struct Copy { int id, sku; Pt p; u16 zone, site; int vol; int line = -1; };   // line: the order line that holds it
struct Ref { u32 at; u16 zone, vol; };          // one copy a line may take: its shelf (numbered over all zones), zone, volume
constexpr u16 HELD = 0x8000;                     // set in vol while another line holds the copy

struct Spot { u16 zone; u8 x, y, up, home, vol, shared; };    // the same copy for the near level: volume in units, rounded up; shared: other lines want it too
// Shelves (or copies) of a zone: the upper half first, then the lower, each padded to 16; or all mixed, with the half in up.
struct Zone { int nu = 0, nl = 0, pu = 0, pl = 0; u8 *x = nullptr, *y = nullptr, *home = nullptr, *up = nullptr; bool mixed = false; };

struct Instance {
    int nsku, ni, no, nz, limit, goal;
    vector<int> len, first, id;                  // order -> number of lines, first line, number in the input; orders are sorted by length
    vector<int> rfirst; vector<Ref> ref; vector<Spot> spot; vector<int> refCopy; vector<int> lineSku;
    vector<int> skuVol, skuFirst;                // requested products only, renumbered; copies are contiguous
    vector<Copy> copy;
    vector<int> cfirst, cref;                    // copy -> the references to it
    vector<int> refLine;
    vector<Zone> zone; vector<u32> base; vector<u8> bytes;   // base[z]: number of the first shelf of zone z
    int stride = 0, maxlen = 0, unit = 1;        // unit: volumes on the near level are multiples of it
    long items = 0;
    void clear() { for (auto &c : copy) c.line = -1; for (auto &r : ref) r.vol &= u16(~HELD); }   // nobody holds anything
    void read(const char *path) {
        FILE *f = fopen(path, "rb"); if (!f) die("cannot open input");
        fseek(f, 0, SEEK_END); long size = ftell(f); fseek(f, 0, SEEK_SET);
        if (size < 32 || size % 4) die("bad input size");
        vector<int32_t> w(size / 4);
        if (fread(w.data(), 4, w.size(), f) != w.size()) die("cannot read input");
        fclose(f);
        nsku = w[0]; ni = w[1]; no = w[2]; nz = w[3]; limit = w[4]; goal = w[5];
        if (w[6] != 0 || w[7] != no) die("this program plans one round only");
        const int32_t *vol = &w[8], *ln = vol + nsku, *it = ln + no, *rq = it + 5L * ni;
        id.resize(no); iota(id.begin(), id.end(), 0); stable_sort(id.begin(), id.end(), [&](int a, int b) { return ln[a] < ln[b]; });
        len.resize(no); for (int o = 0; o < no; o++) len[o] = ln[id[o]];
        first.resize(no + 1); first[0] = 0;
        for (int o = 0; o < no; o++) { if (len[o] < 1) die("empty order"); first[o + 1] = first[o] + len[o]; maxlen = max(maxlen, len[o]); }
        items = first[no];
        if (8L + nsku + no + 5L * ni + items != (long)w.size()) die("bad input length");
        vector<int> local(nsku, -1); int ns = 0;
        lineSku.resize(items);
        vector<long> begin(no + 1, 0); for (int o = 0; o < no; o++) begin[o + 1] = begin[o] + ln[o];
        vector<int> want(items); for (int o = 0; o < no; o++) for (int i = 0; i < len[o]; i++) want[first[o] + i] = rq[begin[id[o]] + i];
        for (long l = 0; l < items; l++) { int a = want[l]; if (a < 0 || a >= nsku) die("unknown product"); if (local[a] < 0) { local[a] = ns++; skuVol.push_back(vol[a]); } lineSku[l] = local[a]; }
        // copies of requested products, product by product, nearest first
        skuFirst.assign(ns + 1, 0);
        for (int i = 0; i < ni; i++) { int a = local[it[5L * i + 1]]; if (a >= 0) skuFirst[a + 1]++; }
        for (int a = 0; a < ns; a++) skuFirst[a + 1] += skuFirst[a];
        copy.resize(skuFirst[ns]);
        vector<int> at(skuFirst.begin(), skuFirst.end() - 1);
        for (int i = 0; i < ni; i++) {
            const int32_t *r = it + 5L * i; int a = local[r[1]]; if (a < 0) continue;
            int y = r[2], x = r[3], z = r[4];
            if (x == 0 || y == 0 || abs(x) > 49 || abs(y) > 49 || z < 0 || z >= nz) die("shelf position outside the grid this program knows");
            if (r[0] != i) die("item numbers are not in order");
            Copy &c = copy[at[a]++];
            c.id = r[0]; c.sku = a; c.p = Pt{u8(x + 50), u8(abs(y)), u8(y > 0)}; c.zone = z; c.vol = skuVol[a];
        }
        for (int a = 0; a < ns; a++)
            sort(copy.begin() + skuFirst[a], copy.begin() + skuFirst[a + 1], [](const Copy &a, const Copy &b) {
                int d = leg(DEPOT, a.p), e = leg(DEPOT, b.p); return d != e ? d < e : a.id < b.id; });
        // shelves that hold them
        zone.resize(nz);
        vector<vector<int>> cell(nz);
        for (auto &c : copy) cell[c.zone].push_back(((1 - c.p.up) << 16) | (c.p.x << 8) | c.p.y);
        for (int z = 0; z < nz; z++) {
            auto &v = cell[z]; sort(v.begin(), v.end()); v.erase(unique(v.begin(), v.end()), v.end());
            int nu = lower_bound(v.begin(), v.end(), 1 << 16) - v.begin();
            zone[z].nu = nu; zone[z].nl = v.size() - nu;
            zone[z].pu = (nu + 15) / 16 * 16; zone[z].pl = (zone[z].nl + 15) / 16 * 16;
            stride = max(stride, zone[z].pu + zone[z].pl);
        }
        stride = max(stride, 16);
        base.assign(nz + 1, 0); for (int z = 0; z < nz; z++) base[z + 1] = base[z] + zone[z].pu + zone[z].pl;
        bytes.assign(size_t(nz) * stride * 3 + 64, 0);
        u8 *p = (u8 *)((uintptr_t(bytes.data()) + 63) / 64 * 64);
        for (int z = 0; z < nz; z++) {
            Zone &g = zone[z]; g.x = p; g.y = p + stride; g.home = p + 2 * stride; p += 3 * stride;
            auto put = [&](int at, int n, int pad, int from) {
                for (int i = 0; i < pad; i++) {
                    int v = n ? cell[z][from + min(i, n - 1)] : (50 << 8) | 1;
                    g.x[at + i] = (v >> 8) & 255; g.y[at + i] = v & 255;
                    g.home[at + i] = abs(int(g.x[at + i]) - 50) + g.y[at + i];
                }
            };
            put(0, g.nu, g.pu, 0); put(g.pu, g.nl, g.pl, g.nu);
        }
        for (auto &c : copy) {
            Zone &g = zone[c.zone]; auto &v = cell[c.zone];
            int k = lower_bound(v.begin(), v.end(), ((1 - c.p.up) << 16) | (c.p.x << 8) | c.p.y) - v.begin();
            c.site = k < g.nu ? k : g.pu + k - g.nu;
        }
        // references; volumes in one byte: exact when nearly all products are below 255
        for (;; unit *= 2) { long big = 0; for (int a : lineSku) big += skuVol[a] <= CART && skuVol[a] > 254 * unit; if (big * 1000 <= items) break; }
        rfirst.resize(items + 1); rfirst[0] = 0;
        for (long l = 0; l < items; l++) rfirst[l + 1] = rfirst[l] + (skuVol[lineSku[l]] > CART ? 0 : min(MOST, skuFirst[lineSku[l] + 1] - skuFirst[lineSku[l]]));   // none: the order cannot be served
        ref.resize(rfirst[items]); spot.resize(ref.size()); refCopy.resize(ref.size()); refLine.resize(ref.size());
        cfirst.assign(copy.size() + 1, 0);
        for (long l = 0; l < items; l++) {
            int r = rfirst[l];
            for (int c = skuFirst[lineSku[l]]; r < rfirst[l + 1]; c++, r++) {
                ref[r] = Ref{base[copy[c].zone] + copy[c].site, copy[c].zone, u16(min(copy[c].vol, 0x7fff))};
                spot[r] = Spot{copy[c].zone, copy[c].p.x, copy[c].p.y, copy[c].p.up, u8(leg(DEPOT, copy[c].p)), u8(min(255, (copy[c].vol + unit - 1) / unit)), 0};
                refCopy[r] = c; refLine[r] = l; cfirst[c + 1]++;
            }
        }
        for (size_t c = 0; c < copy.size(); c++) cfirst[c + 1] += cfirst[c];
        cref.resize(ref.size());
        vector<int> q(cfirst.begin(), cfirst.end() - 1);
        for (size_t r = 0; r < ref.size(); r++) cref[q[refCopy[r]]++] = r;
        for (size_t r = 0; r < ref.size(); r++) spot[r].shared = cfirst[refCopy[r] + 1] - cfirst[refCopy[r]] > 1;
    }
};

struct PlanBatch { vector<int> orders; vector<vector<int>> routes; };   // routes hold copy indices
typedef vector<PlanBatch> Plan;
inline long walk_of(const Instance &in, const vector<int> &r) {
    long s = 0; Pt a = DEPOT;
    for (int c : r) { s += leg(a, in.copy[c].p); a = in.copy[c].p; }
    return s + leg(a, DEPOT);
}
inline void write_plan(const Instance &in, const Plan &plan, const char *path) {
    FILE *f = fopen(path, "w"); if (!f) die("cannot write plan");
    fputc('[', f); bool fb = true;
    for (auto &b : plan) {
        if (b.orders.empty()) continue;
        fputs(fb ? "[[" : ",[[", f); fb = false;
        for (size_t i = 0; i < b.orders.size(); i++) fprintf(f, i ? ",%d" : "%d", in.id[b.orders[i]]);
        fputs("],[", f); bool fr = true;
        for (auto &r : b.routes) {
            if (r.empty()) continue;
            fputs(fr ? "[" : ",[", f); fr = false;
            for (size_t i = 0; i < r.size(); i++) fprintf(f, i ? ",%d" : "%d", in.copy[r[i]].id);
            fputc(']', f);
        }
        fputs("]]", f);
    }
    fputs("]\n", f);
    if (fclose(f)) die("cannot write plan");
}
