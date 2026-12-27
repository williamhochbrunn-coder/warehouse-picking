// Online adaptation of solve.cpp and refine.hpp. One process per history.
// stdin: dimensions/volumes followed by *increments* only. stdout: verify.py JSONL.
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numeric>
#include <random>
#include <vector>
#include <sys/resource.h>
using namespace std;
using Clock=chrono::steady_clock;
using Time=Clock::time_point;
double seconds(Time a){return chrono::duration<double>(Clock::now()-a).count();}
int get(){int x; if(fread(&x,4,1,stdin)!=1) abort();return x;}
int zones,limit,goal;
constexpr int INF=1000000, due=12;
struct Pos {int x,y;};
struct Unit {Pos p; int id,a,z,v; bool used=false;};
struct Order {int id,n,born; array<int,6> sku{};};
using Batch=pair<vector<int>,vector<vector<int>>>;
using Plan=vector<Batch>;
vector<int> volume;
vector<vector<Unit>> inventory;
vector<Order> waiting;
int now,serial;
mt19937 rng(1701);
int draw(int n){return int((uint64_t(rng())*n)>>32);}
double uniform(){return (rng()+.5)/4294967296.;}
struct Settings {int steps=240000, sample=180, ranks=5; double age=2.5, weight=.20, heat=9, bulk=0, tournament=50;};
Settings conf;

