// Online order picking for one warehouse, round by round.
// stdin : SKU count, zones, batch limit and least items a round, the SKU volumes, then for every round the stock units and the
//         complete orders that are new. Nothing about later rounds, the length of the run or the file is ever given.
// stdout: after every increment one JSON plan in Futuriti's verify.py format.   stderr: one log line per round:
//         round, items, walking, orders open, oldest open order's age, seconds, peak memory, orders finished; reference's open orders
// Arguments: the level of effort: deep (default), one, or fast; or items, deep without extra items; then, if wanted, a factor on the search's tries.
#include "settings.hpp"
#include <sys/resource.h>
#ifdef STUDY
#include "../study/study.hpp"
#endif
static int get(){int x;if(fread(&x,4,1,stdin)!=1)abort();return x;}
static void list(const vector<int> &v){putchar('[');for(size_t i=0;i<v.size();i++)printf("%s%d",i?",":"",v[i]);putchar(']');}
struct Waiting {int id,n,born; int sku[6];};
struct Shelf {int16_t x,y; int id,z;};
int main(int argc,char **argv){
    const int skus=get(),zones=get(),limit=get(),goal=get();
    vector<int> volume(skus);for(int &v:volume)v=get();
    Settings S;S.set(ALL);const string level=argc>1?argv[1]:"deep";const Type *type=nullptr;
    for(auto &t:TYPES)if(t.zones==zones && t.limit==limit && t.goal==goal)type=&t;
    if(!type){fputs("not one of the six types of warehouse\n",stderr);return 2;}
    S.set(type->deep);
    if(level=="one" || level=="fast")S.set(type->one);
    if(level=="fast")S.set(type->fast);else if(level=="items")S.set(type->items);else if(level!="deep" && level!="one"){fputs("deep, one, fast or items\n",stderr);return 2;}
#ifdef STUDY
    for(int i=2;i<argc;i++)S.set(argv[i]);
#else
    if(argc>2)S.E.tries*=atof(argv[2]);
#endif
    const Policy &Q=S.Q;initDistance();
    const Ramp ramp(Q);const LineCost cost(Q);Service C;
    vector<vector<Shelf>> shelf(skus);vector<Waiting> waiting;vector<int> articleOf(skus,-1);
    Released R;R.vol=volume;vector<std::unique_ptr<Reference>> refs;
    for(int k=0;k<Q.copies;k++)refs.emplace_back(new Reference(skus,zones,limit,goal,k));
    double price=0,nu=10;long ahead=0;int serial=0,round=0,inc;           // round: only for the ages of orders and the log
    while(fread(&inc,4,1,stdin)==1){
        const auto start=Clock::now();
        // ---- what is new
        const int extras=get(),fresh=get();
        vector<array<int,5>> units(inc+extras);for(auto &u:units)for(int &v:u)v=get();
        for(auto &u:units)shelf[u[1]].push_back({(int16_t)u[3],(int16_t)u[2],u[0],u[4]});
        auto release=[&](int from,int to){for(int j=from;j<to;j++)R.stock.push_back({0,units[j][1],units[j][2],units[j][3],units[j][4]});};
        if(extras){R.extras=extras;release(inc,inc+extras);}
        release(0,inc);
        const int old=waiting.size();
        for(int j=0;j<fresh;j++){Waiting o{};o.id=serial++;o.n=get();o.born=round;assert(o.n<=6);waiting.push_back(o);}
        for(int j=old;j<(int)waiting.size();j++){
            auto &o=waiting[j];R.first.push_back(R.sku.size());R.size.push_back(o.n);
            for(int k=0;k<o.n;k++){o.sku[k]=get();R.sku.push_back(o.sku[k]);}
        }
        // ---- the reference plays the round; the rewards by size answer to how the last one went
        for(auto &s:refs)s->step(R,round);
        double c[7];for(int k=1;k<7;k++)c[k]=C.rpicked?C.reward(Q,k):Q.c[k]+Q.lift;
        const double more=Q.match*ahead/2.638;               // orders released because of items picked beyond the reference's
        const double over=C.rpicked?C.open-(C.ropen-Q.fewer+more):0;  // open orders beyond the number wanted after the last round
        C.observe(refs);
        long most=0;for(auto &s:refs)most=max(most,s->picked);
        // ---- the round's problem
        Problem P;P.zones=zones;P.limit=limit;
        P.floor=max<long>(goal,most-C.picked);P.target=max(P.floor,goal+1);      // in all never fewer items than the reference, or it would lack stock
        const int least=std::ceil(goal/2.64/limit);          // batches that the least items need
        const double carry=over>NEAR*goal?max(0.,over-max(Q.haste,over/10)):0;       // a small excess goes at once, a large one bit by bit
        const int ask=int(waiting.size())-int(std::floor(C.ropen-Q.fewer+more+carry)),cap=goal*Q.ocap;      // orders to finish, and the most a round is asked for
        P.orders=max(0,min(ask,cap));P.B=max(least,(P.orders+limit-1)/limit);
        vector<int> arts;
        for(auto &o:waiting)for(int k=0;k<o.n;k++)if(articleOf[o.sku[k]]<0){articleOf[o.sku[k]]=arts.size();arts.push_back(o.sku[k]);}
        const int na=arts.size();P.as.resize(na+1);vector<int> unit;vector<double> dear(na);
        for(int a=0;a<na;a++){
            P.as[a]=P.cop.size();auto &v=shelf[arts[a]];assert(!v.empty());
            double sum=0,top=0;for(auto &u:v){const double q=cost.weight(u.x,u.y);sum+=q;top=max(top,q);}
            dear[a]=cost.expected(sum);
            for(auto &u:v){
                const int phi=std::lround(8*min(120.,Q.gsoft*(cost.rise(sum,top)-cost.rise(sum,cost.weight(u.x,u.y)))));
                P.cop.push_back({u.x,u.y,a,u.z,volume[arts[a]],phi});unit.push_back(u.id);
            }
        }
        P.as[na]=P.cop.size();
        for(auto &o:waiting){
            Order1 r{};r.n=o.n;const int age=min(DUE,round-o.born);double worth=c[o.n]+ramp.reward[o.n][age];
            for(int k=0;k<o.n;k++){r.a[k]=articleOf[o.sku[k]];worth+=ramp.share[age]*dear[r.a[k]];}
            r.must=age>=DUE;r.rew=std::lround(8*worth);P.ord.push_back(r);
        }
        for(int a:arts)articleOf[a]=-1;
#ifdef STUDY
        keepProblem(P,round,price,nu);
#endif
        // ---- search
        Search search(P,S.E,price,nu);const Plan1 plan=search.run();price=search.price;nu=search.nu;
        // ---- check, print and apply
        int count=0,finished=0;long walk=0;vector<char> used(P.cop.size(),0);bool first=true;
        putchar('[');
        for(auto &b:plan){
            assert((int)b.orders.size()<=limit);
            vector<int> need,have,out;
            for(int o:b.orders){
                auto &w=waiting[o];assert(w.id>=0);out.push_back(w.id);w.id=-1;++finished;++C.fin[w.n];C.wait[w.n]+=round-w.born;
                need.insert(need.end(),P.ord[o].a,P.ord[o].a+w.n);
            }
            printf(first?"[":",[");first=false;list(out);printf(",[");bool one=true;
            for(auto &w:b.walks){
                int x=0,y=0,load=0;out.clear();
                for(int i:w){auto &u=P.cop[i];assert(!used[i] && u.z==P.cop[w[0]].z);used[i]=1;have.push_back(u.a);load+=u.v;walk+=dist(x,y,u.x,u.y);x=u.x;y=u.y;out.push_back(unit[i]);++count;}
                walk+=dist(x,y,0,0);assert(load<=1000);
                if(!one)putchar(',');
                list(out);one=false;
            }
            std::sort(need.begin(),need.end());std::sort(have.begin(),have.end());assert(need==have);
            printf("]]");
        }
        puts("]");fflush(stdout);
        if(count<P.floor){fprintf(stderr,"short round: %d of %d\n",count,P.floor);return 3;}
        for(int a=0;a<na;a++){auto &v=shelf[arts[a]];size_t w=0;for(int i=P.as[a];i<P.as[a+1];i++)if(!used[i])v[w++]=v[i-P.as[a]];v.resize(w);}
        waiting.erase(std::remove_if(waiting.begin(),waiting.end(),[](auto &o){return o.id<0;}),waiting.end());
        std::fill(C.queue,C.queue+7,0);int oldest=-1;for(auto &o:waiting){++C.queue[o.n];oldest=max(oldest,round-o.born);}
        C.open=waiting.size();C.picked+=count;ahead=C.picked-most;
        if(oldest>=DUE){fputs("an order missed the deadline\n",stderr);return 4;}
        struct rusage use;getrusage(RUSAGE_SELF,&use);
        fprintf(stderr,"%d %d %ld %zu %d %.6f %ld %d | ref open %.0f c",round,count,walk,waiting.size(),oldest,since(start),(long)use.ru_maxrss,finished,C.ropen);
        for(int k=2;k<7;k++)fprintf(stderr," %.1f",c[k]);
        fprintf(stderr," B %d",P.B);
#ifdef STUDY
        fprintf(stderr," bal");for(int k=2;k<7;k++)fprintf(stderr," %.2f",C.late(k,0));
        fprintf(stderr," q");for(int k=2;k<7;k++)fprintf(stderr," %.0f",C.queue[k]-C.rqueue[k]);
#endif
        fputc('\n',stderr);
        ++round;
    }
    struct rusage use;getrusage(RUSAGE_SELF,&use);
    fprintf(stderr,"# cpu %.2f\n",use.ru_utime.tv_sec+use.ru_utime.tv_usec*1e-6+use.ru_stime.tv_sec+use.ru_stime.tv_usec*1e-6);
}
