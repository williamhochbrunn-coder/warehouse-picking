// The search for one round's plan: annealing by exchanges of orders, grown out of an earlier program of ours.
// It keeps a full plan at all times and visits one batch at a time. A visit first ranks what could come into that batch as it
// stands now, over all copies of all articles (rank.hpp), and then tries exchanges there; exchanges that the ranking already
// rules out are dropped before they are priced. Orders carry their rewards and copies their worth on the shelf; two prices,
// on an item and on an order, steer the plan to the number of items and orders wanted. The search does a fixed number of
// tries, never looks at the clock, and starts every round with the same random numbers.
#pragma once
#include "problem.hpp"
#include "rank.hpp"
struct Effort {
    double tries=4e6; int epochs=300;     // tries a round, in this many steps of temperature; free copies are looked up again at each
    double heat=50,cool=3;                // temperature: geometric from heat to cool
    double chill=.04;                     // the last share of the steps only descends
    double slope=-.3;                     // tries at a temperature go as its power -slope
    int hot=90,mid=170,cold=250;          // tries a visit above THOT, between, and below TMID
    int keep=256,wide=96;                 // orders kept from a ranking; gaps dearer than this are not told apart
    int worst=35;                         // percent of exchanges that send out the worst of three orders
    int relo=12,reseat=5,swap=9,anyp=4;   // percent of tries: a line to another copy or gap; an order taken out and put back; two orders of
                                          // the plan exchanged; an order exchanged with any other. The rest take an order from the ranking
};
struct Search {
    static constexpr int INF=1000000;
    static constexpr double THOT=20,TMID=8;                  // see Effort; below TMID the quick loop is used
    static constexpr double DOUBT=10;                        // an exchange estimated dearer than allowed by more than this is not priced
    static constexpr double FEW=.25;                         // in the quick loop, moves other than offers come this much rarer
    static constexpr double SHORT=.22,ITEMSTEP=.002;         // penalty on missing the item target (squared); step of the item price
    static constexpr double LACK=1,ORDERSTEP=.01;            // the same for the number of orders
    const Problem &P; const Effort E; Rng rng;
    const int zones,limitB,target,wanted;                    // wanted: orders to finish
    int draw(int n){return rng.draw(n);}
    typedef int VI __attribute__((ext_vector_type(8)));
    typedef const uint8_t *Edges;
    // Shift a[k..last] one place up in blocks. Lanes past the end carry padding only; every walk keeps 18 spare places for that.
    static void up(int8_t *a,int k,int last){for(int t=k+((last-k)&~15);t>=k;t-=16)vst1q_s8(a+t+1,vld1q_s8(a+t));}
    static void up(int *a,int k,int last){for(int t=k+((last-k)&~7);t>=k;t-=8){VI v;memcpy(&v,a+t,32);memcpy(a+t+1,&v,32);}}
    // copies in the same blocks; lanes past len are written too, to the end of the block
    static void lanes(int8_t *a,const int8_t *b,int len){for(int t=0;t<len;t+=16)vst1q_s8(a+t,vld1q_s8(b+t));}
    static void lanes(int *a,const int *b,int len){for(int t=0;t<len;t+=8){VI v;memcpy(&v,b+t,32);memcpy(a+t,&v,32);}}

    // ---- the plan
    struct Req {int n; int a[6],bound[6]; int loc=-1; double reward=0; bool must=false;};      // an order; bound: the copies it has; loc: its place
    vector<Req> req;
    // a copy; phi: its discount; pos and sav: a placed copy's stop and what leaving it out would save, valid while ver matches its walk
    struct Unit {int16_t x,y,v,home; int walk,ver; int16_t pos,sav; uint8_t z,used; int16_t phi;};
    vector<Unit> U{Unit{0,0,0,0,-1,0,0,0,0,0,0}};
    vector<int> uart{0},cb,wver; int vclock=0;               // article of a copy, first copy of an article, version of a walk
    // walks: stops 1..n between the depot at 0 and n+1; three rows of ROW bytes: x, y and d, where d[e] is the way from stop e
    // to e+1, up to 199 and so read as unsigned
    static const int ROW=80,MOST=ROW-18;
    vector<int8_t> WA; vector<int> WID;
    struct Walk {int n,load,next;}; vector<Walk> wh;
    vector<int> head,freeW,slot;                             // walks of a batch and zone; order in each place: the batches, then those waiting
    double price=0,nu=0;                                     // what an item and an order are worth while their numbers fall short
    int nb=0,end=0,count=0,ocount=0; long walking=0; double reward=0;
    int n(int o) const {return o<0?0:req[o].n;}
    double benefit(int o) const {return o<0?0:req[o].reward;}
    uint8x16_t PAD[17]; float LN[4096];