// Exact directed vertical contribution on a change of aisle, including the
// exceptional departure from row zero to row -50 in the reference scoring.
int via[101][101];
int dist(Pos a,Pos b) {
    return a.x==b.x?abs(a.y-b.y):abs(a.x-b.x)+via[50+a.y][50+b.y];
}
struct Visit {Pos p; int id,d;}; // d to successor
struct Walk {
    int load=0;
    vector<Visit> path={{{0,0},0,0},{{0,0},0,0}};
    void fix(int j){path[j].d=dist(path[j].p,path[j+1].p);}
    void put(int k,const Unit &u,int i){
        load+=u.v;
        path.insert(path.begin()+k,{u.p,i,0});
        fix(k-1);fix(k);
    }
    int erase(int k,const Unit &u){
        load-=u.v;
        int old=path[k-1].d+path[k].d;
        path.erase(path.begin()+k);
        fix(k-1);
        return path[k-1].d-old;
    }
};
struct Place {int cost=INF,id=-1,r=-1,k=1;};
struct Req {
    int ix,n,age;
    int a[6],bound[6];
    int loc=-1;
    double reward=0;
};
struct Search {
    vector<Req> req;
    vector<Unit> stock{Unit{}};
    vector<int> item_article{0};
    vector<vector<int>> copies;
    vector<vector<Walk>> hall;
    vector<int> slot;
    int nb=0,end=0,target,walking=0,count=0;
    double reward=0;
    int n(int o){return o<0?0:req[o].n;}
    double benefit(int o){return o<0?0:req[o].reward;}
    Search(const vector<int> &group,int quota):target(quota){
        // Flatten just the copies of currently requested SKUs.
        vector<int> local(volume.size(),-1);
        for(int ix:group){
            auto &o=waiting[ix];
            Req r{};r.ix=ix;r.n=o.n;r.age=now-o.born;
            for(int j=0;j<o.n;j++){
                int a=o.sku[j];
                if(local[a]<0){
                    local[a]=copies.size(); auto &v=copies.emplace_back();
                    for(auto &s:inventory[a]) {
                        v.push_back(stock.size());
                        item_article.push_back(local[a]);stock.push_back(s);
                    }
                    assert(!v.empty());
                }
                r.a[j]=local[a];
                int best=INF;
                for(int i:copies[r.a[j]]){
                    auto p=stock[i].p;
                    best=min(best,abs(p.x)+2*min(abs(p.y),50-abs(p.y)));
                }
                r.reward+=conf.weight*(best-32)+conf.bulk*(volume[a]-40);
            }
            r.reward+=conf.age*o.n*(r.age-4);
            req.push_back(r);
        }
    }
    // Cheapest extension, including opening a fresh container in this zone.
    void quote(int b,int i,Place &p) const {
        auto &u=stock[i]; auto &ws=hall[b*zones+u.z];
        Pos x=u.p;
        int home=dist({},x),base=home+dist(x,{});
        if(base<p.cost)p={base,i,-1,1};
        for(int j=0;j<(int)ws.size();j++){
            auto &w=ws[j]; if(w.load+u.v>1000)continue;
            int left=home;
            for(int k=1;k<(int)w.path.size();k++){
                auto y=w.path[k].p;
                int right=dist(x,y),d=left+right-w.path[k-1].d;
                if(d<p.cost || (d==p.cost && p.r<0)){
                    p={d,i,j,k};
                    if(d==0)return;
                }
                left=right; // non-depot endpoints have symmetric distance
            }
        }
    }
    Place best(int b,int a){
        Place p;
        for(int i:copies[a])if(!stock[i].used)quote(b,i,p);
        return p;
    }
    struct Edit {int z,r,k,i; bool add;};
    Edit edits[24]; int tail,delta;
    void apply(Edit e,bool add){
        auto &u=stock[e.i];auto &w=hall[e.z][e.r];
        u.used=add;
        if(add)w.put(e.k,u,e.i);
        else w.erase(e.k,u);
    }
    void remove(int b,int o){
        for(int j=0;j<n(o);j++){
            int i=req[o].bound[j];auto &u=stock[i];
            int z=b*zones+u.z;
            auto &ws=hall[z];
            int r=0;
            for(;r<(int)ws.size();r++){
                auto &w=ws[r];
                int k=1;
                while(k<(int)w.path.size() && w.path[k].id!=i)++k;
                if(k==(int)w.path.size())continue;
                edits[tail++]={z,r,k,i,false};
                delta+=w.erase(k,u);u.used=false;
                break;
            }
            assert(r<(int)ws.size());
        }
    }
    bool place(int b,int o,int stop){
        if(o<0)return true;
        int m=n(o),l=draw(m);
        for(int j=0;j<m;j++){
            if(l==m)l=0;
            auto p=best(b,req[o].a[l++]);
            delta+=p.cost;
            if(delta>stop || p.id<0)return false;
            int z=b*zones+stock[p.id].z;
            if(p.r<0){
                p.r=hall[z].size();hall[z].emplace_back();
            }
            edits[tail++]={z,p.r,p.k,p.id,true};
            apply(edits[tail-1],true);
        }
        return true;
    }
    // Start with complete orders. Sample detours in the current batch.
    // All orders at the deadline must enter, even beyond the item floor.
    void grow(){
        vector<int> pool(req.size());
        iota(pool.begin(),pool.end(),0);
        auto it=partition(pool.begin(),pool.end(),[&](int o){return req[o].age>=due;});
        // Every trade that would drop a mandatory order is rejected.
        int must=it-pool.begin();
        while(count<target || must){
            int b=nb++; hall.resize(nb*zones);
            int urgent=goal==2500?must:max(1,(must*limit*3+max(0,target-count)-1)/max(1,target-count));
            for(int s=0;s<limit && (count<target || must);s++){
                // In large pools spread the urgent prefix over batches, but
                // clear it first when the remaining quota is small.
                int pick=0,avail=must && (s<urgent || count+6*must>=target)?must:pool.size();
                double low=1e30;
                for(int k=0;k<min(conf.sample,avail);k++){
                    int t=avail<=conf.sample?k:draw(avail);
                    auto &r=req[pool[t]];
                    double val=10-r.reward;
                    for(int j=0;j<r.n;j++)val+=best(b,r.a[j]).cost;
                    val/=r.n;
                    if(val<low){pick=t;low=val;}
                }
                int o=pool[pick];auto &r=req[o];
                if(pick<must){swap(pool[pick],pool[--must]);pick=must;}
                pool[pick]=pool.back();pool.pop_back();
                tail=delta=0;
                if(!place(b,o,INF))abort();
                for(int j=0;j<tail;j++)r.bound[j]=edits[j].i;
                walking+=delta;count+=r.n;reward+=r.reward;
                r.loc=slot.size();slot.push_back(o);
            }
        }
        end=nb*limit;
        slot.resize(end,-1);
        for(int o:pool){req[o].loc=slot.size();slot.push_back(o);}
    }
    vector<vector<int>> cheap;
#include "rank.hpp"
    int offer(int b){
        auto &v=cheap[b];
        return v.empty()?draw(end):req[v[draw(1+draw(v.size()))]].loc;
    }
    // Rank possible outgoing orders using current single-unit removal savings.
    double waste(int j,double price){
        int o=slot[j];
        if(o<0)return 0;
        auto &q=req[o];
        double val=-q.reward-price*q.n;
        int b=j/limit;
        for(int l=0;l<q.n;l++){
            int i=q.bound[l]; auto &ws=hall[b*zones+stock[i].z];
            for(auto &w:ws){
                auto &t=w.path;int k=1;
                while(k<(int)t.size() && t[k].id!=i)++k;
                if(k==(int)t.size())continue;
                val+=t[k-1].d+t[k].d-dist(t[k-1].p,t[k+1].p);
                break;
            }
        }
        return val;
    }
    void relocate(int j,double temp){
        int o=slot[j]; if(o<0)return;
        auto &q=req[o];int b=j/limit,l=draw(q.n);
        int i=q.bound[l];
        auto &u=stock[i];
        int z=b*zones+u.z;
        auto &ws=hall[z];
        for(int r=0;r<(int)ws.size();r++){
            auto &w=ws[r];int k=1;
            while(k<(int)w.path.size() && w.path[k].id!=i)++k;
            if(k==(int)w.path.size())continue;
            int d=w.erase(k,u);
            Place p;
            if(draw(4))u.used=false;
            for(int id:copies[item_article[i]])if(!stock[id].used)quote(b,id,p);
            if(p.id>=0 && d+p.cost <= -temp*log(uniform())){
                u.used=false;
                auto &next=stock[p.id];
                int h=b*zones+next.z;
                if(p.r<0){p.r=hall[h].size();hall[h].emplace_back();}
                apply({h,p.r,p.k,p.id,true},true);
                q.bound[l]=p.id; walking+=d+p.cost;
            }else{
                u.used=true; w.put(k,u,i);
            }
            return;
        }
    }
    int localstep=0,localbatch=0;
    // Only the selected/unselected boundary changes service reward. Accept
    // temporary quota deficits with a quadratic penalty during the search.
    // Only feasible snapshots are eligible for output.
    void trial(double temp,double price){
        int i;
        if(goal>2500){
            if(!(localstep++%32))localbatch=draw(nb);
            i=localbatch*limit+draw(limit);
        }else i=draw(end);
        int b=i/limit,mode=draw(100),j,h=-1;
        if(mode<8){relocate(i,temp);return;}
        if(mode<13)j=i;
        else if(mode<22)j=draw(end);
        else if(mode<94){
            if(draw(100)<conf.tournament){
                double high=waste(i,price);
                for(int t=0;t<2;t++){
                    int k=b*limit+draw(limit);
                    double v=waste(k,price);
                    if(v>high){i=k;high=v;}
                }
            }
            j=offer(b);
            if(i!=j && j<end && draw(10)>2){
                for(int k=0;k<4;k++){
                    int p=offer(j/limit);
                    if(p>=end && slot[p]>=0){h=p;break;}
                }
            }
        }else j=draw(slot.size());
        if(i!=j && j/limit==b)return;
        int x=slot[i],y=slot[j],r=h<0?x:slot[h];
        if(x<0 && y<0)return;
        bool exchange=j>=end || h>=0;
        if(exchange && x>=0 && req[x].age>=due)return;
        int replacement=j>=end?y:r;
        int diff=n(replacement)-n(x);
        double gain=benefit(replacement)-benefit(x);
        int excess=count-target;
        int cutoff=floor(-temp*log(uniform())+gain+diff*(price-.22*(2*excess+diff)));
        tail=delta=0;remove(b,x);
        if(j<end && i!=j)remove(j/limit,y);
        if(delta<=cutoff && place(b,y,cutoff) && (i==j || j>=end || place(j/limit,r,cutoff))){
            walking+=delta;count+=diff;reward+=gain;
            if(x>=0)req[x].loc=h<0?j:h;
            if(y>=0)req[y].loc=i;
            if(h>=0){slot[h]=x;req[r].loc=j;}
            slot[i]=y;slot[j]=r;
            int ny=0,nr=0;
            for(int k=0;k<tail;k++)if(edits[k].add){
                if(edits[k].z/zones==b)req[y].bound[ny++]=edits[k].i;
                else req[r].bound[nr++]=edits[k].i;
            }
        }else while(tail){
            auto e=edits[--tail];apply(e,!e.add);
        }
    }
    void shorten(){
        for(auto &ws:hall)for(auto &w:ws){
            auto &t=w.path;
            for(int i=1;i+2<(int)t.size();i++)for(int j=i+1;j+1<(int)t.size();j++){
                int d=dist(t[i-1].p,t[j].p)+dist(t[i].p,t[j+1].p)-t[i-1].d-t[j].d;
                if(d<0){
                    reverse(t.begin()+i,t.begin()+j+1);
                    for(int k=i-1;k<=j;k++)w.fix(k);
                    walking+=d;
                }
            }
        }
    }
    Plan dump(){
        Plan out;
        for(int b=0;b<nb;b++){
            Batch m;
            for(int j=b*limit;j<(b+1)*limit;j++)if(slot[j]>=0)m.first.push_back(req[slot[j]].ix);
            if(m.first.empty())continue;
            for(int z=0;z<zones;z++)for(auto &w:hall[b*zones+z])if(w.load || w.path.size()>2){
                auto &t=m.second.emplace_back();
                for(int j=1;j+1<(int)w.path.size();j++)t.push_back(w.path[j].id);
            }
            out.push_back(move(m));
        }
        return out;
    }
    Plan run(){
        grow();
        double price=zones==3?14:zones==10?20:limit==250?23:30;
        double low=walking-reward;
        Plan out=dump();
        auto save=[&](){
            if(count>=target && walking-reward<low){
                out=dump();low=walking-reward;
            }
        };
        for(int epoch=0;epoch<100;epoch++){
            if(!epoch || epoch*conf.ranks/100!=(epoch-1)*conf.ranks/100)rank_offers(price);
            double temp=conf.heat*pow(.32/conf.heat,epoch/99.);
            for(int j=0;j<conf.steps/100;j++){
                trial(temp,price);
                if(j%100==0)price=clamp(price-.002*(count-target-1),1.,80.);
                if(j%1000==0 && goal==2500)save();
            }
            shorten();save();
        }
        return out;
    }
};

