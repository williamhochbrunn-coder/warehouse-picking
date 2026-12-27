// Single-threaded order selection, allocation, batching and picking.
// stdin: numeric data from run.py. Output: batches of order IDs and routes.
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numeric>
#include <random>
#include <string>
#include <vector>
using namespace std;
constexpr int INF = 1000000;
struct Item { int x,y,z,art,vol; };
struct Order { int n; int a[6]; };
struct Batch {
    vector<int> orders;
    struct Route {int z,load; vector<int> seq;};
    vector<Route> routes;
};
int goal,limit,cap,nz=0,depot;
vector<Item> stock;
vector<Order> orders;
vector<vector<int>> copies;
vector<vector<int>> in_zone;
vector<char> taken,assigned;
vector<int> active;
mt19937 rng(1701);
using Clock=chrono::steady_clock;
auto start=Clock::now();
double elapsed() {return chrono::duration<double>(Clock::now()-start).count();}
void read_data() {
    int A,N,M;
    cin>>A>>N>>M>>goal>>limit>>cap;
    vector<int> vol(A);
    for(int &v:vol) cin>>v;
    orders.resize(N); assigned.resize(N);
    vector<bool> relevant(A);
    for(Order& o:orders) {
        cin>>o.n;
        assert(o.n<=6 && o.n>=1);
        for(int j=0;j<o.n;j++) {
            cin>>o.a[j]; relevant[o.a[j]]=true;
        }
    }
    stock.resize(M+1); depot=M; copies.resize(A); taken.resize(M);
    for(int i=0;i<M;i++) {
        Item &s=stock[i]; cin>>s.art>>s.z>>s.x>>s.y;
        s.vol=vol[s.art]; nz=max(nz,s.z+1);
        if(relevant[s.art]) copies[s.art].push_back(i);
    }
    assert(cin);
    in_zone.resize(nz);
    for(int a=0;a<A;a++) if(relevant[a]) {
        active.push_back(a);
        for(int i:copies[a]) in_zone[stock[i].z].push_back(i);
    }
}
int dist(int i,int j) {
    const auto &a=stock[i], &b=stock[j];
    if(a.x==b.x) return abs(a.y-b.y);
    int d=abs(a.y)+abs(b.y);
    if(a.y*b.y>0) d=min(d,100-d);
    return abs(a.x-b.x)+d;
}
int length(const Batch &b) {
    int sum=0;
    for(auto &r:b.routes) {
        int a=depot;
        for(int i:r.seq) {sum+=dist(a,i); a=i;}
        sum+=dist(a,depot);
    }
    return sum;
}
int units(const Batch &b) {
    int n=0;
    for(int o:b.orders) n+=orders[o].n;
    return n;
}
void polish(vector<int>& t) {
    int n=t.size();
    bool change=true;
    while(change) {
        change=false;
        for(int i=0;i+1<n;i++) for(int j=i+1;j<n;j++) {
            int l=i?t[i-1]:depot,r=j+1<n?t[j+1]:depot;
            if(dist(l,t[i])+dist(t[j],r)>dist(l,t[j])+dist(t[i],r)) {
                reverse(t.begin()+i,t.begin()+j+1); change=true;
            }
        }
    }
}
struct Place {
    int extra=INF, item=-1, route=-1,pos=0;
};
// Best extension of one of the current walks, or a new walk in this zone.
Place insert_cost(const Batch &b, int i, const vector<int> &routes) {
    const auto &s=stock[i];
    Place best{2*(abs(s.x)+abs(s.y)),i,-1,0};
    for(int k:routes) {
        const auto &r=b.routes[k];
        if(s.vol+r.load>cap) continue;
        int a=depot,left=dist(a,i);
        for(int j=0;j<=(int)r.seq.size();j++) {
            int next=j==(int)r.seq.size()?depot:r.seq[j];
            int right=dist(i,next), delta=left+right-dist(a,next);
            if(delta<best.extra) best={delta,i,k,j};
            a=next;left=right;
        }
    }
    return best;
}
void add_item(Batch &b, Place p,vector<int>& routes) {
    const auto &s=stock[p.item];
    if(p.route<0) {
        routes.push_back(b.routes.size());
        b.routes.push_back({s.z,s.vol,{p.item}});
    } else {
        auto &r=b.routes[p.route];
        r.load+=s.vol;
        r.seq.insert(r.seq.begin()+p.pos,p.item);
        polish(r.seq);
    }
    assert(!taken[p.item]); taken[p.item]=1;
}
// Cache each available copy's detour. A change only affects its own zone.
struct Market {
    vector<int> price, detour;
    vector<vector<int>> track;
    Market():price(copies.size()),detour(stock.size()),track(nz){}
    void quote(int a) {
        int p=INF;
        for(int i:copies[a]) p=min(p,detour[i]);
        price[a]=p;
    }
    void open(const Batch& b) {
        for(auto& t:track) t.clear();
        for(int k=0;k<(int)b.routes.size();k++) track[b.routes[k].z].push_back(k);
        for(int a:active) {
            for(int i:copies[a])
                detour[i]=taken[i]?INF:insert_cost(b,i,track[stock[i].z]).extra;
            quote(a);
        }
    }
    void update(const Batch& b,int z) {
        for(int i:in_zone[z]) {
            int delta=taken[i]?INF:insert_cost(b,i,track[z]).extra;
            if(delta!=detour[i]) {
                detour[i]=delta;
                quote(stock[i].art);
            }
        }
    }
    void commit(Batch& b,int id) {
        const auto& o=orders[id];
        b.orders.push_back(id);
        assigned[id]=1;
        int zones[6];
        for(int j=0;j<o.n;j++) {
            Place best;
            for(int i:copies[o.a[j]]) if(!taken[i]) {
                auto p=insert_cost(b,i,track[stock[i].z]);
                if(p.extra<best.extra) best=p;
            }
            assert(best.item!=-1);
            zones[j]=stock[best.item].z;
            add_item(b,best,track[zones[j]]);
        }
        for(int j=0;j<o.n;j++) update(b,zones[j]);
    }
    int pick(int left, int fee) {
        int best=-1; double low=1e10;
        for(int i=0;i<(int)orders.size();i++) if(!assigned[i]) {
            const auto &o=orders[i];
            int cost=fee;
            for(int j=0;j<o.n;j++) cost+=price[o.a[j]];
            double rate=double(cost)/min(o.n,left);
            if(rate<low) {best=i;low=rate;}
        }
        return best;
    }
};
using Plan=vector<Batch>;
void save(const Plan& plan,string path) {
    ofstream out(path);
    auto ids=[&](const vector<int>& t) {
        out<<"[";
        for(int k=0;k<(int)t.size();k++) out<<(k?",":"")<<t[k];
        out<<"]";
    };
    out<<"[";
    bool first=true;
    for(auto& b:plan) {
        if(!first) out<<",";
        first=false;
        out<<"\n["; ids(b.orders); out<<",[";
        for(int j=0;j<(int)b.routes.size();j++) {
            if(j) out<<",";
            ids(b.routes[j].seq);
        }
        out<<"]]";
    }
    out<<"\n]\n";
    assert(out.good());
}
int report(const Plan &plan,string tag) {
    int walk=0,pieces=0;
    for(auto &b:plan) {walk+=length(b);pieces+=units(b);}
    cerr<<elapsed()<<"s "<<tag<<" batches="<<plan.size()<<" items="<<pieces<<" distance="<<walk<<"\n";
    return walk;
}
#include "refine.hpp"
int main(int argc,char **argv) {
    if(argc<2) {cerr<<"Usage: solve OUTPUT.json [fee [trials [temperature]]] < CASE.in\n";return 2;}
    ios::sync_with_stdio(false);cin.tie(nullptr);
    read_data();
    Market m;
    Plan plan;
    int left=goal;
    while(left>0) {
        Batch b; m.open(b);
        while((int)b.orders.size()<limit && left>0) {
            int id=m.pick(left,argc>2?stoi(argv[2]):0);
            assert(id>=0);
            m.commit(b,id); left-=orders[id].n;
        }
        plan.push_back(std::move(b));
    }
    report(plan,"grow");
    save(plan,argv[1]);
    if(argc>3) {
        Search s(plan);
        s.run(plan,stoi(argv[3]),argc>4?stod(argv[4]):8.);
        report(plan,"exchanges"); save(plan,argv[1]);
    }
}
