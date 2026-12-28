// Shared basics: the benchmark's walking distance, a clock and a random generator with a fixed start.
#pragma once
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <numeric>
#include <string>
#include <vector>
#include <arm_neon.h>
using std::vector; using std::min; using std::max; using std::abs; using std::array; using std::pair; using std::string; using std::swap;
using Clock=std::chrono::steady_clock;
static inline double since(Clock::time_point a){return std::chrono::duration<double>(Clock::now()-a).count();}

// Between aisles the way leads over the middle aisle (y=0) or, for two places on the same side, over the end of that side.
// The end is 50 beyond the middle for y<0 and 49 for y>0; a way that starts at y>=0 is charged 98 there and one that starts at y<0 100.
static int16_t viaT[101*101];
static inline void initDistance(){
    for(int a=-50;a<=50;a++)for(int b=-50;b<=50;b++){
        const int d=abs(a)+abs(b);
        viaT[(50+a)*101+50+b]=a*b<0?d:min(d,(a<0?100:98)-d);
    }
}
static inline int dist(int ax,int ay,int bx,int by){
    return ax==bx?abs(ay-by):abs(ax-bx)+viaT[(50+ay)*101+50+by];
}

struct Rng {                                             // xoshiro256**
    uint64_t s[4]={0x9E3779B97F4A7C15ull,0xBF58476D1CE4E5B9ull,0x94D049BB133111EBull,1701};
    Rng(){for(int i=0;i<16;i++)next();}
    static uint64_t rotl(uint64_t x,int k){return (x<<k)|(x>>(64-k));}
    uint64_t next(){
        const uint64_t r=rotl(s[1]*5,7)*9,t=s[1]<<17;
        s[2]^=s[0];s[3]^=s[1];s[1]^=s[2];s[0]^=s[3];s[2]^=t;s[3]=rotl(s[3],45);
        return r;
    }
    int draw(int n){return int(((next()>>32)*uint64_t(n))>>32);}
};
