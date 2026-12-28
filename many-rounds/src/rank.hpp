// Ranked offers: for one batch as it stands now, the waiting orders and the orders of other batches
// that would cost least there. For a copy at depth h in an aisle without stops, the cheapest gap over any set of walks is
// min(2h+A, B, C-2h) with three numbers for the aisle and side, so the walks of a zone are first turned into these small
// tables, and copies are priced from them sixteen at a time; aisles that hold a stop are priced against its two edges too.
// Estimates only choose what is tried; a trial prices exactly.
#pragma once
#include "core.hpp"
struct Rank {
    // the copies on offer by zone: place, volume, home (depot and back), out (depot to it), discount, and what changes
    // through the round: cap (what it must beat to matter), dest (whose price it is)
    // sorted by side of the middle aisle, aisle and depth, in blocks of sixteen that lie on one side within sixteen aisles
    struct Zone {
        int pad=0,vmax=0; vector<int8_t> x,y; vector<uint8_t> ay,v,home,out,phi,cap,rel; vector<int> dest;
        vector<uint8_t> side,base; uint16_t first[2][101],last[2][101];      // per block: side and first aisle; per side and aisle: its blocks
        void resize(size_t n){for(auto *w:{&x,&y})w->resize(n);for(auto *w:{&ay,&v,&home,&out,&phi,&cap,&rel})w->resize(n);dest.resize(n);side.resize(n/16);base.resize(n/16);}
    };
    struct Copy {int unit,art; int8_t x,y; uint8_t v,home,out,phi;};
    // the orders of one size, with their articles. The estimates est lie line by line: first those of all first lines from place 'from' on,
    // then those of all second lines, and so on
    struct Class {vector<int> all,own[6]; int from=0; vector<int16_t> rew,add,e;};
    struct Pick {int e,o,n,i;};                              // estimate, order, its size, its place among the orders of that size
    vector<vector<Copy>> stock; vector<Zone> Z; vector<int16_t> est,direct; Class C[7]; vector<Pick> picks,found; int arts=0;
    vector<int> at,line,to,busy; vector<char> mark;          // an order's place among those of its size; the place of an article's estimate, of a used copy's; the copies in use
    vector<array<int,2>> twin;                               // a line of an article that another line asks for too, and that line
    // U: units 1..n; cb: first unit of each article
    template<class Unit,class Req> void init(int zones,const vector<Unit> &U,const vector<int> &cb,const vector<Req> &req){
        vector<int> local,num(cb.size(),-1);at.resize(req.size());mark.assign(U.size(),0);to.assign(U.size(),0);
        for(int o=0;o<(int)req.size();o++){
            auto &q=req[o];auto &c=C[q.n];at[o]=c.all.size();c.all.push_back(o);
            for(int l=0;l<q.n;l++){int &k=num[q.a[l]];if(k<0){k=local.size();local.push_back(q.a[l]);}c.own[l].push_back(k);}
        }
        arts=local.size();Z.assign(zones,{});stock.assign(zones,{});
        for(int k=0;k<arts;k++)for(int i=cb[local[k]];i<cb[local[k]+1];i++){
            auto &u=U[i];stock[u.z].push_back({i,k,(int8_t)u.x,(int8_t)u.y,(uint8_t)min<int>(255,u.v),(uint8_t)u.home,(uint8_t)dist(0,0,u.x,u.y),(uint8_t)max<int>(0,min<int>(120,u.phi))});
        }
        for(auto &v:stock)std::sort(v.begin(),v.end(),[](auto &p,auto &q){if((p.y>0)!=(q.y>0))return p.y<0;if(p.x!=q.x)return p.x<q.x;return p.y!=q.y?p.y<q.y:p.unit<q.unit;});
    }
    // What the batches share: the copies on offer, one price for all free copies of a line that a waiting order asks for and one for each
    // copy in use, and what each costs from the depot alone. Orders at places before end are in the plan; gaps dearer than limit are not told apart.
    template<class Req> void prepare(const vector<Req> &req,int end,int limit){
        line.assign(arts,-1);twin.clear();for(int i:busy)mark[i]=0;
        busy.clear();int spare=0;
        for(int n=1;n<7;n++){
            auto &c=C[n];const int m=c.all.size();c.rew.resize(m);c.add.resize(m);c.from=spare;spare+=n*m;
            for(int i=0;i<m;i++){auto &q=req[c.all[i]];c.rew[i]=std::lround(q.reward);c.add[i]=q.loc<end?8:0;}
            for(int l=0,k=c.from;l<n;l++)for(int i=0;i<m;i++,k++){
                auto &q=req[c.all[i]];
                if(q.loc<end){const int u=q.bound[l];to[u]=k;mark[u]=1;busy.push_back(u);}
                else{int &a=line[c.own[l][i]];if(a<0)a=k;else twin.push_back({k,a});}
            }
        }
        direct.assign(spare+1,500);est.resize(spare+1);
        for(size_t zi=0;zi<Z.size();zi++){
            auto &z=Z[zi];auto &v=stock[zi];z.resize(v.size()+16*20);z.vmax=0;int t=-1,k=16,side=-1,x0=0;                // t: block, k: places taken in it
            for(int s:{0,1})for(int a=0;a<101;a++)z.first[s][a]=1,z.last[s][a]=0;
            auto fill=[&]{for(;k<16;k++){const int j=16*t+k;z.x[j]=z.y[j]=1;z.ay[j]=z.rel[j]=z.phi[j]=z.cap[j]=0;z.v[j]=255;z.home[j]=4;z.out[j]=2;z.dest[j]=spare;}};
            for(auto &c:v){
                int d;const int16_t alone=c.home-c.phi;
                if(mark[c.unit]){d=to[c.unit];direct[d]=alone;}
                else if(line[c.art]>=0){d=line[c.art];direct[d]=min(direct[d],alone);}
                else continue;
                const int s=c.y>0,a=c.x+50;
                if(k==16 || s!=side || a>=x0+16){if(t>=0)fill();++t;k=0;side=s;x0=a;z.side[t]=s;z.base[t]=a;}
                if(z.first[s][a]>z.last[s][a])z.first[s][a]=t;
                z.last[s][a]=t;const int j=16*t+k++;
                z.x[j]=c.x;z.y[j]=c.y;z.ay[j]=abs(c.y);z.rel[j]=a-x0;z.phi[j]=c.phi;z.v[j]=c.v;z.home[j]=c.home;z.out[j]=c.out;z.dest[j]=d;z.vmax=max<int>(z.vmax,c.v);
            }
            if(t>=0)fill();
            z.pad=16*(t+1);
        }
        for(auto &t:twin)direct[t[0]]=direct[t[1]];
        for(auto &z:Z)for(int j=0;j<z.pad;j++)z.cap[j]=z.dest[j]==spare?0:(uint8_t)max(0,min(limit,direct[z.dest[j]]+z.phi[j]));
    }
    // the three tables of a set of walks: by side of the middle aisle (0: y<0) and aisle
    struct Field {uint8_t t[2][3][128]; int room; void clear(int r){memset(t,255,sizeof t);room=r;}};
    Field fields[65];
    static void add(Field &F,const int8_t *px,const int8_t *py,const uint8_t *d,int n){
        static const uint8_t ramp[16]={0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
        const uint8x16_t steps=vld1q_u8(ramp);const int far=1000;
        for(int e=0;e<=n;e++){                                             // from stop e to stop e+1; 0 and n+1 are the depot
            const int a=abs(py[e]),b=abs(py[e+1]),lo=min(px[e],px[e+1])+50,hi=max(px[e],px[e+1])+50,v=d[e]-(hi-lo);
            uint8x16_t c[2][3];
            for(int s:{0,1}){
                // to a depth h on side s: min(h+a, K-h), the second by the end of the aisle and only on the stop's own side
                const int E=s?98:100,Kp=!e?98:(py[e]>0)==(s==1)?E-a:far,Kq=e==n?E:(py[e+1]>0)==(s==1)?E-b:far;
                c[s][0]=vdupq_n_u8(min(255,a+b-v));c[s][1]=vdupq_n_u8(min(255,min(a+Kq,b+Kp)-v));c[s][2]=vdupq_n_u8(min(255,Kp+Kq-v));
            }
            const uint8x16_t L=vdupq_n_u8(lo),H=vdupq_n_u8(hi);
            for(int i=0;i<112;i+=16){
                const uint8x16_t ix=vaddq_u8(steps,vdupq_n_u8(i)),off=vorrq_u8(vqsubq_u8(L,ix),vqsubq_u8(ix,H)),X=vqaddq_u8(off,off);
                for(int s:{0,1})for(int k=0;k<3;k++)vst1q_u8(F.t[s][k]+i,vminq_u8(vld1q_u8(F.t[s][k]+i),vqaddq_u8(X,c[s][k])));
            }
        }
    }
    // The copies of a block whose gap matters are first listed, without a branch, and then lower their lines' estimates one by one.
    struct Squeeze {uint8_t at[256][8],many[256]; Squeeze(){for(int m=0;m<256;m++){int n=0;for(int t=0;t<8;t++)if(m>>t&1)at[m][n++]=t;many[m]=n;while(n<8)at[m][n++]=0;}}};
    static inline const Squeeze squeeze;
    uint32_t place[4096]; int8_t gain[4096]; int listed=0;
    void lower(const Zone &z,int j,uint8x16_t best,uint8x16_t cap){
        static const uint8_t bit[16]={1,2,4,8,16,32,64,128,1,2,4,8,16,32,64,128};
        uint8x16_t f=vandq_u8(vcltq_u8(best,cap),vld1q_u8(bit));f=vpaddq_u8(f,f);f=vpaddq_u8(f,f);f=vpaddq_u8(f,f);
        const unsigned mask=vgetq_lane_u16(vreinterpretq_u16_u8(f),0);const int8x16_t v=vreinterpretq_s8_u8(vsubq_u8(best,vld1q_u8(&z.phi[j])));
        for(int h:{0,8}){
            const unsigned m=mask>>h&255;const uint8x8_t at=vld1_u8(squeeze.at[m]);const uint16x8_t w=vmovl_u8(at);const uint32x4_t from=vdupq_n_u32(j+h);
            vst1_s8(gain+listed,vqtbl1_s8(v,vadd_u8(at,vdup_n_u8(h))));
            vst1q_u32(place+listed,vaddw_u16(from,vget_low_u16(w)));vst1q_u32(place+listed+4,vaddw_high_u16(from,w));
            listed+=squeeze.many[m];
        }
        if(listed>4096-24)apply(z);
    }
    void apply(const Zone &z){
        const int *to=z.dest.data();int16_t *E=est.data();
        for(int k=0;k<listed;k++){int16_t &e=E[to[place[k]]];e=min(e,int16_t(gain[k]));}
        listed=0;
    }
    // cheapest gap over the given walks for every copy of a zone, into est; walk(k,px,py,d,n,load) gives the k-th
    template<class Walk> void price(Zone &z,int nw,const Walk &walk){
        const uint8x16_t ones=vdupq_n_u8(255),none=vdupq_n_u8(0);int nf=1;bool open=false;
        fields[0].clear(255);
        for(int k=0;k<nw;k++){
            const int8_t *px,*py;const uint8_t *d;int n,load;walk(k,px,py,d,n,load);const int room=min(255,1000-load);
            if(room>=z.vmax){add(fields[0],px,py,d,n);open=true;}
            else{fields[nf].clear(room);add(fields[nf++],px,py,d,n);}      // a nearly full walk: only for what still fits
        }
        for(int j=0,t=0;j<z.pad;j+=16,t++){
            const uint8x16_t cap=vld1q_u8(&z.cap[j]),rel=vld1q_u8(&z.rel[j]),ay=vld1q_u8(&z.ay[j]),h2=vaddq_u8(ay,ay);uint8x16_t best=cap;
            const int s=z.side[t],x0=z.base[t];
            for(int k=open?0:1;k<nf;k++){
                const Field &F=fields[k];
                uint8x16_t g=vminq_u8(vqaddq_u8(vqtbl1q_u8(vld1q_u8(F.t[s][0]+x0),rel),h2),vqsubq_u8(vqtbl1q_u8(vld1q_u8(F.t[s][2]+x0),rel),h2));
                g=vminq_u8(g,vqtbl1q_u8(vld1q_u8(F.t[s][1]+x0),rel));
                if(k)g=vbslq_u8(vcleq_u8(vld1q_u8(&z.v[j]),vdupq_n_u8(F.room)),g,ones);
                best=vminq_u8(best,g);
            }
            lower(z,j,best,cap);
        }
        // in the aisle of a stop the way to it is direct
        for(int k=0;k<nw;k++){
            const int8_t *px,*py;const uint8_t *d;int n,load;walk(k,px,py,d,n,load);const uint8x16_t room=vdupq_n_u8(min(255,1000-load));
            for(int e=1;e<=n;e++){
                const int8x16_t X=vdupq_n_s8(px[e]),Y=vdupq_n_s8(py[e]);const uint8x16_t d0=vdupq_n_u8(d[e-1]),d1=vdupq_n_u8(d[e]);
                uint8x16_t ad[2],same[2],bord[2];int8x16_t qx[2],qy[2];
                for(int g:{0,1}){const int x=px[e-1+2*g],y=py[e-1+2*g];qx[g]=vdupq_n_s8(x);qy[g]=vdupq_n_s8(y);ad[g]=vdupq_n_u8(abs(y));same[g]=y>0?ones:none;bord[g]=vdupq_n_u8(y<0?100:98);}
                for(int s:{0,1})for(int t=z.first[s][px[e]+50];t<=z.last[s][px[e]+50];t++){
                    const int j=16*t;const int8x16_t x=vld1q_s8(&z.x[j]),y=vld1q_s8(&z.y[j]);const uint8x16_t ay=vld1q_u8(&z.ay[j]),neg=s?none:ones,cap=vld1q_u8(&z.cap[j]);
                    const uint8x16_t near=vreinterpretq_u8_s8(vabdq_s8(y,Y));uint8x16_t c[2];
                    for(int g:{0,1}){
                        if(!g && e==1){c[g]=vld1q_u8(&z.out[j]);continue;}
                        if(g && e==n){c[g]=vsubq_u8(vld1q_u8(&z.home[j]),vld1q_u8(&z.out[j]));continue;}
                        const uint8x16_t sum=vaddq_u8(ay,ad[g]),over=vbslq_u8(veorq_u8(neg,same[g]),vminq_u8(sum,vsubq_u8(bord[g],sum)),sum);
                        c[g]=vbslq_u8(vceqq_s8(x,qx[g]),vreinterpretq_u8_s8(vabdq_s8(y,qy[g])),vaddq_u8(vreinterpretq_u8_s8(vabdq_s8(x,qx[g])),over));
                    }
                    uint8x16_t best=vminq_u8(vqsubq_u8(vqaddq_u8(c[0],near),d0),vqsubq_u8(vqaddq_u8(c[1],near),d1));
                    best=vbslq_u8(vandq_u8(vceqq_s8(x,X),vcleq_u8(vld1q_u8(&z.v[j]),room)),best,ones);
                    lower(z,j,vminq_u8(best,cap),cap);
                }
            }
        }
        apply(z);
    }
    // the keep best orders by estimated energy: walking less reward less the price of its items
    // guess: an energy that at least keep orders are likely to stay under, from the batch's last ranking; updated
    void choose(int keep,double price,int &guess){
        static int hist[2048];const int shift=1024;size_t all=0;for(auto &c:C)all+=c.all.size();
        found.resize(all+8);
        for(int n=1;n<=6;n++){
            auto &c=C[n];const int m=c.all.size();if(!m)continue;
            c.e.resize(m+8);const int base=int(std::lround(-price*n));int16_t *e=c.e.data();const int16_t *r=c.rew.data(),*a=c.add.data();
            for(int i=0;i<m;i++)e[i]=a[i]-r[i]+base;
            for(int l=0;l<n;l++){const int16_t *A=&est[c.from+l*m];for(int i=0;i<m;i++)e[i]+=A[i];}
            for(int k=m;k<m+8;k++)e[k]=32000;
        }
        for(;;guess+=60){
            int got=0;
            for(int n=1;n<=6;n++){
                auto &c=C[n];const int m=c.all.size();if(!m)continue;const int16_t *e=c.e.data();const int *o=c.all.data();const int16x8_t lim=vdupq_n_s16(guess);
                for(int i=0;i<m;i+=8){
                    uint64_t f=vget_lane_u64(vreinterpret_u64_u8(vmovn_u16(vcltq_s16(vld1q_s16(e+i),lim))),0)&0x0101010101010101ull;
                    while(f){const int t=i+(__builtin_ctzll(f)>>3);f&=f-1;found[got++]={e[t],o[t],n,t};}
                }
            }
            if(got<keep && got<(int)all && guess<4000)continue;             // too few: look again with a wider net
            // counting sort: the energies are small whole numbers
            int lo=2047,hi=0;memset(hist,0,sizeof hist);
            for(int i=0;i<got;i++){const int k=max(0,min(2047,found[i].e+shift));++hist[k];lo=min(lo,k);hi=max(hi,k);}
            int cut=lo,sum=0;while(cut<=hi && sum<keep)sum+=hist[cut++];
            guess=cut-shift+12;                                            // a little room for next time
            int at=0;for(int k=lo;k<cut;k++){const int h=hist[k];hist[k]=at;at+=h;}
            picks.resize(at);
            for(int i=0;i<got;i++){const int k=max(0,min(2047,found[i].e+shift));if(k<cut)picks[hist[k]++]=found[i];}
            if((int)picks.size()>keep)picks.resize(keep);
            return;
        }
    }
};