    Search(const Problem &p,const Effort &e,double price0,double nu0):P(p),E(e),zones(p.zones),limitB(p.limit),target(p.target),wanted(p.orders),price(price0),nu(nu0){
        assert(e.wide<128 && e.keep<=1024 && p.limit<=1024);
        for(int k=0;k<=16;k++){uint8_t v[16];for(int l=0;l<16;l++)v[l]=l<k?0:255;PAD[k]=vld1q_u8(v);}
        for(int k=0;k<4096;k++)LN[k]=-std::log((k+.5)/4096);
        const int na=p.as.size()-1;cb.resize(na+1);
        for(int a=0;a<na;a++){
            cb[a]=U.size();
            for(int i=p.as[a];i<p.as[a+1];i++){
                auto &s=p.cop[i];
                U.push_back(Unit{s.x,s.y,(int16_t)s.v,(int16_t)(dist(0,0,s.x,s.y)+dist(s.x,s.y,0,0)),-1,0,0,0,(uint8_t)s.z,0,(int16_t)std::lround(s.phi/8.)});
                uart.push_back(a);
            }
        }
        cb[na]=U.size();
        for(auto &o:p.ord){Req r;r.n=o.n;std::copy(o.a,o.a+6,r.a);r.reward=o.rew/8.;r.must=o.must;req.push_back(r);}
        wh.reserve(4096);WA.reserve(4096*3*ROW);WID.reserve(4096*ROW);
        SCR.resize(32*3*ROW);SCRID.resize(32*ROW);
    }
    int newWalk(int h){
        int w;
        if(!freeW.empty()){w=freeW.back();freeW.pop_back();}
        else{w=wh.size();wh.push_back({});wver.push_back(0);wmark.push_back(0);sidx.push_back(-1);WA.resize(WA.size()+3*ROW);WID.resize(WID.size()+ROW);}
        wh[w]={0,0,head[h]};head[h]=w;wver[w]=++vclock;
        memset(&WA[(size_t)w*3*ROW],0,3*ROW);
        return w;
    }

