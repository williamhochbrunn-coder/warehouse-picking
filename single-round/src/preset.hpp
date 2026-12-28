// Settings for each kind of warehouse. The kind is read off the input itself: items to pick, orders per batch, zones.
// They were tuned on inputs we generated ourselves (seeds 101 and 201), never on the published tests.
#pragma once
#include "base.hpp"

struct Preset {
    double hot, cold, tail, end;                         // cooling: hot to cold, then a tail (share of the steps) down to end
    double fee, span;                                    // extra price of a stop on a short route while hot
    int A, stint, K;                                     // promising orders, moves per visit, length of the refill lists
    double sigma, worth, lambda;                         // how often orders of other batches are offered; what a filled seat is worth; first price of an item
    double steps;                                        // moves for each seat in the plan
};
struct Size { double per, perLeast; };                   // items per seat, which sets the number of batches; the same for the least walking
inline int kind(const Instance &in) { return (in.goal > 8000 ? 4 : 0) + (in.limit > 120 ? 1 : in.nz > 25 ? 0 : in.nz > 5 ? 2 : 3); }
inline const char *kind_name(int k) { static const char *n[] = {"M", "M250", "M10", "M3", "L", "L250", "L10", "L3"}; return n[k]; }
inline const Preset &preset(int k, bool deep) {
    static const Preset p[8][2] = {
        //  hot   cold  tail  end   fee  span   A stint  K  sigma worth lambda steps
        {{5.90, 1.90, .120, .40, 2.30, 31, 110, 120, 16, .004, 1.5, 11., 2800}, {4.90, 1.55, .110, .35, 2.30, 31, 160, 155, 16, .004, 1.5, 11., 27000}},   // M
        {{6.40, 1.90, .080, .40, 1.70, 18, 320, 240, 40, .006, 0.0, 4.0, 1800}, {5.60, 1.65, .080, .35, 1.60, 18, 380, 280, 40, .006, 0.0, 4.0, 16500}},   // M250
        {{4.50, 1.70, .090, .35, 1.25, 30, 110, 140, 16, .004, 1.5, 6.0, 2500}, {3.60, 1.30, .100, .30, 1.00, 30, 150, 160, 16, .004, 1.5, 6.0, 22000}},   // M10
        {{3.40, 1.27, .130, .25, 0.70, 20,  90, 205, 28, .008, 3.0, 4.0, 2500}, {2.80, 1.05, .130, .20, 0.50, 20, 135, 235, 28, .008, 3.0, 4.0, 20500}},   // M3
        {{4.80, 1.75, .095, .40, 4.00, 28, 220, 185,  7, .002, 0.0, 12., 4200}, {4.60, 1.70, .095, .35, 4.00, 28, 280, 200,  8, .002, 0.0, 12., 38000}},   // L
        {{4.60, 1.75, .120, .40, 0.90, 25, 550, 600, 35, .003, 0.0, 5.0, 3700}, {4.50, 1.65, .120, .35, 0.90, 25, 600, 600, 35, .003, 0.0, 5.0, 33000}},   // L250
        {{2.85, 1.30, .160, .25, 0.13, 28, 190, 370, 14, .005, 0.0, 4.0, 8000}, {2.80, 1.25, .160, .22, 0.13, 28, 230, 370, 14, .005, 0.0, 4.0, 45000}},   // L10
        {{2.55, 0.70, .110, .18, 0.10, 28, 200, 275, 75, .200, 2.0, 2.0, 6500}, {2.55, 0.70, .110, .16, 0.10, 28, 230, 280, 75, .200, 2.0, 2.0, 45000}},   // L3
    };
    return p[k][deep];
}
inline Size size_of(int k) {
    static const Size s[8] = {{2.25, 2.335}, {2.20, 2.20}, {2.25, 2.33}, {2.29, 2.33}, {2.225, 2.225}, {2.21, 2.21}, {2.172, 2.172}, {2.145, 2.145}};
    return s[k];
}
// Items beyond the minimum: a few everywhere; with very few zones more, because the best published program picks more there too.
inline int extra_items(const Instance &in) { return in.nz > 5 ? 3 : int(min(.02 * in.goal, 2.1 * in.limit)); }

inline void apply(const Instance &in, Settings &conf, bool deep, bool least) {
    const int k = kind(in); const Preset &p = preset(k, deep); const Size s = size_of(k);
    auto put = [&](const char *k, double v) { if (std::isnan(conf.get(k, NAN))) { char t[64]; snprintf(t, 64, "%s=%.17g", k, v); conf.set(t); } };
    put("hot", p.hot); put("cold", p.cold); put("tail", p.tail); put("end", p.end); put("fee", p.fee); put("feespan", p.span);
    put("A", p.A); put("stint", p.stint); put("K", p.K); put("sigma", p.sigma); put("worth", least ? 0 : p.worth); put("lambda", p.lambda);
    put("extra", least ? 0 : extra_items(in));
    const int nb = max(1, int(ceil((in.goal + conf.get("extra", 0)) / (least ? s.perLeast : s.per) / in.limit))); put("nb", nb);
    put("steps", ceil(conf.get("nb", nb) * in.limit * p.steps));
}
