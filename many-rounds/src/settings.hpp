// Every setting by name, and its value for each type of warehouse. The type is told by the input's header: zones, batch limit
// and least items a round.
#pragma once
#include "policy.hpp"
#include "search.hpp"
struct Settings {
    Policy Q; Effort E;
    void set(const string &list){                            // "name=value name=value ..."
        struct F {const char *n;double *d;int *i;};
        const F f[]={{"du",&Q.du,0},{"dw",&Q.dw,0},{"dtau",&Q.dtau,0},{"dtop",&Q.dtop,0},{"w0",&Q.w0,0},{"w1",&Q.w1,0},{"gsoft",&Q.gsoft,0},{"age",&Q.age,0},{"agep",&Q.agep,0},{"agek",&Q.agek,0},
            {"c2",&Q.c[2],0},{"c3",&Q.c[3],0},{"c4",&Q.c[4],0},{"c5",&Q.c[5],0},{"c6",&Q.c[6],0},{"kq",&Q.kq,0},{"ki",&Q.ki,0},{"mw2",&Q.mw[2],0},{"mw3",&Q.mw[3],0},{"mw4",&Q.mw[4],0},{"mw5",&Q.mw[5],0},{"mw6",&Q.mw[6],0},
            {"fewer",&Q.fewer,0},{"ocap",&Q.ocap,0},{"haste",&Q.haste,0},{"lift",&Q.lift,0},{"match",&Q.match,0},{"copies",0,&Q.copies},
            {"tries",&E.tries,0},{"epochs",0,&E.epochs},{"heat",&E.heat,0},{"cool",&E.cool,0},{"chill",&E.chill,0},{"slope",&E.slope,0},{"hot",0,&E.hot},{"mid",0,&E.mid},{"cold",0,&E.cold},
            {"keep",0,&E.keep},{"wide",0,&E.wide},{"worst",0,&E.worst},{"relo",0,&E.relo},{"reseat",0,&E.reseat},{"swap",0,&E.swap},{"anyp",0,&E.anyp}};
        for(size_t at=0;at<list.size();){
            size_t end=list.find(' ',at);if(end==string::npos)end=list.size();
            const string s=list.substr(at,end-at);at=end+1;if(s.empty())continue;
            const size_t eq=s.find('=');bool ok=false;
            for(auto &x:f)if(eq!=string::npos && s.compare(0,eq,x.n)==0){const double v=atof(s.c_str()+eq+1);if(x.d)*x.d=v;else *x.i=int(v);ok=true;}
            if(!ok){fprintf(stderr,"unknown setting %s\n",s.c_str());exit(2);}
        }
    }
};
struct Type {int zones,limit,goal; const char *name,*deep,*one,*fast,*items;}; // one and items: what they change in deep; fast: in one
static const char *ALL="agep=2.3 agek=.8 ki=10";
static const Type TYPES[]={
    {50,50,2500,"medium",
     "du=.72 dw=1.75 dtau=17 dtop=56 w0=.42 w1=.45 gsoft=.64 age=1.1 c2=3.545 c3=19.9 c4=39 c5=59.5 c6=80 kq=40 mw3=.036 mw4=.077 mw5=.155 mw6=.24 fewer=45 haste=10 copies=8 "
     "tries=6.57e+06 epochs=350 heat=45 cool=3.7 slope=-.2 chill=.08 hot=85 mid=135 cold=250 keep=180 wide=100 worst=52 relo=12 reseat=5 swap=4 anyp=3",
     "mw3=.05 mw4=.089 mw5=.18 mw6=.275 fewer=52 copies=2 tries=5.5e5 epochs=100 heat=43 cool=4.8 slope=-.6 chill=.08 hot=130 mid=110 cold=330 keep=170 wide=98 worst=55 relo=12 reseat=5 swap=3 anyp=3",
     "c3=21.3 c4=43.1 c5=68.2 c6=94 mw3=.0485 mw4=.103 mw5=.208 mw6=.318 fewer=60 copies=1 tries=2e4 epochs=15 heat=30 chill=.2 hot=30 mid=30 cold=60",
     "mw3=0 mw4=0 mw5=0 mw6=0 fewer=0 haste=1e9 match=1"},
    {50,250,2500,"medium-longbatch",
     "du=.45 dw=2.15 dtau=16.5 dtop=56 w0=.3 w1=.4 gsoft=.6 age=.75 c2=-11.46 c3=-3 c4=7.4 c5=18.5 c6=30.4 kq=40 mw3=.032 mw4=.067 mw5=.135 mw6=.2 fewer=50 haste=6 copies=8 "
     "tries=5.535e+06 epochs=350 heat=42 cool=3.7 slope=.05 chill=.08 hot=150 mid=370 cold=650 keep=330 wide=92 worst=42 relo=10 reseat=5 swap=4 anyp=3",
     "mw3=.037 mw4=.077 mw5=.156 mw6=.23 fewer=55 copies=2 tries=3.7e5 epochs=80 heat=44 cool=3.5 slope=-.3 chill=.08 hot=140 mid=260 cold=430 keep=340 wide=85 worst=70 relo=12 reseat=5 swap=3 anyp=3",
     "c3=-1.4 c4=12.9 c5=29 c6=45 mw3=.0427 mw4=.0889 mw5=.18 mw6=.266 fewer=64 copies=1 tries=1.1e4 epochs=20 heat=30 chill=.2 hot=30 mid=30 cold=60",
     "mw3=0 mw4=0 mw5=0 mw6=0 fewer=0 haste=1e9 match=1"},
    {10,50,2500,"medium-fewzones",
     "du=.374 dw=1.6 dtau=12.2 dtop=53.5 w0=.36 w1=.57 gsoft=.62 age=.655 c2=4.074 c3=10.6 c4=18.4 c5=27 c6=34 kq=30 mw3=.045 mw4=.073 mw5=.19 mw6=.21 fewer=41 haste=1e9 copies=4 "
     "tries=5.94e+06 epochs=380 heat=27 cool=3.1 slope=-.1 chill=.05 hot=75 mid=150 cold=260 keep=195 wide=95 worst=55 relo=12 reseat=6 swap=4 anyp=3",
     "mw3=.049 mw4=.08 mw5=.208 mw6=.23 fewer=45 copies=2 tries=3.1e5 epochs=85 heat=29 cool=3.7 slope=-.3 chill=.12 hot=110 mid=110 cold=280 keep=150 wide=100 worst=65 relo=13 reseat=5 swap=2 anyp=3",
     "mw3=.0566 mw4=.0924 mw5=.24 mw6=.266 fewer=52 copies=1 tries=1.2e5 epochs=30 heat=29 chill=.2 hot=40 mid=40 cold=80",
     "mw3=0 mw4=0 mw5=0 mw6=0 fewer=0 haste=1e9 match=1"},
    {3,50,2500,"medium-fewerzones",
     "du=.284 dw=1.57 dtau=10.5 dtop=54 w0=.24 w1=.45 gsoft=.35 age=.54 c2=1.758 c3=4.7 c4=9.6 c5=16.4 c6=22.8 kq=25 mw3=.047 mw4=.06 mw5=.105 mw6=.145 fewer=34 haste=14 copies=4 "
     "tries=7.38e+06 epochs=350 heat=20 cool=2.3 slope=-.25 chill=.04 hot=90 mid=125 cold=155 keep=280 wide=86 worst=52 relo=14 reseat=5 swap=4 anyp=2",
     "mw3=.051 mw4=.066 mw5=.115 mw6=.16 fewer=38 copies=2 tries=5.4e5 epochs=100 heat=23 cool=2 slope=-.5 chill=.12 hot=130 mid=120 cold=210 keep=200 wide=93 worst=50 relo=13 reseat=5 swap=2 anyp=3",
     "mw3=.0589 mw4=.0762 mw5=.133 mw6=.185 fewer=44 copies=1 tries=1.7e5 epochs=30 heat=23 chill=.2 hot=40 mid=40 cold=80",
     "mw3=0 mw4=0 mw5=0 mw6=0 fewer=0 haste=1e9 match=1"},
    {100,50,25000,"large",
     "du=.8 dw=1.73 dtau=14.5 dtop=56 w0=.42 w1=.45 gsoft=.64 age=.9 c2=7.982 c3=26.1 c4=46.8 c5=68 c6=90 kq=40 mw3=.013 mw4=.032 mw5=.06 mw6=.09 fewer=145 ocap=.43 haste=60 copies=2 "
     "tries=1.179e+07 epochs=140 heat=42 cool=4 slope=-.3 chill=.08 hot=85 mid=130 cold=160 keep=195 wide=98 worst=56 relo=9 reseat=5 swap=3 anyp=4",
     "c3=27.9 c4=50.7 c5=74 c6=97.6 mw3=.015 mw4=.037 mw5=.07 mw6=.105 fewer=165 copies=1 tries=9.8e5 epochs=45 heat=25 cool=3 slope=-.1 chill=.095 hot=190 mid=120 cold=170 keep=140 wide=103 worst=72 relo=14 reseat=5 swap=4 anyp=3",
     "mw3=.015 mw4=.037 mw5=.07 mw6=.105 fewer=165 copies=1 tries=2e5 epochs=30 heat=16 cool=2 chill=.2 hot=40 mid=40 cold=100",
     "mw3=0 mw4=0 mw5=0 mw6=0 fewer=0 haste=1e9 match=1"},
    {10,50,25000,"large-fewzones",
     "du=.34 dw=1.45 dtau=11.5 dtop=54 w0=.36 w1=.57 gsoft=.62 age=.54 c2=2.427 c3=7.7 c4=15.8 c5=26.8 c6=39 kq=30 mw3=.011 mw4=.028 mw5=.075 mw6=.09 fewer=125 ocap=.43 haste=1e9 copies=2 "
     "tries=6.3e+06 epochs=150 heat=31 cool=2.6 slope=-.3 chill=.08 hot=75 mid=95 cold=130 keep=210 wide=75 worst=54 relo=9 reseat=5 swap=3 anyp=4",
     "c3=9.7 c4=20 c5=32.3 c6=45.8 mw3=.0125 mw4=.033 mw5=.087 mw6=.105 fewer=150 copies=1 tries=4.4e5 epochs=45 heat=13 cool=2.2 slope=-.1 chill=.1 hot=160 mid=170 cold=110 keep=130 wide=108 worst=75 relo=14 reseat=5 swap=4 anyp=3",
     "mw3=.0125 mw4=.033 mw5=.087 mw6=.105 fewer=150 copies=1 tries=3e5 epochs=30 heat=12 cool=2 chill=.2 hot=40 mid=40 cold=130",
     "mw3=0 mw4=0 mw5=0 mw6=0 fewer=0 haste=1e9 match=1"},
};