    // ---- a trial never edits the walks: stops taken out are only listed, and a walk that the trial reads without them or adds a stop
    // to is first copied to a scratch walk. Accepting copies the scratch walks back; rejecting only resets the copies' flags.
    int stamp=1;
    vector<int> wmark,sidx;                                  // per walk: the trial that touched it, and its scratch walk or -1
    struct Scratch {int n,load,w;}; Scratch sh[32]; int ns=0;
    vector<int8_t> SCR; vector<int> SCRID;                   // scratch walks, laid out as WA and WID
    struct Gone {int i,w,k;}; Gone gone[12]; int ngone=0;
    struct Put {int i,w,b;}; Put put[12]; int nput=0;
    int touched[32],ntouched=0,delta=0;
    void begin(){ns=ngone=nput=ntouched=delta=0;}
    void touch(int w){if(wmark[w]!=stamp){wmark[w]=stamp;sidx[w]=-1;touched[ntouched++]=w;}}
    int build(int w){                                        // scratch copy of walk w without the stops this trial took out of it
        touch(w);
        const int s=ns++;sidx[w]=s;
        const int8_t *px=&WA[(size_t)w*3*ROW],*py=px+ROW,*d=py+ROW;const int *id=&WID[(size_t)w*ROW];
        int8_t *qx=&SCR[(size_t)s*3*ROW],*qy=qx+ROW,*qd=qy+ROW;int *qid=&SCRID[(size_t)s*ROW];
        int n=wh[w].n,load=wh[w].load,out[6],m=0;
        for(int g=0;g<ngone;g++)if(gone[g].w==w){
            int k=gone[g].k,j=m++;
            while(j && out[j-1]>k){out[j]=out[j-1];--j;}
            out[j]=k;load-=U[gone[g].i].v;
        }
        if(!m){lanes(qx,px,n+2);lanes(qy,py,n+2);lanes(qd,d,n+2);lanes(qid,id,n+2);}
        else{
            int to=0,from=0;
            for(int g=0;g<=m;g++){
                const int stop=g<m?out[g]:n+2,len=stop-from;  // keep [from,stop)
                if(len>0){
                    if(to)qd[to-1]=dist(qx[to-1],qy[to-1],px[from],py[from]);
                    lanes(qx+to,px+from,len);lanes(qy+to,py+from,len);lanes(qid+to,id+from,len);lanes(qd+to,d+from,len-1);
                    to+=len;
                }
                from=stop+1;
            }
            n-=m;
        }
        sh[s]={n,load,w};
        return s;
    }
    void insertScratch(int s,int k,int i){
        int8_t *px=&SCR[(size_t)s*3*ROW],*py=px+ROW,*d=py+ROW;int *id=&SCRID[(size_t)s*ROW];
        const int n=sh[s].n;
        up(px,k,n+1);up(py,k,n+1);up(id,k,n+1);up(d,k,n);
        px[k]=U[i].x;py[k]=U[i].y;id[k]=i;
        d[k-1]=dist(px[k-1],py[k-1],px[k],py[k]);d[k]=dist(px[k],py[k],px[k+1],py[k+1]);
        sh[s].n=n+1;sh[s].load+=U[i].v;U[i].used=1;
    }
    void commit(){
        for(int g=0;g<ngone;g++)U[gone[g].i].walk=-1;
        for(int t=0;t<ntouched;t++){
            const int w=touched[t];int s=sidx[w];
            if(s<0)s=build(w);
            int8_t *px=&WA[(size_t)w*3*ROW];const int8_t *qx=&SCR[(size_t)s*3*ROW];const int len=sh[s].n+2;
            for(int row=0;row<3;row++)lanes(px+row*ROW,qx+row*ROW,len);
            lanes(&WID[(size_t)w*ROW],&SCRID[(size_t)s*ROW],len);
            wh[w].n=sh[s].n;wh[w].load=sh[s].load;wver[w]=++vclock;
        }
        for(int g=0;g<nput;g++)U[put[g].i].walk=put[g].w;
        ++stamp;
    }
    void reject(){
        for(int g=0;g<nput;g++)U[put[g].i].used=0;
        for(int g=0;g<ngone;g++)U[gone[g].i].used=1;
        ++stamp;
    }
    int find(int w,int i) const {
        const int *id=&WID[(size_t)w*ROW];
        const VI key=(VI){i,i,i,i,i,i,i,i},lane=(VI){0,1,2,3,4,5,6,7},far=(VI){99,99,99,99,99,99,99,99};
        for(int k=1;;k+=8){VI v;memcpy(&v,id+k,32);const int first=__builtin_reduce_min((v==key)?lane:far);if(first<8)return k+first;}
    }
    int locate(int i){                                       // a placed copy's stop; also brings its saving up to date
        const int w=U[i].walk;
        if(U[i].ver!=wver[w]){
            const int k=find(w,i);const int8_t *px=&WA[(size_t)w*3*ROW],*py=px+ROW;const Edges d=(Edges)py+ROW;
            U[i].pos=k;U[i].sav=d[k-1]+d[k]-dist(px[k-1],py[k-1],px[k+1],py[k+1]);U[i].ver=wver[w];
        }
        return U[i].pos;
    }
    // Cheapest gap of a walk of n stops for a copy at (x,y), sixteen at a time. With want>=0: the first stop before which it costs want.
    int walkScan(const int8_t *px,int n,int x,int y,int want) const {
        const int8_t *py=px+ROW;const Edges d=(Edges)py+ROW;
        int low=255;
        const int8x16_t vx=vdupq_n_s8(x),vy=vdupq_n_s8(y);
        const uint8x16_t ay=vdupq_n_u8(abs(y)),c98=vdupq_n_u8(98),c100=vdupq_n_u8(100),mine=y<0?c100:c98,goal=vdupq_n_u8(max(want,0));
        const bool pos=y>0;
        for(int e=0;e<=n;e+=16){
            const int8x16_t fx=vld1q_s8(px+e),fy=vld1q_s8(py+e),tx=vld1q_s8(px+e+1),ty=vld1q_s8(py+e+1);const uint8x16_t dd=vld1q_u8(d+e);
            const uint8x16_t s1=vaddq_u8(vreinterpretq_u8_s8(vabsq_s8(fy)),ay),s2=vaddq_u8(vreinterpretq_u8_s8(vabsq_s8(ty)),ay);
            const uint8x16_t o1=pos?vcltzq_s8(fy):vcgtzq_s8(fy),o2=pos?vcltzq_s8(ty):vcgtzq_s8(ty);          // on the other side of the middle aisle
            const uint8x16_t v1=vbslq_u8(o1,s1,vminq_u8(s1,vsubq_u8(vbslq_u8(vcltzq_s8(fy),c100,c98),s1))),v2=vbslq_u8(o2,s2,vminq_u8(s2,vsubq_u8(mine,s2)));
            const uint8x16_t A=vbslq_u8(vceqq_s8(fx,vx),vreinterpretq_u8_s8(vabdq_s8(fy,vy)),vaddq_u8(vreinterpretq_u8_s8(vabdq_s8(fx,vx)),v1));
            const uint8x16_t B=vbslq_u8(vceqq_s8(tx,vx),vreinterpretq_u8_s8(vabdq_s8(ty,vy)),vaddq_u8(vreinterpretq_u8_s8(vabdq_s8(tx,vx)),v2));
            uint8x16_t c=vqaddq_u8(vqsubq_u8(A,vqsubq_u8(dd,B)),vqsubq_u8(B,dd));      // A+B-d; 255 stands for all above, dearer than any walk of its own
            const int k=n+1-e;
            if(k<16)c=vorrq_u8(c,PAD[k]);
            if(want<0)low=min<int>(low,vminvq_u8(c));
            else{
                const uint64_t f=vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(vceqq_u8(c,goal)),4)),0);
                if(f)return e+(__builtin_ctzll(f)>>2)+1;
            }
        }
        assert(want<0);
        return low;
    }
    // The cheapest copy and gap for an article in batch b. One number holds the cost, whether the copy gets a walk of its own, the copy
    // and the walk, so that the smallest is found without branches; ties go to the first.
    struct Place {int cost=INF,id=-1,w=-1;};
    Place best(int b,int a){
        uint64_t low=~0ull;const int first=cb[a],last=cb[a+1];const int *heads=&head[(size_t)b*zones];
        for(int i=first;i<last;i++){
            const Unit &u=U[i];if(u.used)continue;
            const uint64_t tag=uint64_t(i-first)<<32;const int x=u.x,y=u.y,v=u.v,phi=u.phi;
            low=min(low,uint64_t(2*(u.home-phi+1000)+1)<<48|tag);
            for(int w=heads[u.z];w>=0;w=wh[w].next){
                const int8_t *px;int n,load;
                if(wmark[w]==stamp){
                    int s=sidx[w];if(s<0)s=build(w);
                    px=&SCR[(size_t)s*3*ROW];n=sh[s].n;load=sh[s].load;
                }else{px=&WA[(size_t)w*3*ROW];n=wh[w].n;load=wh[w].load;}
                if(load+v>1000 || n>=MOST)continue;
                const uint64_t k=uint64_t(2*(walkScan(px,n,x,y,-1)-phi+1000))<<48|tag|uint32_t(w+1);
                low=(k>>32)<(low>>32)?k:low;                 // equal cost for the same copy: the first walk stays
            }
        }
        Place p;if(low==~0ull)return p;
        p.cost=(int(low>>48)>>1)-1000;p.id=first+int(low>>32&0xffff);p.w=int(uint32_t(low))-1;
        return p;
    }
    void remove(int o){                                      // take order o out of its walks (listed only); the exact change in walking goes to delta
        if(o<0)return;
        const int first=ngone,m=req[o].n;
        for(int j=0;j<m;j++){const int i=req[o].bound[j],w=U[i].walk,k=locate(i);gone[ngone++]={i,w,k};touch(w);U[i].used=0;delta+=U[i].phi;}
        for(int g=first;g<ngone;g++){
            const int w=gone[g].w,k=gone[g].k;bool single=true,start=true;
            for(int h=first;h<ngone;h++)if(h!=g && gone[h].w==w){
                if(gone[h].k==k-1)start=false;
                if(gone[h].k==k-1 || gone[h].k==k+1)single=false;
            }
            if(single){delta-=U[gone[g].i].sav;continue;}
            if(!start)continue;
            int hi=k;                                        // a run of neighbouring stops goes at once
            for(bool more=true;more;){more=false;for(int h=first;h<ngone;h++)if(gone[h].w==w && gone[h].k==hi+1){++hi;more=true;}}
            const int8_t *px=&WA[(size_t)w*3*ROW],*py=px+ROW;const Edges d=(Edges)py+ROW;
            delta+=dist(px[k-1],py[k-1],px[hi+1],py[hi+1]);
            for(int e=k-1;e<=hi;e++)delta-=d[e];
        }
    }
    void putUnit(int b,const Place &p){
        int w=p.w,k=1;
        if(w<0)w=newWalk(b*zones+U[p.id].z);
        const int s=wmark[w]==stamp && sidx[w]>=0?sidx[w]:build(w);
        if(p.w>=0 && sh[s].n)k=walkScan(&SCR[(size_t)s*3*ROW],sh[s].n,U[p.id].x,U[p.id].y,p.cost+U[p.id].phi);
        insertScratch(s,k,p.id);
        put[nput++]={p.id,w,b};
    }
    bool place(int b,int o,int stop){                        // the lines of order o into batch b, one after the other; false once delta passes stop
        if(o<0)return true;
        const int m=req[o].n;int l=draw(m);
        for(int j=0;j<m;j++){
            if(l==m)l=0;
            const Place p=best(b,req[o].a[l++]);
            delta+=p.cost;
            if(delta>stop || p.id<0)return false;
            putUnit(b,p);
        }
        return true;
    }

    // ---- rankings
    Rank R; vector<vector<int>> cheap,cheapCost;      // per batch: orders on offer, cheapest first, and the walking each would add
    vector<int> guess;                                       // per batch: energy its offers are likely to stay under
    void prepare(){R.prepare(req,end,E.wide);}               // which copies are free, and which orders are in the plan
    void rank(int b){
        int w0[64];
        memcpy(R.est.data(),R.direct.data(),R.direct.size()*2);
        for(int z=0;z<zones;z++){
            int nw=0;for(int w=head[b*zones+z];w>=0;w=wh[w].next)if(wh[w].n>0 && wh[w].load<1000 && nw<64)w0[nw++]=w;
            if(nw)R.price(R.Z[z],nw,[&](int k,const int8_t *&px,const int8_t *&py,const uint8_t *&d,int &n,int &load){px=&WA[(size_t)w0[k]*3*ROW];py=px+ROW;d=(Edges)py+ROW;n=wh[w0[k]].n;load=wh[w0[k]].load;});
        }
        for(auto &t:R.twin)R.est[t[0]]=R.est[t[1]];
        int kept[1024];int16_t was[1024];int m=0;            // the batch's own orders are not offered to it
        for(int j=b*limitB;j<(b+1)*limitB;j++)if(slot[j]>=0){int16_t &a=R.C[req[slot[j]].n].add[R.at[slot[j]]];kept[m]=slot[j];was[m++]=a;a=20000;}
        R.choose(E.keep,price,guess[b]);
        for(int k=0;k<m;k++)R.C[req[kept[k]].n].add[R.at[kept[k]]]=was[k];
        const int c=R.picks.size();cheap[b].resize(c);cheapCost[b].resize(c);int own[7];for(int n=1;n<7;n++)own[n]=int(std::lround(price*n));
        for(int k=0;k<c;k++){const auto &p=R.picks[k];cheap[b][k]=p.o;cheapCost[b][k]=p.e+R.C[p.n].rew[p.i]+own[p.n]-R.C[p.n].add[p.i];}
        if(nb>50)for(int k=0;k<c;k++)__builtin_prefetch(&req[R.picks[k].o]);                       // a large round does not fit the cache
        if(nb>50)for(int k=0;k<c;k++){const auto &q=req[R.picks[k].o];for(int l=0;l<q.n;l++){const Unit *u=&U[cb[q.a[l]]];__builtin_prefetch(u);__builtin_prefetch(u+4);}}
    }

    // ---- the first plan: batch by batch, each time the orders that the ranking of all waiting orders puts first
    void grow(){
        nb=max(P.B,1);end=nb*limitB;head.assign((size_t)nb*zones,-1);slot.assign(end,-1);
        vector<int> must;
        for(int o=0;o<(int)req.size();o++){req[o].loc=slot.size();slot.push_back(o);if(req[o].must)must.push_back(o);}
        cheap.resize(nb);cheapCost.resize(nb);guess.assign(nb,0);R.init(zones,U,cb,req);
        auto hide=[&](int o){R.C[req[o].n].add[R.at[o]]=20000;};               // an order in the plan is not offered again
        auto enter=[&](int b,int s,int o){
            auto &r=req[o];begin();
            if(!place(b,o,INF)){reject();return false;}      // its copies went to orders placed since the ranking
            for(int j=0;j<nput;j++)r.bound[j]=put[j].i;
            walking+=delta;count+=r.n;reward+=r.reward;++ocount;commit();
            slot[r.loc]=-1;r.loc=b*limitB+s;slot[r.loc]=o;hide(o);return true;
        };
        const int some=max(2,nb/19),fresh=max(1,nb/48);      // orders placed from one ranking; batches filled between two looks at the shelves
        for(int b=0;b<nb;b++){
            if(b%fresh==0){prepare();for(int j=0;j<b*limitB;j++)if(slot[j]>=0)hide(slot[j]);}
            int s=0;
            // orders at the deadline first, shared out over the batches, each time the one that costs least here
            must.erase(std::remove_if(must.begin(),must.end(),[&](int o){return req[o].loc<end;}),must.end());
            for(int left=(int(must.size())+nb-b-1)/(nb-b);left>0 && s<limitB;left--){
                int pick=0,low=INF;
                for(int k=0;k<(int)must.size();k++){int v=0;for(int j=0;j<req[must[k]].n;j++)v+=best(b,req[must[k]].a[j]).cost;if(v<low){low=v;pick=k;}}
                if(!enter(b,s++,must[pick]))abort();
                must[pick]=must.back();must.pop_back();
            }
            while(s<limitB){
                rank(b);int done=0;
                for(int k=0;k<(int)cheap[b].size() && done<some && s<limitB;k++){
                    const int o=cheap[b][k];const bool pays=cheapCost[b][k]<benefit(o)+price*req[o].n+nu;
                    if((pays || count<target || ocount<wanted) && req[o].loc>=end && enter(b,s,o)){++s;++done;}
                }
                if(!done)break;
            }
        }
        slot.resize(end);
        for(int o=0;o<(int)req.size();o++)if(req[o].loc>=end){req[o].loc=slot.size();slot.push_back(o);}
        for(int k=0;k<end/8;k++)slot.push_back(-1);          // empty places outside the batches, so that an order can leave without another coming in
    }

    // ---- tries
    double luck(double temp){return temp*LN[draw(4096)];}    // how much worse a try may make the plan
    double saving(int o){double v=0;auto &q=req[o];for(int l=0;l<q.n;l++){const int u=q.bound[l];locate(u);v+=U[u].sav-U[u].phi;}return v;}   // if the order leaves its batch
    double waste(int o){return o<0?0:saving(o)-req[o].reward-price*req[o].n;}
    // What the items and orders of an exchange are worth. Too few of either is penalised here; only plans that have enough are ever kept.
    double goal(int items,int orders) const {
        const double s0=max(0,target-count),s1=max(0,target-count-items);double g=SHORT*(s0*s0-s1*s1);
        if(orders){const double o0=max(0,wanted-ocount),o1=max(0,wanted-ocount-orders);g+=orders*nu+LACK*(o0*o0-o1*o1);}
        return g;
    }
    void relocate(int j,double temp){                        // one line of an order moves to another copy or another gap
        const int o=slot[j];if(o<0)return;
        auto &q=req[o];const int b=j/limitB,l=draw(q.n),i=q.bound[l],w=U[i].walk,k=locate(i);
        begin();gone[ngone++]={i,w,k};touch(w);
        const int d=-U[i].sav+U[i].phi;
        U[i].used=!draw(4);
        const Place p=best(b,uart[i]);
        if(p.id>=0 && d+p.cost<=luck(temp)){U[i].used=0;putUnit(b,p);q.bound[l]=p.id;walking+=d+p.cost;commit();}
        else reject();
    }
    // Exchange the order in place i with the one in place j; with h, the order at i leaves for h and the one there takes place j.
    // ey, er: estimated walking of the orders that come into i and j, if known; slack: how much worse the plan may get.
    void attempt(int i,int j,int h,int ey,int er,double slack){
        const int b=i/limitB;
        if(i!=j && j/limitB==b)return;
        const int x=slot[i],y=slot[j],r=h<0?x:slot[h];
        if(x<0 && y<0)return;
        const bool exchange=j>=end || h>=0;                  // an order waiting comes in for x
        if(exchange && x>=0 && req[x].must)return;
        const int in=j>=end?y:r,items=exchange?n(in)-n(x):0,orders=exchange?(in>=0)-(x>=0):0;
        const double gain=exchange?benefit(in)-benefit(x):0;
        const int cutoff=std::floor(slack+gain+items*price+(exchange?goal(items,orders):0));
        if(ey<INF && (h<0 || er<INF)){
            double guess=ey+(h>=0?er:0);
            if(x>=0)guess-=saving(x);
            if(j<end && y>=0)guess-=saving(y);
            if(guess>cutoff+DOUBT)return;
        }
        begin();remove(x);
        if(j<end && i!=j)remove(y);
        if(delta<=cutoff && place(b,y,cutoff) && (i==j || j>=end || place(j/limitB,r,cutoff))){
            walking+=delta;count+=items;reward+=gain;ocount+=orders;
            if(x>=0)req[x].loc=h<0?j:h;
            if(y>=0)req[y].loc=i;
            if(h>=0){slot[h]=x;req[r].loc=j;}
            slot[i]=y;slot[j]=r;
            int ny=0,nr=0;
            for(int k=0;k<nput;k++){if(put[k].b==b)req[y].bound[ny++]=put[k].i;else req[r].bound[nr++]=put[k].i;}
            commit();
        }else reject();
    }
    int offered=INF;                                         // estimated walking of the order offered last
    int offer(int b){
        auto &v=cheap[b];offered=INF;if(v.empty())return draw(end);
        const int k=draw(1+draw(v.size()));offered=cheapCost[b][k];
        return req[v[k]].loc;
    }
    // The k-th offer of the batch for place i; if the order sits in another batch, mostly with one waiting to fill its place there.
    void take(int i,int k,double slack){
        const int b=i/limitB,j=req[cheap[b][k]].loc,ey=cheapCost[b][k];int h=-1,er=INF;
        if(j<end && j/limitB!=b && draw(10)>=3)for(int g=0;g<4;g++){const int p=offer(j/limitB);if(p>=end && slot[p]>=0){h=p;er=offered;break;}}
        attempt(i,j,h,ey,er,slack);
    }
    void trial(int b,double temp){
        int i=b*limitB+draw(limitB);const int mode=draw(100);
        if(mode<E.relo){relocate(i,temp);return;}
        const double slack=luck(temp);
        if(mode<E.relo+E.reseat)attempt(i,i,-1,INF,INF,slack);
        else if(mode<E.relo+E.reseat+E.swap)attempt(i,draw(end),-1,INF,INF,slack);
        else if(mode>=100-E.anyp || cheap[b].empty())attempt(i,draw(slot.size()),-1,INF,INF,slack);
        else{
            if(draw(100)<E.worst){
                double high=waste(slot[i]);
                for(int t=1;t<3;t++){const int k=b*limitB+draw(limitB);const double v=waste(slot[k]);if(v>high){i=k;high=v;}}
            }
            take(i,draw(1+draw(cheap[b].size())),slack);
        }
    }
    // The same when few tries succeed: what each order of the batch would save by leaving is kept in a table, so a try that the ranking
    // rules out costs a few steps. Exchanges of random orders between batches are left out, the other moves come less often.
    void quick(int b,int tries,double temp){
        double w[1024];int who[1024];const int from=b*limitB;int since=vclock;
        for(int s=0;s<limitB;s++){who[s]=slot[from+s];w[s]=waste(who[s]);}
        auto again=[&](){
            for(int s=0;s<limitB;s++){
                const int o=slot[from+s];bool old=who[s]!=o;
                if(o>=0){auto &q=req[o];for(int l=0;l<q.n && !old;l++)old=wver[U[q.bound[l]].walk]>since;}
                if(old){who[s]=o;w[s]=waste(o);}
            }
            since=vclock;
        };
        const int many=cheap[b].size();
        const int R1=max(1,int(E.relo*FEW+.5)),R2=R1+max(1,int(E.reseat*FEW+.5)),R3=R2+max(1,int(E.anyp*FEW*.5+.5));
        for(int t=0;t<tries;t++){
            const int mode=draw(100),v=vclock;int s=draw(limitB);
            if(mode<R1)relocate(from+s,temp);
            else if(mode<R2)attempt(from+s,from+s,-1,INF,INF,luck(temp));
            else if(mode<R3 || !many)attempt(from+s,draw(slot.size()),-1,INF,INF,luck(temp));
            else{
                if(draw(100)<E.worst)for(int k=1;k<3;k++){const int o=draw(limitB);if(w[o]>w[s])s=o;}
                const int k=draw(1+draw(many)),y=cheap[b][k],x=slot[from+s];const double slack=luck(temp);
                if(req[y].loc>=end && cheapCost[b][k]-benefit(y)-price*req[y].n-w[s]>slack+goal(req[y].n-n(x),x<0)+DOUBT)continue;
                take(from+s,k,slack);
            }
            if(vclock!=v)again();
        }
    }
    void shorten(){                                          // reversals of a stretch of a walk
        for(int w=0;w<(int)wh.size();w++){
            const int n=wh[w].n;if(n<2)continue;
            int8_t *px=&WA[(size_t)w*3*ROW],*py=px+ROW;uint8_t *d=(uint8_t*)py+ROW;int *id=&WID[(size_t)w*ROW];
            for(int i=1;i+1<=n;i++)for(int j=i+1;j<=n;j++){
                const int g=dist(px[i-1],py[i-1],px[j],py[j])+dist(px[i],py[i],px[j+1],py[j+1])-d[i-1]-d[j];
                if(g<0){
                    std::reverse(px+i,px+j+1);std::reverse(py+i,py+j+1);std::reverse(id+i,id+j+1);
                    for(int k=i-1;k<=j;k++)d[k]=dist(px[k],py[k],px[k+1],py[k+1]);
                    walking+=g;wver[w]=++vclock;
                }
            }
        }
    }
    Plan1 dump() const {
        Plan1 out;
        for(int b=0;b<nb;b++){
            Batch1 m;
            for(int j=b*limitB;j<(b+1)*limitB;j++)if(slot[j]>=0)m.orders.push_back(slot[j]);
            if(m.orders.empty())continue;
            for(int z=0;z<zones;z++)for(int w=head[(size_t)b*zones+z];w>=0;w=wh[w].next)if(wh[w].n){
                auto &t=m.walks.emplace_back();const int *id=&WID[(size_t)w*ROW];
                for(int k=1;k<=wh[w].n;k++)t.push_back(id[k]-1);
            }
            out.push_back(std::move(m));
        }
        return out;
    }
    Plan1 run(){
        grow();
        double low=1e30;Plan1 out=dump();
        auto value=[&]{return walking-reward+60.*max(0,wanted-ocount);};      // orders missing cost more than any order does
        auto save=[&]{if(count>=target && value()<low){out=dump();low=value();}};
        save();
        const int last=max(1,int(E.epochs*(1-E.chill)));     // steps of the cooling proper
        auto heatAt=[&](int e){return e>=last?.05:E.heat*pow(E.cool/E.heat,min(1.,e/double(max(1,last-1))));};
        auto share=[&](int e){return pow(max(E.cool,heatAt(e)),-E.slope);};
        double all=0;for(int e=0;e<E.epochs;e++)all+=share(e);
        vector<int> tour(nb);std::iota(tour.begin(),tour.end(),0);int turn=nb,due=0;
        for(int epoch=0;epoch<E.epochs || (low>1e29 && epoch<E.epochs+200);epoch++){      // longer only while no plan has had enough items
            if(epoch>=E.epochs)price=min(80.,price+1);
            prepare();
            const double temp=heatAt(epoch);const long tries=long(E.tries*share(epoch)/all);
            const int most=temp>THOT?E.hot:temp>TMID?E.mid:E.cold;
            for(long j=0;j<tries;j+=most){
                if(turn>=nb){for(int k=nb-1;k>0;k--)swap(tour[k],tour[draw(k+1)]);turn=0;}
                const int b=tour[turn++];
                rank(b);
                if(temp<TMID)quick(b,most,temp);else for(int t=0;t<most;t++)trial(b,temp);
                // every hundred tries the two prices move against what is missing or in excess
                for(due+=most;due>=100;due-=100){
                    price=max(0.,min(80.,price-ITEMSTEP*(count-target-1)*(2500./target)));
                    nu=max(0.,min(80.,nu-ORDERSTEP*(ocount-wanted-1)*(2500./target)));
                }
                if(epoch*8>E.epochs*7 && P.B<30 && turn%4==0)save();
            }
            shorten();
            if(epoch*2>E.epochs)save();
        }
        return out;
    }
};
