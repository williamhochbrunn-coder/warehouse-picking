// One-round warehouse picking, version 2.  Reads one input (.bin), writes one plan (one JSON line).
//
// The state is a full plan: batches of whole orders, one physical copy per order line, cart routes that
// stay in one zone. The search is simulated annealing whose moves are heat-bath replacements: an order
// leaves its batch, and the seat is refilled by drawing from a short list of orders with the probability
// that their exact price in the current plan gives them. Prices come from "fields": for every route, the
// cheapest detour to every shelf of its zone, kept up to date with vector instructions.
//
// All distances are kept in half units: every closed walk on this grid has even length.
#include "base.hpp"
#include "fields.hpp"
#include "preset.hpp"
#include "search.hpp"
#ifdef PROF
#include "../tools/selfprof.hpp"
#endif

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: pick INPUT.bin PLAN.jsonl [quick|deep] [least] [name=value ...]\n"); return 2; }
#ifdef PROF
    prof_start();
#endif
    Settings conf; bool deep = false, least = false, plain = false;
    for (int i = 3; i < argc; i++) {
        string a = argv[i];
        if (a == "quick") deep = false; else if (a == "deep") deep = true; else if (a == "least") least = true;
        else if (a == "plain") plain = true;                 // development: no preset
        else conf.set(argv[i]);
    }
    Instance in; in.read(argv[1]);
    if (!plain) apply(in, conf, deep, least);
    Plan plan;
    for (int more = 0;; more++) {                            // more batches if the goal cannot be reached
        Search s(in, conf); s.run(); plan = s.result();
        if (!plan.empty()) break;
        in.clear(); Search t(in, conf); t.plain_fill(); plan = t.result();
        if (!plan.empty()) { fprintf(stderr, "pick: the search did not reach the goal; this plan is valid but simple\n"); break; }
        int nb = s.nb; if (long(nb) * in.limit >= in.no || more > 40) die("the goal cannot be reached");
        char u[32]; snprintf(u, 32, "nb=%d", nb + max(1, nb / 10)); conf.set(u); in.clear();
    }
    write_plan(in, plan, argv[2]);
    return 0;
}