void ids(const vector<int> &v){
    putchar('[');
    for(int i=0;i<(int)v.size();i++)printf("%s%d",i?",":"",v[i]);
    putchar(']');
}
int main(int argc,char** argv){
    if(argc!=9)return 2;
    conf.steps=atoi(argv[1]);
    conf.age=atof(argv[2]);
    conf.weight=atof(argv[3]);
    conf.heat=atof(argv[4]);
    conf.sample=atoi(argv[5]);
    conf.ranks=atoi(argv[6]);
    conf.bulk=atof(argv[7]);
    conf.tournament=atof(argv[8]);
    assert(conf.steps>0 && conf.heat>0 && conf.sample>0 && conf.ranks>0);
    for(int a=-50;a<=50;a++)for(int b=-50;b<=50;b++){
        int d=abs(a)+abs(b);
        via[50+a][50+b]=a*b<0?d:min(d,(a<0?100:98)-d);
    }
    int A=get();zones=get();limit=get();goal=get();
    volume.resize(A);inventory.resize(A);
    for(int &v:volume)v=get();
    int inc;
    while(fread(&inc,4,1,stdin)==1){
        Time start=Clock::now();
        int extras=get(),neworders=get();
        for(int j=0;j<extras+inc;j++){
            int id=get(),a=get(),y=get(),x=get(),z=get();
            inventory[a].push_back({{x,y},id,a,z,volume[a]});
        }
        int next=waiting.size();
        for(int j=0;j<neworders;j++)waiting.push_back({serial++,get(),now});
        for(int j=next;j<(int)waiting.size();j++){
            auto &o=waiting[j];assert(o.n<=6);
            for(int k=0;k<o.n;k++)o.sku[k]=get();
        }
        vector<int> part(waiting.size());
        iota(part.begin(),part.end(),0);
        int count=0,cost=0,total=0,peak=-1;
        putchar('[');
        {
            Search s(part,goal);
            auto out=s.run();
            for(auto &[os,routes]:out){
                if(total++)putchar(',');
                putchar('[');
                for(int &o:os){
                    auto &r=waiting[o];assert(r.id>=0);o=r.id;r.id=-1;
                }
                ids(os);printf(",[");
                bool first=true;
                for(auto &seq:routes){
                    Pos prev{};
                    for(int &i:seq){
                        auto &u=s.stock[i];
                        auto &v=inventory[u.a];
                        auto it=find_if(v.begin(),v.end(),[&](auto &x){return x.id==u.id;});
                        assert(it!=v.end());v.erase(it);
                        i=u.id;cost+=dist(prev,u.p);prev=u.p;++count;
                    }
                    cost+=dist(prev,{});
                    if(!first)putchar(',');
                    ids(seq);first=false;
                }
                printf("]]");
            }
        }
        waiting.erase(remove_if(waiting.begin(),waiting.end(),[](auto &o){return o.id<0;}),waiting.end());
        for(auto &o:waiting)peak=max(peak,now-o.born);
        assert(peak<due && count>=goal);
        struct rusage usage;getrusage(RUSAGE_SELF,&usage);
        fprintf(stderr,"%d %d %d %zu %d %.6f %ld\n",now++,count,cost,waiting.size(),peak,seconds(start),usage.ru_maxrss);
        puts("]");fflush(stdout);
    }
}
