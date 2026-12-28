// What a round is asked to do: the reward for picking each waiting order now, the worth of the copies that stay on the
// shelf, and how many orders, items and batches to aim at. All of it depends only on what has been released so far.
#pragma once
#include "problem.hpp"
#include "reference.hpp"
struct Policy {
    // What a line will cost to pick: a soft minimum over the article's copies on the shelf of du*|x| + dw*min(|y|,dtop-|y|),
    // with softness dtau; fitted to the walking that finished rounds needed.
    double du=0,dw=0,dtau=10,dtop=50;
    double w0=0,w1=0;                     // share of a line's expected cost that is paid for picking it now: in a new order, and in one eleven rounds old
    double gsoft=0;                       // share of what taking a copy adds to the next line's expected cost that is charged to it
    double age=1,agep=2,agek=1;           // reward by age a and size n: age * 2.638 * (n/2.638)^agek * 11 * (a/11)^agep
    double c[7]={};                       // reward per order by size at the start of a run; it moves with the service, below
    // service, measured against the reference
    double kq=0,ki=0;                     // how the rewards by size answer to the size's queue and to its balance of waits
    double mw[7]={};                      // rounds by which a size's mean wait is to stay below the reference's
    double fewer=0;                       // open orders to stay below the reference's
    double ocap=.4;                       // most orders a round is made to finish, per item of the minimum; the same in every round
    double haste=1e9;                     // while more orders are open than wanted, as at the start of a run: by how many a round the excess is to shrink
    double lift=0;                        // added to every order's reward; well below zero where no more items than needed are to be picked
    double match=0;                       // 1: orders released only because more items were picked than in the reference may stay open (level items)
    int copies=4;                         // of the reference
};
static const int DUE=12;                  // an order this old is picked now
static const double NEAR=.012;            // an excess of open orders below this, per item of the minimum, counts as small
static const double SWING=40;             // the rewards by size move at most this far
struct Service {
    // this program: orders finished and rounds waited by size, orders waiting by size and in all, items picked
    long fin[7]={},wait[7]={}; int queue[7]={},open=0; long picked=0;
    // the reference, averaged over its copies
    double rfin[7]={},rwait[7]={},rqueue[7]={},ropen=0; long rpicked=0;
    void observe(const vector<std::unique_ptr<Reference>> &S){
        const double n=S.size();ropen=0;rpicked=0;
        for(int k=1;k<7;k++){rfin[k]=rwait[k]=rqueue[k]=0;for(auto &s:S){rfin[k]+=s->fin[k]/n;rwait[k]+=s->wait[k]/n;rqueue[k]+=s->by[k]/n;}}
        for(auto &s:S){ropen+=s->left/n;rpicked+=s->picked/long(S.size());}
    }
    // how much longer the finished orders of size k have waited than under the reference, less m rounds each; in rounds of its queue
    double late(int k,double m) const {return (rfin[k]>0?(wait[k]-rwait[k]/rfin[k]*fin[k])/max(1.,rqueue[k]):0)+m*fin[k]/max(1.,rqueue[k]);}
    // The reward for an order of size k. Two things move it: how much longer the size's queue is than the reference's (as many
    // more may wait as this program picks more items), and how much longer the size has waited so far. Size 2 keeps its reward: the
    // number of orders to finish is given to the search outright, so only the others' rewards against it matter.
    double reward(const Policy &Q,int k) const {
        if(k<3)return Q.c[k]+Q.lift;
        const double q=(queue[k]-rqueue[k]*(picked/double(rpicked)))/max(1.,rqueue[k]);
        return Q.c[k]+Q.lift+max(-SWING,min(SWING,Q.kq*q+Q.ki*late(k,Q.mw[k])));
    }
};
struct Ramp {                                            // what grows with an order's age
    double reward[7][DUE+1]={},share[DUE+1]={};          // by size and age; and the share of its lines' expected costs that is paid
    Ramp(const Policy &Q){
        for(int a=0;a<=DUE;a++){
            const double rise=std::pow(a/11.,Q.agep);share[a]=Q.w0+(Q.w1-Q.w0)*rise;
            for(int k=1;k<7;k++)reward[k][a]=Q.age*2.638*std::pow(k/2.638,Q.agek)*11*rise;
        }
    }
};
struct LineCost {                                        // expected cost of a line, and what taking a copy adds to the next one's
    double u,w,tau,top,fresh=0,base=0;
    LineCost(const Policy &Q):u(Q.du),w(Q.dw),tau(Q.dtau),top(Q.dtop){
        int n=0;double z=0;for(int x=-50;x<50;x++)for(int y=-50;y<50;y++)if(x && y){z+=weight(x,y);++n;}
        fresh=z/n;base=-tau*std::log(3.6*z/n);           // a new copy at a random place; a usual article
    }
    double weight(int x,int y) const {const double a=abs(y);return std::exp(-(u*abs(x)+w*max(0.,min(a,top-a)))/tau);}
    double expected(double sum) const {return -tau*std::log(sum)-base;}
    // the next order for the article brings one new copy with it, so that copy is counted
    double rise(double sum,double q) const {return tau*std::log((sum+fresh)/max(1e-9,sum+fresh-q));}
};
