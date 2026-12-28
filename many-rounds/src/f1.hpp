// C++ port of F1, the rule this program is compared with (Futuriti FR-0003, code/013-multi/v10, MIT licence), for the two
// frozen variants that play the multi-round tests: edge24x1v0r-2@192 and trimskipx1v0r-2[@192]. One call plans one round.
// Given F1's own record numbers it reproduces saved F1 plans to the byte. Here it is only fed what
// has been released to this program. Build with -ffp-contract=off, so that sums and products round as they do in F1.
#pragma once
#include <arm_neon.h>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <vector>
namespace f1x {
using std::vector; using std::pair; using std::abs; using std::min; using std::max;

struct Item {long key; int sku,y,x,zone; int D() const {return abs(x)+abs(y);}};
struct Job {
    int id; long rank; vector<int> articles; int arrival;
    bool done=false; double weight=0; vector<int> slots; int base=0,sum=0,stamp=0; bool repeat=false,linked=false;
};
struct Batch {vector<int> orders; vector<vector<int>> routes;};

inline long lex(long i){
    if(i==0)return 0;
    while(i<100000000000L)i*=10;
    return i;
}
inline int compareKey(long a,long b){
    long x=lex(a),y=lex(b);
    if(x==y)return a<b?-1:a>b?1:0;
    return x<y?-1:1;
}
// .NET List<T>.Sort(Comparison): introspective sort, not stable. Reproduced so that ties fall the same way.
template<class T,class C> void netsort(T *k,int n,C cmp,int depth=-1){
    auto swapIf=[&](int i,int j){if(cmp(k[i],k[j])>0)std::swap(k[i],k[j]);};
    if(depth<0){if(n<2)return;depth=2*((31-__builtin_clz((unsigned)n))+1);}
    while(n>1){
        if(n<=16){
            if(n==2){swapIf(0,1);return;}
            if(n==3){swapIf(0,1);swapIf(0,2);swapIf(1,2);return;}
            for(int i=0;i<n-1;i++){
                T t=k[i+1];int j=i;
                while(j>=0 && cmp(t,k[j])<0){k[j+1]=k[j];j--;}
                k[j+1]=t;
            }
            return;
        }
        if(depth==0){
            auto down=[&](int i,int m){
                T d=k[i-1];
                while(i<=m/2){
                    int c=2*i;
                    if(c<m && cmp(k[c-1],k[c])<0)c++;
                    if(!(cmp(d,k[c-1])<0))break;
                    k[i-1]=k[c-1];i=c;
                }
                k[i-1]=d;
            };
            for(int i=n/2;i>=1;i--)down(i,n);
            for(int i=n;i>1;i--){std::swap(k[0],k[i-1]);down(1,i-1);}
            return;
        }
        depth--;
        int hi=n-1,mid=hi>>1;
        swapIf(0,mid);swapIf(0,hi);swapIf(mid,hi);
        T pivot=k[mid];
        std::swap(k[mid],k[hi-1]);
        int l=0,r=hi-1;
        while(l<r){
            while(cmp(k[++l],pivot)<0);
            while(cmp(pivot,k[--r])<0);
            if(l>=r)break;
            std::swap(k[l],k[r]);
        }
        if(l!=hi-1)std::swap(k[l],k[hi-1]);
        netsort(k+l+1,n-l-1,cmp,depth);
        n=l;
    }
}

struct Engine {
    const vector<Item> &items; const vector<int> &volume; vector<vector<int>> &available; vector<Job*> jobs;
    int zones,cap,goal,top=49,width,pool,passes=1,rounds=2; bool trim;
    struct Entry {int slot,index,threshold,extra;};
    struct Put {int item,zone,r,p,cost;};
    typedef pair<double,long> Prio;
    struct QE {Prio p;int i;bool operator<(const QE &o) const {return p>o.p;}};
    std::priority_queue<QE> queue;
    vector<int> skuSlot,baseDist,dist,sole,work,bins,sums,bounds,dirty;
    vector<vector<int>> owners,picked; vector<char> linked; std::unordered_set<int> used;
    vector<vector<Entry>> lines; vector<double> factors,basePrice; double cutoff=0; int stamp=0;
    vector<vector<vector<int>>> provisional; vector<vector<int>> loads; vector<int> shortlist;
    // The same walks once more with places and edges side by side, so that all gaps of a walk are priced at once; and the
    // places and volumes of the copies in question close together. Speed only: every choice falls as in the plain loops.
    struct Fast {int n=0; int16_t x[256],y[256],d[256];};      // stops 1..n, the depot at 0 and n+1; d[p]: from p to p+1
    static const int LONG=230;                                 // walks of more stops are priced by the plain loop
    vector<vector<Fast>> fast;
    struct Small {int16_t x,y,v,D; int zone;};
    vector<Small> small;
    // The free copies of each zone by aisle, in blocks of sixteen: after a pick, all copies that it may have come closer to are
    // measured at once. cap: at least the distance the copy's article stands at now; base: the same at the start of a batch.
    // Articles of orders that ask for one twice keep the plain lists (lines), whose visits also refresh such orders.
    struct Near {vector<int8_t> x,y; vector<uint8_t> ay,cap,base; vector<int> slot; int from[102]; uint8_t top[101],topBase[101]; bool open=false;};
    vector<int> ownFrom,ownList,limitOf;                       // orders by article; the highest sum at which an order's price is within the cutoff
    vector<Near> near_; vector<int> spot;                      // spot: place of a copy in its zone's arrays, -1 if it is not there
    void Arrange(){
        near_.assign(zones,{});spot.assign(items.size(),-1);
        vector<vector<int>> at(zones*101);
        for(int a=0;a<(int)available.size();a++){int s=skuSlot[a];if(s && !linked[s])for(int i:available[a])at[small[i].zone*101+small[i].x+50].push_back(i);}
        for(int z=0;z<zones;z++){
            Near &n=near_[z];
            for(int c=0;c<101;c++){
                n.from[c]=n.x.size();n.topBase[c]=0;
                for(int i:at[z*101+c]){
                    const int s=skuSlot[items[i].sku],b=min(255,dist[s]);spot[i]=n.x.size();
                    n.x.push_back(small[i].x);n.y.push_back(small[i].y);n.ay.push_back(abs(small[i].y));n.base.push_back(b);n.slot.push_back(s);n.topBase[c]=max<int>(n.topBase[c],b);
                }
                while(n.x.size()%16){n.x.push_back(0);n.y.push_back(0);n.ay.push_back(0);n.base.push_back(0);n.slot.push_back(0);}
            }
            n.from[101]=n.x.size();n.cap=n.base;memcpy(n.top,n.topBase,101);
        }
    }
    void Limits(){
        limitOf.resize(jobs.size());
        for(int i=0;i<(int)jobs.size();i++){
            if(work[i]<0){limitOf[i]=-1;continue;}
            int t=int(cutoff/factors[i]);while((t+1)*factors[i]<=cutoff)++t;while(t>=0 && t*factors[i]>cutoff)--t;
            limitOf[i]=t;
        }
    }
    void Restart(){for(Near &n:near_)if(n.open){n.cap=n.base;memcpy(n.top,n.topBase,101);n.open=false;}}   // a new batch
    void Raise(int j,int b,int d){                             // the article's distance is set anew after one of its copies went
        const int q=spot[j];if(q<0)return;
        Near &n=near_[small[j].zone];const int c=small[j].x+50;b=min(b,255);d=min(d,255);
        n.base[q]=b;n.topBase[c]=max<int>(n.topBase[c],b);n.cap[q]=d;n.top[c]=max<int>(n.top[c],d);n.open=true;
    }
    void Drop(int j){const int q=spot[j];if(q<0)return;Near &n=near_[small[j].zone];n.base[q]=n.cap[q]=0;}       // a copy that went
    void Closer(int s,int val){                                // Relax for an article of plain orders: the change goes to each order's sum
        const int change=val-dist[s];if(change>=0)return;
        dist[s]=val;
        for(int k=ownFrom[s];k<ownFrom[s+1];k++){
            const int i=ownList[k],next=sums[i]+=change;if(next>limitOf[i])continue;
            Job &o=*jobs[i];o.stamp=stamp;o.sum=next;queue.push({Key(o,next),i});
        }
    }
    void Around(int j){
        const Small &u=small[j];Near &n=near_[u.zone];n.open=true;const int c0=u.x+50;
        const int8x16_t uy=vdupq_n_s8(u.y);const uint8x16_t ay=vdupq_n_u8(abs(u.y)),border=vdupq_n_u8(u.y<0?100:98),neg=vdupq_n_u8(u.y<0?255:0);
        for(int c=0;c<=100;c++){
            const int dx=abs(c-c0);if(dx>=n.top[c])continue;
            uint8x16_t most=vdupq_n_u8(0);const uint8x16_t DX=vdupq_n_u8(dx);
            for(int q=n.from[c];q<n.from[c+1];q+=16){
                const int8x16_t y=vld1q_s8(&n.y[q]);const uint8x16_t cap=vld1q_u8(&n.cap[q]);uint8x16_t d;
                if(dx==0)d=vreinterpretq_u8_s8(vabdq_s8(y,uy));
                else{
                    const uint8x16_t sum=vaddq_u8(vld1q_u8(&n.ay[q]),ay),same=vceqq_u8(vcltzq_s8(y),neg);
                    d=vaddq_u8(DX,vbslq_u8(same,vminq_u8(sum,vsubq_u8(border,sum)),sum));
                }
                const uint8x16_t hit=vcltq_u8(d,cap),now=vminq_u8(d,cap);most=vmaxq_u8(most,now);
                uint64_t f=vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(hit),4)),0)&0x1111111111111111ull;
                if(!f)continue;
                vst1q_u8(&n.cap[q],now);uint8_t v[16];vst1q_u8(v,d);
                do{const int t=__builtin_ctzll(f)>>2;f&=f-1;Closer(n.slot[q+t],v[t]);}while(f);
            }
            n.top[c]=vmaxvq_u8(most);
        }
    }
    static int Gap(int ax,int ay,int bx,int by){               // D() from places
        if(ax==bx)return abs(ay-by);
        int d=abs(ay)+abs(by);
        if(ay*by>0)d=min(d,(ay<0?100:98)-d);
        return abs(ax-bx)+d;
    }
    static void Edges(Fast &f,int from,int to){                // recompute edges from..to
        for(int p=from;p<=to;p++)f.d[p]=p==0?(f.n?abs(f.x[1])+abs(f.y[1]):0):p==f.n?abs(f.x[p])+abs(f.y[p]):Gap(f.x[p],f.y[p],f.x[p+1],f.y[p+1]);
        for(int p=f.n+1;p<f.n+10;p++)f.d[p]=-20000;
    }
    void Fill(Fast &f,const vector<int> &r){
        f.n=min<int>(r.size(),LONG+1);f.x[0]=f.y[0]=0;
        for(int p=0;p<f.n;p++){f.x[p+1]=small[r[p]].x;f.y[p+1]=small[r[p]].y;}
        for(int p=f.n+1;p<f.n+10;p++)f.x[p]=f.y[p]=0;
        Edges(f,0,f.n);
    }
    // cheapest gap of the walk for a place, the last one among equals; at: its position
    static int Cheapest(const Fast &f,const Small &u,int limit,int &at){
        int16_t L[272];const int n=f.n;
        const int16x8_t ux=vdupq_n_s16(u.x),uy=vdupq_n_s16(u.y),ay=vdupq_n_s16(abs(u.y)),border=vdupq_n_s16(u.y<0?100:98);
        const uint16x8_t neg=vdupq_n_u16(u.y<0?65535:0);
        for(int p=0;p<=n+1;p+=8){
            const int16x8_t x=vld1q_s16(f.x+p),y=vld1q_s16(f.y+p),sum=vaddq_s16(vabsq_s16(y),ay);
            const uint16x8_t same=vceqq_u16(vcltzq_s16(y),neg);
            const int16x8_t via=vbslq_s16(same,vminq_s16(sum,vsubq_s16(border,sum)),sum);
            vst1q_s16(L+p,vbslq_s16(vceqq_s16(x,ux),vabdq_s16(y,uy),vaddq_s16(vabdq_s16(x,ux),via)));
        }
        L[0]=L[n+1]=u.D;for(int k=n+2;k<n+10;k++)L[k]=0;
        int16x8_t low=vdupq_n_s16(30000);
        for(int p=0;p<=n;p+=8)low=vminq_s16(low,vsubq_s16(vaddq_s16(vld1q_s16(L+p),vld1q_s16(L+p+1)),vld1q_s16(f.d+p)));
        const int m=vminvq_s16(low);
        if(m<=limit)for(int p=n;;p--)if(L[p]+L[p+1]-f.d[p]==m){at=p;break;}
        return m;
    }
    std::map<Batch*,vector<Job*>> reserves;

    int D(const Item &u,const Item &v) const {
        if(u.x==v.x)return abs(u.y-v.y);
        int d=abs(u.y)+abs(v.y);
        if(u.y*v.y>0)d=min(d,(u.y<0?100:2*top)-d);
        return abs(u.x-v.x)+d;
    }
    int Len(int a,int b) const {return a<0?(b<0?0:items[b].D()):b<0?items[a].D():D(items[a],items[b]);}
    int Vol(int j) const {return volume[items[j].sku];}
    static int At(const vector<int> &r,int p){return p<0||p>=(int)r.size()?-1:r[p];}
    int RouteCost(const vector<int> &r) const {int d=0;for(int p=0;p<=(int)r.size();p++)d+=Len(At(r,p-1),At(r,p));return d;}

    Engine(const vector<Item> &data,const vector<int> &volumes,vector<vector<int>> &stock,vector<Job*> orders,int z,int limit,int target,int phase,int width_,bool trim_,int pool_)
        :items(data),volume(volumes),available(stock),jobs(orders),zones(z),cap(limit),goal(target),width(width_),pool(pool_),trim(trim_){
        skuSlot.assign(stock.size(),0);small.resize(items.size());int k=0;
        double gamma=z==3 || (z==10 && target==25000)?.90:.95;
        vector<int> demand(stock.size());
        for(Job *o:jobs){
            o->weight=pow(gamma,phase-o->arrival);
            o->slots.assign(o->articles.size(),0);o->stamp=0;
            for(int p=0;p<(int)o->slots.size();p++){
                int a=o->articles[p];demand[a]++;
                if(!skuSlot[a])skuSlot[a]=++k;
                o->slots[p]=skuSlot[a];
            }
            o->repeat=false;
            for(int i=1;i<(int)o->slots.size();i++)for(int j=0;j<i;j++)if(o->slots[i]==o->slots[j])o->repeat=true;
        }
        int J=jobs.size();
        sole.assign(k+1,-1);linked.assign(k+1,0);work.resize(J);factors.resize(J);basePrice.resize(J);
        bins.assign(110,0);sums.resize(J);owners.resize(k+1);baseDist.resize(k+1);dist.resize(k+1);
        lines.resize(z*404);bounds.assign(lines.size(),999);picked.resize(z);
        for(Job *o:jobs)if(o->repeat)for(int s:o->slots)linked[s]=1;
        for(int a=0;a<(int)stock.size();a++){
            int s=skuSlot[a];if(!s)continue;
            auto &cand=stock[a];int b=1000;
            for(int i:cand){const Item &u=items[i];b=min(b,u.D());small[i]={(int16_t)u.x,(int16_t)u.y,(int16_t)volume[u.sku],(int16_t)u.D(),u.zone};}
            baseDist[s]=dist[s]=b;
            if(!linked[s])continue;
            int limitDist=b;
            if(demand[a]!=1){vector<int> d;for(int j:cand)d.push_back(items[j].D());std::sort(d.begin(),d.end());limitDist=d.at(demand[a]-1);}
            for(int i:cand){
                auto &u=items[i];int line=(101*u.zone+50+u.x)*4,bound=limitDist;
                lines[line+3].push_back({s,i,u.y,0});
                lines[line].push_back({s,i,bound-abs(u.y),abs(u.y)});
                int e=u.y<0?50+u.y:top-u.y;
                lines[line+(u.y<0?1:2)].push_back({s,i,bound-e,e});
            }
        }
        for(int l=0;l<(int)lines.size();l++)if(l%4!=3 && !lines[l].empty())
            netsort(lines[l].data(),(int)lines[l].size(),[](const Entry &a,const Entry &b){return b.threshold<a.threshold?-1:b.threshold>a.threshold?1:0;});
        for(int i=0;i<J;i++){
            Job &o=*jobs[i];
            for(int s:o.slots)owners[s].push_back(i);
            o.linked=o.repeat;
            o.sum=o.base=Cost(o,false);
            factors[i]=o.weight/o.slots.size();
            basePrice[i]=o.base*factors[i];work[i]=o.base;
        }
        for(int s=1;s<=k;s++)if(owners[s].size()==1)sole[s]=owners[s][0];
        ownFrom.assign(k+2,0);for(int s=1;s<=k;s++){ownFrom[s]=ownList.size();ownList.insert(ownList.end(),owners[s].begin(),owners[s].end());}
        ownFrom[k+1]=ownList.size();
        Arrange();
    }
    int Choose(Job &o,bool batch,bool intra,int *answer){
        int sum=0;
        for(int p=0;p<(int)o.articles.size();p++){
            int best=9999,arg=-1;
            for(int j:available[o.articles[p]]){
                if(o.repeat && std::find(answer,answer+p,j)!=answer+p)continue;
                const Item &u=items[j];int d=u.D();
                if(batch)for(int h:picked[u.zone])d=min(d,D(u,items[h]));
                if(intra)for(int q=0;q<p;q++){const Item &v=items[answer[q]];if(v.zone==u.zone)d=min(d,D(u,v));}
                if(d<best || (d==best && compareKey(u.key,items[arg].key)<0)){best=d;arg=j;}
            }
            if(arg<0)abort();
            answer[p]=arg;sum+=best;
        }
        return sum;
    }
    int Cost(Job &o,bool batch){
        int tmp[6];
        if(o.linked)return Choose(o,batch,false,tmp);
        int sum=0;for(int s:o.slots)sum+=(batch?dist:baseDist)[s];
        return sum;
    }
    Prio Key(const Job &o,int sum) const {return {sum*o.weight/(int)o.articles.size(),o.rank*2000000-o.id};}
    void Refresh(int s){
        for(int i:owners[s]){
            Job &o=*jobs[i];if(o.done)continue;
            int value=Cost(o,true);sums[i]=value;
            if(o.stamp==stamp && value==o.sum)continue;
            o.sum=value;o.stamp=stamp;
            if(value*factors[i]<=cutoff)queue.push({Key(o,value),i});
        }
    }
    void Relax(const Entry &e,int val){
        int s=e.slot,old=dist[s];
        if(val>=old && !linked[s])return;
        if(used.count(e.index))return;
        int i=sole[s];
        if(i>=0 && work[i]<0)return;
        if(val>=old){if(linked[s] && owners[s].size()>1)Refresh(s);return;}
        dist[s]=val;
        if(i<0 || linked[s]){Refresh(s);return;}
        int next=sums[i]+=val-old;
        if(next*factors[i]>cutoff)return;
        Job &o=*jobs[i];o.stamp=stamp;o.sum=next;
        queue.push({Key(o,next),i});
    }
    void Update(int j){
        Around(j);
        const Item u=items[j];int line=(101*u.zone+50+u.x)*4;
        for(auto &e:lines[line+3])Relax(e,abs(e.threshold-u.y));
        for(int c=0;c<3;c++){
            if((c==1 && u.y>0) || (c==2 && u.y<0))continue;
            int start=c==0?abs(u.y):c==1?50+u.y:top-u.y;
            for(int dir=-1;dir<=1;dir+=2)for(int dx=dir==1?1:0;dx<=50-dir*u.x;dx++){
                int l=line+c+4*dir*dx,v=start+dx;
                if(v>=bounds[l])break;
                if(bounds[l]==999)dirty.push_back(l);
                bounds[l]=v;
                for(auto &e:lines[l]){
                    if(e.threshold<v)break;
                    Relax(e,v+e.extra);
                }
            }
        }
    }
    static void eraseValue(vector<int> &v,int j){auto it=std::find(v.begin(),v.end(),j);if(it!=v.end())v.erase(it);}
    Put Position(int j){
        const Small &u=small[j];const int z=u.zone;Put best{j,z,-1,0,2*u.D};
        auto &routes=provisional[z];
        for(int i=0;i<(int)routes.size();i++){
            if(loads[z][i]+u.v>1000)continue;
            auto &r=routes[i];
            if((int)r.size()<=LONG){int at=0;const int m=Cheapest(fast[z][i],u,best.cost,at);if(m<=best.cost)best={j,z,i,at,m};continue;}
            for(int p=0;p<=(int)r.size();p++){
                int a=At(r,p-1),b=At(r,p);
                int delta=Len(a,j)+Len(j,b)-Len(a,b);
                if(delta<=best.cost)best={j,z,i,p,delta};
            }
        }
        return best;
    }
    void Insert(int z,int i,int p,int j){                       // a stop comes in before position p
        Fast &f=fast[z][i];if((int)provisional[z][i].size()>LONG){f.n=LONG+1;return;}
        for(int k=f.n+1;k>p;k--){f.x[k+1]=f.x[k];f.y[k+1]=f.y[k];f.d[k]=f.d[k-1];}
        ++f.n;f.x[p+1]=small[j].x;f.y[p+1]=small[j].y;f.x[f.n+1]=f.y[f.n+1]=0;Edges(f,p,p+1);
    }
    void Remove(int z,int i,int p){                             // the stop at position p goes
        Fast &f=fast[z][i];if((int)provisional[z][i].size()>=LONG){Fill(f,provisional[z][i]);return;}
        for(int k=p+1;k<=f.n;k++){f.x[k]=f.x[k+1];f.y[k]=f.y[k+1];f.d[k]=f.d[k+1];}
        --f.n;f.x[f.n+1]=f.y[f.n+1]=0;Edges(f,p,p);
    }
    void Apply(const Put &p){
        if(p.r<0){provisional[p.zone].push_back({p.item});loads[p.zone].push_back(Vol(p.item));fast[p.zone].emplace_back();Fill(fast[p.zone].back(),provisional[p.zone].back());}
        else{auto &r=provisional[p.zone][p.r];r.insert(r.begin()+p.p,p.item);loads[p.zone][p.r]+=Vol(p.item);Insert(p.zone,p.r,p.p,p.item);}
    }
    void Undo(const Put &p){
        if(p.r<0){provisional[p.zone].pop_back();loads[p.zone].pop_back();fast[p.zone].pop_back();}
        else{auto &r=provisional[p.zone][p.r];r.erase(r.begin()+p.p);loads[p.zone][p.r]-=Vol(p.item);Remove(p.zone,p.r,p.p);}
    }
    int Next(int *choice){
        shortlist.clear();double minimum=INFINITY;int winner=-1;Put plan[6],best[6];int trial[6];
        while((int)shortlist.size()<max(1,width) && !queue.empty()){
            QE q=queue.top();queue.pop();int i=q.i;Job &o=*jobs[i];
            if(o.done || Key(o,o.stamp==stamp?o.sum:o.base)!=q.p || std::find(shortlist.begin(),shortlist.end(),i)!=shortlist.end())continue;
            if(width==0){Choose(o,true,true,choice);return i;}
            shortlist.push_back(i);
            int sum=0,k=o.slots.size();
            for(int p=0;p<k;p++){
                Put put{-1,-1,-1,0,9999};
                for(int j:available[o.articles[p]]){
                    if(o.repeat && std::find(trial,trial+p,j)!=trial+p)continue;
                    Put opt=Position(j);
                    if(opt.cost<put.cost)put=opt;
                }
                trial[p]=put.item;plan[p]=put;if(p+1<k)Apply(put);
                sum+=put.cost;
            }
            for(int p=k-2;p>=0;p--)Undo(plan[p]);
            double cost=(sum+0)*o.weight/k;
            if(cost<minimum){minimum=cost;winner=i;std::copy(plan,plan+k,best);std::copy(trial,trial+k,choice);}
        }
        if(winner<0)abort();
        for(int i:shortlist)if(i!=winner){Job &o=*jobs[i];queue.push({Key(o,o.stamp==stamp?o.sum:o.base),i});}
        for(int p=0;p<(int)jobs[winner]->slots.size();p++)Apply(best[p]);
        return winner;
    }
    void Route(const vector<int> &group,vector<vector<int>> &output){
        int total=0;for(int j:group)total+=Vol(j);
        if(group.size()<=2 && total<=1000){output.push_back(group);return;}
        vector<vector<int>> routes;vector<int> ld;vector<int> order(group);
        std::stable_sort(order.begin(),order.end(),[&](int a,int b){return items[a].D()>items[b].D();});
        for(int j:order){
            int best=2*items[j].D(),which=-1,pos=0;
            for(int i=0;i<(int)routes.size();i++){
                if(ld[i]+Vol(j)>1000)continue;
                auto &r=routes[i];
                for(int p=0;p<=(int)r.size();p++){
                    int a=At(r,p-1),b=At(r,p),delta=Len(a,j)+Len(j,b)-Len(a,b);
                    if(delta<=best){best=delta;which=i;pos=p;}
                }
            }
            if(which<0){routes.push_back({j});ld.push_back(Vol(j));}
            else{routes[which].insert(routes[which].begin()+pos,j);ld[which]+=Vol(j);}
        }
        for(int pass=0;pass<15;pass++){
            bool changed=false;
            for(int i=0;i<(int)routes.size();i++){
                for(int x=0;x<(int)routes[i].size();x++){
                    auto &r=routes[i];
                    int a=At(r,x-1),j=r[x],b=At(r,x+1);
                    for(int y=x+1;y<(int)r.size();y++){
                        int c=r[y],d=At(r,y+1);
                        if(Len(a,c)+Len(j,d)<Len(a,j)+Len(c,d)){std::reverse(r.begin()+x,r.begin()+y+1);changed=true;break;}
                    }
                    if(r[x]!=j)continue;
                    int saved=Len(a,j)+Len(j,b)-Len(a,b);
                    if(saved==0)continue;
                    int which=-1,pos=0;
                    for(int k=0;k<(int)routes.size();k++){
                        if(i!=k && ld[k]+Vol(j)>1000)continue;
                        auto &s=routes[k];
                        for(int y=0;y<=(int)s.size();y++){
                            if(i==k && (y==x || y==x+1))continue;
                            int c=At(s,y-1),d=At(s,y),delta=Len(c,j)+Len(j,d)-Len(c,d);
                            if(delta<saved){saved=delta;which=k;pos=y;}
                        }
                    }
                    if(which<0)continue;
                    r.erase(r.begin()+x);
                    auto &s=routes[which];
                    s.insert(s.begin()+(which==i && pos>x?pos-1:pos),j);
                    ld[i]-=Vol(j);ld[which]+=Vol(j);
                    changed=true;
                }
            }
            if(!changed)break;
        }
        for(auto &r:routes)if(!r.empty())output.push_back(r);
    }
    void Trim(vector<Batch> &batches,int surplus){
        std::unordered_map<int,Job*> byId;for(Job *o:jobs)byId[o->id]=o;
        std::unordered_map<int,vector<int>> selected;
        struct H {double v;int arg,batch,ver;bool operator<(const H &o) const {return v!=o.v?v>o.v:arg>o.arg;}};
        std::priority_queue<H> heap;vector<int> versions(batches.size());
        auto update=[&](int i){
            int version=++versions[i];auto &b=batches[i];double mx=-1;int arg=-1;
            std::unordered_map<int,int> saving;
            for(auto &r:b.routes)for(int p=0;p<(int)r.size();p++){
                int a=At(r,p-1),j=r[p],c=At(r,p+1);saving[j]=Len(a,j)+Len(j,c)-Len(a,c);
            }
            for(int id:b.orders){
                auto &sel=selected[id];if((int)sel.size()>surplus)continue;
                double val=0;for(int j:sel)val+=saving[j];
                val=val*byId[id]->weight/(int)sel.size();
                if(val>mx){mx=val;arg=id;}
            }
            if(arg>=0)heap.push({-mx,arg,i,version});
        };
        for(int i=0;i<(int)batches.size();i++){
            std::unordered_map<int,vector<int>> held;
            for(auto &r:batches[i].routes)for(int j:r)held[items[j].sku].push_back(j);
            for(int id:batches[i].orders){
                auto &s=selected[id];
                for(int a:byId[id]->articles){auto &h=held[a];s.push_back(h.back());h.pop_back();}
            }
            update(i);
        }
        while(surplus>0 && !heap.empty()){
            H e=heap.top();heap.pop();if(versions[e.batch]!=e.ver)continue;
            auto &b=batches[e.batch];auto &removed=selected[e.arg];
            if((int)removed.size()<=surplus){
                surplus-=removed.size();
                for(int j:removed)available[items[j].sku].push_back(j);
                byId[e.arg]->done=false;
                eraseValue(b.orders,e.arg);
                for(auto &r:b.routes)r.erase(std::remove_if(r.begin(),r.end(),[&](int j){return std::find(removed.begin(),removed.end(),j)!=removed.end();}),r.end());
                b.routes.erase(std::remove_if(b.routes.begin(),b.routes.end(),[](auto &r){return r.empty();}),b.routes.end());
            }
            update(e.batch);
        }
        batches.erase(std::remove_if(batches.begin(),batches.end(),[](auto &b){return b.orders.empty();}),batches.end());
    }
    void Repack(vector<Batch> &batches){
        for(auto &b:batches){
            vector<vector<int>> output;
            vector<int> order;vector<vector<vector<int>>> groups;
            for(auto &r:b.routes){
                int z=items[r[0]].zone,g=std::find(order.begin(),order.end(),z)-order.begin();
                if(g==(int)order.size()){order.push_back(z);groups.emplace_back();}
                groups[g].push_back(r);
            }
            for(auto &routes:groups){
                for(int pass=0;pass<16;pass++){
                    bool changed=false;
                    for(auto &r:routes)for(int x=0;x<(int)r.size();x++){
                        int a=At(r,x-1),u=r[x];
                        for(int y=x+1;y<(int)r.size();y++){
                            int v=r[y],d=At(r,y+1);
                            if(Len(a,v)+Len(u,d)<Len(a,u)+Len(v,d)){std::reverse(r.begin()+x,r.begin()+y+1);changed=true;break;}
                        }
                    }
                    for(int i=0;i<(int)routes.size();i++){
                        int load=0;for(int j:routes[i])load+=Vol(j);
                        for(int k=0;k<(int)routes.size();k++){
                            auto &r=routes[i];auto &s=routes[k];
                            int other=0;for(int j:s)other+=Vol(j);
                            int best=0,bx=-1,by=-1,bl=0,left=0;
                            for(int x=0;x<(int)r.size();x++){
                                int a=At(r,x-1),u=r[x],mass=0;
                                if(k!=i){
                                    int right=0;
                                    for(int y=0;y<=(int)s.size();y++){
                                        int c=At(s,y-1),d=At(s,y);
                                        int delta=Len(a,d)+Len(c,u)-Len(a,u)-Len(c,d);
                                        if(delta<best && left+other-right<=1000 && right+load-left<=1000){best=delta;bx=x;by=y;bl=-1;}
                                        if(y<(int)s.size())right+=Vol(s[y]);
                                    }
                                }
                                left+=Vol(u);
                                for(int l=1;l<=4 && x+l<=(int)r.size();l++){
                                    mass+=Vol(r[x+l-1]);if(i!=k && other+mass>1000)break;
                                    int v=r[x+l-1],w=At(r,x+l);
                                    int diff=Len(a,w)-Len(a,u)-Len(v,w);
                                    for(int y=0;y<=(int)s.size();y++){
                                        if(k==i && y>=x && y<=x+l)continue;
                                        int c=At(s,y-1),d=At(s,y);
                                        int delta=diff+Len(c,u)+Len(v,d)-Len(c,d);
                                        if(delta<best){best=delta;bx=x;by=y;bl=l;}
                                    }
                                }
                            }
                            if(best>=0)continue;
                            changed=true;
                            if(bl<0){
                                vector<int> first(r.begin()+bx,r.end()),second(s.begin()+by,s.end());
                                r.resize(bx);s.resize(by);
                                r.insert(r.end(),second.begin(),second.end());s.insert(s.end(),first.begin(),first.end());
                            }else{
                                vector<int> chunk(r.begin()+bx,r.begin()+bx+bl);r.erase(r.begin()+bx,r.begin()+bx+bl);
                                int to=i==k && by>bx?by-bl:by;
                                s.insert(s.begin()+to,chunk.begin(),chunk.end());
                            }
                            load=0;for(int j:routes[i])load+=Vol(j);
                        }
                    }
                    routes.erase(std::remove_if(routes.begin(),routes.end(),[](auto &r){return r.empty();}),routes.end());
                    if(!changed)break;
                    for(auto &r:routes)std::reverse(r.begin(),r.end());
                }
                for(auto &r:routes)output.push_back(r);
            }
            b.routes=output;
        }
    }
    void Clear(){provisional.resize(zones);loads.resize(zones);fast.resize(zones);for(int z=0;z<zones;z++){provisional[z].clear();loads[z].clear();fast[z].clear();}}
    void LoadRoutes(Batch &b){
        Clear();
        for(auto &r:b.routes){
            int z=items[r[0]].zone,l=0;for(int j:r)l+=Vol(j);
            provisional[z].push_back(r);loads[z].push_back(l);fast[z].emplace_back();Fill(fast[z].back(),r);
        }
    }
    void SaveRoutes(Batch &b){b.routes.clear();for(auto &g:provisional)for(auto &r:g)if(!r.empty())b.routes.push_back(r);}
    int Quote(Job &o,Put *plan,bool keep=false){
        int sum=0;
        for(int p=0;p<(int)o.articles.size();p++){
            Put best{-1,-1,-1,0,9999};
            for(int j:available[o.articles[p]]){
                if(o.repeat){bool u=false;for(int q=0;q<p;q++)if(plan[q].item==j)u=true;if(u)continue;}
                Put opt=Position(j);
                if(opt.cost<best.cost)best=opt;
            }
            plan[p]=best;if(keep || p+1<(int)o.articles.size())Apply(best);
            sum+=best.cost;
        }
        if(!keep)for(int p=(int)o.articles.size()-2;p>=0;p--)Undo(plan[p]);
        return sum;
    }
    void Exchange(vector<Batch> &batches){
        std::unordered_map<int,Job*> byId;for(Job *o:jobs)byId[o->id]=o;
        Put plan[6],removed[6];
        for(int pass=0;pass<passes;pass++)for(auto &b:batches){
            LoadRoutes(b);
            std::unordered_map<int,vector<int>> held;
            for(auto &r:b.routes)for(int j:r)held[items[j].sku].push_back(j);
            vector<vector<int>> assigned;
            for(int id:b.orders){
                auto &s=assigned.emplace_back();
                for(int a:byId[id]->articles){auto &h=held[a];s.push_back(h.back());h.pop_back();}
            }
            vector<pair<double,Job*>> candidates[7];
            const vector<Job*> &from=pool>0?reserves[&b]:jobs;
            for(Job *o:from)if(!o->done){int q=Quote(*o,plan);candidates[o->slots.size()].push_back({q*o->weight,o});}
            for(int k=1;k<=6;k++)netsort(candidates[k].data(),(int)candidates[k].size(),[](auto &a,auto &c){return a.first<c.first?-1:a.first>c.first?1:0;});
            for(int t=0;t<(int)b.orders.size();t++){
                Job *old=byId[b.orders[t]];int k=old->slots.size(),saved=0;
                for(int e=0;e<k;e++){
                    int j=assigned[t][e],z=items[j].zone,index=0,p=0;
                    for(;;index++){auto &r=provisional[z][index];auto it=std::find(r.begin(),r.end(),j);if(it!=r.end()){p=it-r.begin();break;}}
                    auto &route=provisional[z][index];
                    int a=At(route,p-1),c=At(route,p+1);
                    saved+=Len(a,j)+Len(j,c)-Len(a,c);
                    removed[e]={j,z,index,p,0};Undo(removed[e]);available[items[j].sku].push_back(j);
                }
                double best=saved*old->weight;Job *chosen=nullptr;
                if(best>0){
                    int q=Quote(*old,plan);
                    if(q<saved){chosen=old;best=q*old->weight;}
                    int count=0;
                    for(auto &[v0,o]:candidates[k]){
                        if(o->done)continue;
                        if(++count>12 || best==0)break;
                        double v=Quote(*o,plan)*o->weight;
                        if(v<best){chosen=o;best=v;}
                    }
                }
                if(!chosen){
                    for(int e=k-1;e>=0;e--){Apply(removed[e]);int j=removed[e].item;eraseValue(available[items[j].sku],j);}
                }else{
                    Quote(*chosen,plan,true);
                    for(int e=0;e<k;e++){int j=plan[e].item;eraseValue(available[items[j].sku],j);}
                    old->done=false;chosen->done=true;b.orders[t]=chosen->id;
                }
            }
            SaveRoutes(b);
        }
    }
    void Reassign(vector<Batch> &batches){
        for(int iter=0;iter<rounds;iter++){
            bool changed=false;
            for(auto &b:batches){
                LoadRoutes(b);
                vector<int> all;for(auto &r:b.routes)all.insert(all.end(),r.begin(),r.end());
                for(int j:all){
                    int z=items[j].zone,sku=items[j].sku,i=0,pos=0;
                    for(;;i++){auto &r=provisional[z][i];auto it=std::find(r.begin(),r.end(),j);if(it!=r.end()){pos=it-r.begin();break;}}
                    auto &r=provisional[z][i];int left=At(r,pos-1),right=At(r,pos+1);
                    int saved=Len(left,j)+Len(j,right)-Len(left,right);
                    if(saved==0)continue;
                    Put old{j,z,i,pos,saved};Undo(old);Put best=old;
                    for(int h:available[sku]){Put p=Position(h);if(p.cost<best.cost)best=p;}
                    Put relocate=Position(j);if(relocate.cost<best.cost)best=relocate;
                    if(best.item!=j){eraseValue(available[sku],best.item);available[sku].push_back(j);}
                    Apply(best);
                    changed|=best.cost<saved;
                }
                SaveRoutes(b);
            }
            if(!changed)break;
            Repack(batches);
        }
    }
    vector<Batch> Solve(){
        int total=0;vector<Batch> result;result.reserve(4096);int choice[6];
        while(total<goal){
            queue={};stamp++;
            for(int l:dirty)bounds[l]=999;
            dirty.clear();
            dist=baseDist;
            for(auto &g:picked)g.clear();
            std::fill(bins.begin(),bins.end(),0);
            int J=jobs.size();
            for(int i=0;i<J;i++)if(work[i]>=0)bins[(int)basePrice[i]]++;
            int remaining=3*cap+width+50;
            cutoff=0;
            while(cutoff<(int)bins.size() && remaining>0)remaining-=bins[(int)cutoff++];
            Limits();Restart();
            for(int i=0;i<J;i++){
                if(work[i]<0)continue;
                sums[i]=work[i];
                if(basePrice[i]<=cutoff)queue.push({Key(*jobs[i],jobs[i]->base),i});
            }
            vector<int> ids;
            if(width>0)Clear();
            while((int)ids.size()<cap && (width==0 || total<goal)){
                int i=Next(choice);Job &o=*jobs[i];o.done=true;work[i]=limitOf[i]=-1;ids.push_back(o.id);
                int k=o.articles.size();total+=k;
                for(int p=0;p<k;p++){int j=choice[p];picked[items[j].zone].push_back(j);eraseValue(available[items[j].sku],j);used.insert(j);Drop(j);}
                for(int p=0;p<k;p++){
                    int j=choice[p],a=items[j].sku,s=skuSlot[a];
                    int b=999,d=999;
                    for(int h:available[a]){
                        const Item &w=items[h];b=min(b,w.D());d=min(d,w.D());
                        for(int e:picked[w.zone])d=min(d,D(w,items[e]));
                    }
                    baseDist[s]=b;dist[s]=d;for(int h:available[a])Raise(h,b,d);
                    for(int h:owners[s])if(!jobs[h]->done){work[h]=jobs[h]->base=Cost(*jobs[h],false);basePrice[h]=work[h]*factors[h];}
                    Refresh(s);
                    Update(j);
                }
            }
            vector<vector<int>> routes;
            for(int z=0;z<zones;z++)if(!picked[z].empty()){
                if(width==0){Route(picked[z],routes);continue;}
                vector<vector<int>> candidate;Route(picked[z],candidate);
                int c1=0,c2=0;for(auto &r:candidate)c1+=RouteCost(r);for(auto &r:provisional[z])c2+=RouteCost(r);
                auto &from=c1<c2?candidate:provisional[z];
                routes.insert(routes.end(),from.begin(),from.end());
            }
            result.push_back({ids,routes});
            if(pool>0){
                vector<Job*> offers;std::unordered_set<int> seenJobs;
                while((int)offers.size()<pool && !queue.empty()){
                    QE q=queue.top();queue.pop();Job *o=jobs[q.i];
                    if(!o->done && q.p==Key(*o,sums[q.i]) && seenJobs.insert(q.i).second)offers.push_back(o);
                }
                reserves[&result.back()]=offers;
            }
        }
        if(trim){
            // batches keep their identity through Trim, as in F1 where the pool list is attached to the object
            vector<vector<Job*>> keep;vector<int> firstId;
            for(auto &b:result)keep.push_back(pool>0?reserves[&b]:vector<Job*>());
            vector<int> tagOf;for(int i=0;i<(int)result.size();i++)tagOf.push_back(i);
            // Trim only removes orders, and drops batches that became empty; map survivors in order.
            vector<vector<int>> before;for(auto &b:result)before.push_back(b.orders);
            Trim(result,total-goal);
            reserves.clear();
            int at=0;
            for(auto &b:result){
                while(std::find(before[at].begin(),before[at].end(),b.orders[0])==before[at].end())at++;
                reserves[&b]=keep[at++];
            }
        }
        Repack(result);Exchange(result);Repack(result);Reassign(result);
        return result;
    }
};
} // namespace f1x
