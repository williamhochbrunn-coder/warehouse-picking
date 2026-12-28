// One round's problem as the search sees it, and the plan it returns.
#pragma once
#include "core.hpp"
struct Order1 {int n; int a[6]; int rew; bool must;};       // articles; reward in eighths of a distance unit; must: at the deadline
struct Copy1 {int16_t x,y; int a,z,v; int phi;};            // shelf place, article, zone, volume; discount in eighths
struct Problem {
    int zones,limit,floor,target,B;                         // batch limit, items that must be picked, items aimed at, batches
    vector<Order1> ord; vector<Copy1> cop; vector<int> as;  // copies sorted by article; as: first copy of each article
    int orders=0;                                           // orders that must be finished
};
struct Batch1 {vector<int> orders; vector<vector<int>> walks;};  // indices into ord and cop
using Plan1=vector<Batch1>;
