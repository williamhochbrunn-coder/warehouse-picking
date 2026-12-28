// The reference: F1's own rule, played on what has been released so far, one round at a time. It tells how many orders
// F1 would have finished and left open by now, of each size, and how long they waited. It gets only stock and orders that
// this program has already been given, and it never needs more, because this program never picks fewer items than it does.
// F1 breaks ties by record numbers that an online program is not shown: between equal orders the later one first, between
// equal copies on the shelf the opening stock first and then by number. Here every copy of the reference draws its own:
// a private order among the orders released together, and among the later stock. So several copies give several equally
// likely courses of F1, and their mean lies closer to its expected course than any one of them.
#pragma once
#include "f1.hpp"
#include "core.hpp"
struct Released {                                        // everything released so far, in order of release
    vector<f1x::Item> stock;                             // first the opening stock, then the chain
    int extras=0;                                        // copies in the opening stock that are not in the chain
    vector<int> size,first,sku;                          // orders: size, position of first line; article per line
    vector<int> vol;
};
struct Reference {
    int zones,cap,goal,tie; bool edge;
    vector<vector<int>> avail; vector<f1x::Job*> open;
    vector<f1x::Item> own;                               // the same stock with this copy's tie-breaking keys
    int head=0,issued=0,due=0;                           // chain items and orders it has been given; items it may see now
    long picked=0; int left=0,by[7]={}; long fin[7]={},wait[7]={};   // items picked; orders open; by size: open, finished, rounds waited
    Reference(int skus,int z,int c,int g,int tie_):zones(z),cap(c),goal(g),tie(tie_),edge(!(z==10||z==3)){avail.resize(skus);}
    ~Reference(){for(auto *o:open)delete o;}
    static uint64_t mix(uint64_t x){x^=x>>30;x*=0xbf58476d1ce4e5b9ull;x^=x>>27;x*=0x94d049bb133111ebull;return x^(x>>31);}
    void step(const Released &R,int now){                // now: only to date the orders, for their ages
        for(size_t i=own.size();i<R.stock.size();i++){
            own.push_back(R.stock[i]);
            own.back().key=int(i)<R.extras?100000000000L+long(i):101000000000L+long(mix(i*0x9E3779B97F4A7C15ull+tie)%890000000000ull);
        }
        if(!now){for(int i=0;i<R.extras;i++)avail[own[i].sku].push_back(i);due=int(R.stock.size())-R.extras;}
        assert(R.extras+due<=(int)R.stock.size());
        for(int j=head;j<due;j++)avail[own[R.extras+j].sku].push_back(R.extras+j);
        head=due;
        while(issued<(int)R.size.size() && R.first[issued]+R.size[issued]<=head){
            const int i=issued++;auto *o=new f1x::Job;o->id=i;o->rank=(1000000L-now)*100000+long(mix((i+7)*0xD6E8FEB86659FD93ull+tie)%100000);o->arrival=now;
            for(int j=0;j<R.size[i];j++)o->articles.push_back(R.sku[R.first[i]+j]);
            open.push_back(o);
        }
        f1x::Engine e(own,R.vol,avail,open,zones,cap,goal,now,edge?24:0,!edge,edge||goal==25000?192:0);
        int count=0;for(auto &b:e.Solve())for(auto &r:b.routes)count+=r.size();
        due+=count;picked+=count;
        vector<f1x::Job*> keep;std::fill(by,by+7,0);
        for(auto *o:open){const int k=o->articles.size();if(o->done){fin[k]++;wait[k]+=now-o->arrival;delete o;}else{keep.push_back(o);by[k]++;}}
        open=keep;left=open.size();
    }
};
