// Exchanges of complete orders. Change only the walks touched by the
// proposal, saving the edits so a rejected move can be undone cheaply.
struct Walk {
    int load=0;
    vector<int> t={depot,depot};
};
struct Edit {int zone,walk,pos,item;bool added;};
struct Search {
    int nb,walking=0,count=0;
    vector<vector<Walk>> hall;
    vector<int> slot; // first nb*limit positions are assigned. Others are the waiting pool
    vector<array<int,6>> bound;
    vector<Edit> undo;
    vector<int> bucket;
    vector<int> where;
    int change=0;
    int draw(int n){return int((uint64_t(rng())*n)>>32);}
    double uniform(){return (rng()+.5)/4294967296.;}
    int size(int id) const {return id<0?0:orders[id].n;}
    Search(const Plan& p):nb(p.size()),hall(nb*nz),slot(nb*limit,-1),bound(orders.size()),where(orders.size()) {
        vector<vector<int>> ids(copies.size());
        for(int b=0;b<nb;b++) {
            walking+=length(p[b]); count+=units(p[b]);
            for(auto& r:p[b].routes) {
                auto &w=hall[b*nz+r.z].emplace_back();
                w.load=r.load;
                w.t.insert(w.t.begin()+1,r.seq.begin(),r.seq.end());
                for(int i:r.seq) ids[stock[i].art].push_back(i);
            }
            int j=b*limit;
            for(int o:p[b].orders) {
                slot[j++]=o;
                for(int k=0;k<size(o);k++) {
                    auto &c=ids[orders[o].a[k]]; assert(!c.empty());
                    bound[o][k]=c.back(); c.pop_back();
                }
            }
        }
        for(int o=0;o<(int)orders.size();o++) {
            if(!assigned[o]) slot.push_back(o);
            // Bias proposals toward orders with cheap stock near a cross aisle.
            int cost=0;
            for(int j=0;j<size(o);j++) {
                int best=INF;
                for(int i:copies[orders[o].a[j]]) {
                    const auto &s=stock[i];
                    best=min(best,2*abs(s.y)+abs(s.x));
                }
                cost+=best;
            }
            int weight=1+int(30*exp(-max(0.,double(cost)/size(o)-15.)/12.));
            bucket.insert(bucket.end(),weight,o);
        }
        for(int i=0;i<(int)slot.size();i++) if(slot[i]>=0) where[slot[i]]=i;
    }
    Plan dump() {
        Plan p;
        for(int b=0;b<nb;b++) {
            Batch m;
            for(int j=b*limit;j<(b+1)*limit;j++) if(slot[j]>=0) m.orders.push_back(slot[j]);
            for(int z=0;z<nz;z++) for(auto& w:hall[b*nz+z]) if(w.t.size()>2)
                m.routes.push_back({z,w.load,vector<int>(w.t.begin()+1,w.t.end()-1)});
            if(!m.orders.empty()) p.push_back(std::move(m));
        }
        return p;
    }
    void edit(int z,int k,int j,int i,bool add) {
        auto &w=hall[z][k];
        taken[i]=add;
        if(add) {
            w.t.insert(w.t.begin()+j,i);
            w.load+=stock[i].vol;
        } else {
            assert(w.t[j]==i);
            w.t.erase(w.t.begin()+j);
            w.load-=stock[i].vol;
        }
    }
    void remove_order(int b,int o) {
        for(int j=0;j<size(o);j++) {
            int i=bound[o][j],z=b*nz+stock[i].z;
            auto &walks=hall[z];
            int k=0;
            for(;k<(int)walks.size();k++) {
                auto &t=walks[k].t;
                auto it=find(t.begin()+1,t.end(),i);
                if(it==t.end()) continue;
                change+=dist(it[-1],it[1])-dist(it[-1],i)-dist(it[1],i);
                int pos=it-t.begin();
                undo.push_back({z,k,pos,i,false});
                edit(z,k,pos,i,false); break;
            }
            assert(k<(int)walks.size());
        }
    }
    bool place(int b,int o,int stop) {
        int n=size(o);
        if(!n) return true;
        int offset=draw(n);
        for(int j=0;j<n;j++) {
            int a=orders[o].a[(j+offset)%n];
            Place best;
            for(int i:copies[a]) if(!taken[i]) {
                auto &s=stock[i];
                auto &walks=hall[b*nz+s.z];
                int home=dist(i,depot);
                if(2*home<best.extra) best={2*home,i,-1,1};
                for(int k=0;k<(int)walks.size();k++) if(walks[k].load+s.vol<=cap) {
                    auto &t=walks[k].t;
                    int left=home;
                    for(int pos=1;pos<(int)t.size();pos++) {
                        int right=dist(t[pos],i),d=left+right-dist(t[pos-1],t[pos]);
                        if(d<best.extra || (d==best.extra && best.route<0)) best={d,i,k,pos};
                        left=right;
                    }
                }
            }
            change+=best.extra;
            if(change>stop || best.item<0) return false;
            int z=b*nz+stock[best.item].z;
            if(best.route<0) {
                best.route=hall[z].size();
                hall[z].emplace_back();
            }
            undo.push_back({z,best.route,best.pos,best.item,true});
            edit(z,best.route,best.pos,best.item,true);
        }
        return true;
    }
    // Periodically reprice each outstanding order at each batch.
    // This list is only for proposal sampling. Exact cost and stock
    // availability are recomputed in trial() before accepting a trade.
    vector<vector<int>> cheap;
    void rank_offers() {
        cheap.resize(nb);
        vector<int> estimate(copies.size(),INF);

        vector<int> base(copies.size(),INF);
        for(int a:active) {
            for(int i:copies[a]) if(!taken[i]) {

                base[a]=min(base[a],2*dist(i,depot));
            }
        }
        vector<int> owned(stock.size(),INF);
        for(int j=0;j<nb*limit;j++) {
            int o=slot[j];
            for(int k=0;k<size(o);k++) {
                int i=bound[o][k]; owned[i]=2*dist(i,depot);
            }
        }
        vector<int> waiting;
        for(int i=nb*limit;i<(int)slot.size();i++) if(slot[i]>=0) waiting.push_back(slot[i]);
        vector<pair<int,int>> offers;
        for(int b=0;b<nb;b++) {
            estimate=base;
            for(int z=0;z<nz;z++) {
                auto &walks=hall[b*nz+z];
                for(auto &w:walks) if(w.t.size()>2) {
                    auto &t=w.t;
                    for(int i:in_zone[z]) if(w.load+stock[i].vol<=cap) {
                        int &v=taken[i]?owned[i]:estimate[stock[i].art];
                        int left=dist(depot,i);
                        for(int k=1;k<(int)t.size();k++) {
                            int right=dist(t[k],i);
                            v=min(v,left+right-dist(t[k-1],t[k]));
                            left=right;
                        }
                    }
                }
            }
            offers.clear();
            for(int j=0;j<nb*limit;j++) if(slot[j]>=0) {
                int o=slot[j];
                int val=0;
                for(int k=0;k<size(o);k++) {
                    int i=bound[o][k];
                    val+=min(owned[i],estimate[stock[i].art]);
                    owned[i]=2*dist(i,depot);
                }
                if(j/limit!=b) offers.emplace_back(val-20*size(o)+6,o);
            }
            for(int o:waiting) {
                auto &req=orders[o];
                int val=0;
                for(int j=0;j<req.n;j++) val+=estimate[req.a[j]];
                offers.emplace_back(val-20*req.n,o);
            }
            int keep=min(256,(int)offers.size());
            partial_sort(offers.begin(),offers.begin()+keep,offers.end());
            cheap[b].clear();
            for(int j=0;j<keep;j++) cheap[b].push_back(offers[j].second);
        }
    }
    // When an attractive order is already in a different batch, it can
    // bring in a replacement from the waiting pool for the slot it vacates.
    int offer(int b) {
        auto &pool=cheap[b];
        return where[pool[draw(1+draw(pool.size()))]];
    }
    bool trial(double temp,double price) {
        int end=nb*limit;
        int i=draw(end), j=where[bucket[draw(bucket.size())]],h=-1;
        int mode=draw(100);
        if(mode<7) j=i;
        else if(mode<14) j=draw(end);
        else if(mode<96) {
            j=offer(i/limit);
            if(i!=j && j<end && draw(10)>1) {
                for(int k=0;k<4;k++) {
                    int test=offer(j/limit);
                    if(test>=end) {h=test;break;}
                }
            }
        }
        if(i!=j && j<end && i/limit==j/limit) return false;
        if(j>=end && slot[i]<0 && slot[j]<0) return false;
        int x=slot[i],y=slot[j],r=h<0?x:slot[h];
        int diff=j>=end?size(y)-size(x):size(r)-size(x);
        int excess=count-goal;
        auto penalty=[&](int e){return -price*e+0.18*e*e;};
        int cutoff=floor(-temp*log(uniform())+penalty(excess)-penalty(excess+diff));
        change=0;undo.clear();
        remove_order(i/limit,x);
        if(j<end && i!=j) remove_order(j/limit,y);
        if(change<=cutoff && place(i/limit,y,cutoff) &&
           (i==j || j>=end || place(j/limit,r,cutoff))) {
            walking+=change; count+=diff;
            if(x>=0) where[x]=h<0?j:h;
            if(y>=0) where[y]=i;
            if(h>=0) {slot[h]=x; where[r]=j;}
            slot[i]=y; slot[j]=r;
            int nr=0,ny=0;
            for(auto &e:undo) if(e.added) {
                if(e.zone/nz==i/limit) bound[y][ny++]=e.item;
                else bound[r][nr++]=e.item;
            }
            return true;
        }
        for(auto it=undo.rbegin();it!=undo.rend();it++)
            edit(it->zone,it->walk,it->pos,it->item,!it->added);
        return false;
    }
    void shorten() {
        for(auto &ws:hall) for(auto& w:ws) if(w.t.size()>4) {
            auto &t=w.t;
            for(int a=1;a+2<(int)t.size();a++) for(int b=a+1;b+1<(int)t.size();b++) {
                int d=dist(t[a-1],t[b])+dist(t[a],t[b+1])-dist(t[a-1],t[a])-dist(t[b],t[b+1]);
                if(d<0) {reverse(t.begin()+a,t.begin()+b+1);walking+=d;}
            }
        }
    }
    void run(Plan &best, int steps, double initial) {
        int low=walking;
        double price=26;
        for(int epoch=0;epoch<100;epoch++) {
            if(epoch%5==0) {shorten();rank_offers();}
            double temp=initial*pow(.28/initial,epoch/99.);
            for(int t=0;t<steps/100;t++) {
                trial(temp,price);
                if(t%100==0) price=clamp(price-0.001*(count-goal),5.,55.);
                if(count>=goal && walking<low && (t%2000==0)) {
                    best=dump(); low=walking;
                }
            }
            if(epoch%10==9) cerr<<elapsed()<<"s pass "<<epoch+1<<" T="<<temp<<" price="<<price<<" items="<<count<<" walk="<<walking<<" best="<<low<<"\n";
        }
        if(count>=goal && walking<low) best=dump();
    }
};
