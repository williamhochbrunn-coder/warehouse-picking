    // Reprice stock eight units at a time, grouped by zone. This is a proposal
    // index only. The trial uses actual remaining volumes, units and directed edges.
    using V=short __attribute__((ext_vector_type(8)));
    struct Block {
        V x{},y{},volume{},home{},direct{},score{};
        int dest[8]{};
    };
    struct Section {vector<Block> blocks; vector<int> units; int size=0;};
    vector<Section> sections;
    void index_stock(){
        sections.resize(zones);
        for(int i=1;i<(int)stock.size();i++){
            auto &u=stock[i];auto &s=sections[u.z];
            int j=(s.size++)%8;
            if(!j)s.blocks.emplace_back();
            auto &block=s.blocks.back();
            block.x[j]=u.p.x;block.y[j]=u.p.y;block.volume[j]=u.v;
            block.home[j]=dist(u.p,{});
            block.direct[j]=dist({},u.p)+block.home[j];s.units.push_back(i);
        }
    }
    static V smaller(V a,V b){return __builtin_elementwise_min(a,b);}
    static V absolute(V x){return __builtin_elementwise_abs(x);}
    static V from(const Block &g,Pos p){
        V d=absolute(g.y)+(short)abs(p.y);
        V via=(g.y*p.y<0)?d:smaller(d,(short)(p.y<0?100:98)-d);
        return g.x==p.x?absolute(g.y-(short)p.y):absolute(g.x-(short)p.x)+via;
    }
    void make_prices(int b,vector<short>& est){
        fill(est.begin(),est.end(),500);
        for(int z=0;z<zones;z++){
            auto &s=sections[z];
            auto &ws=hall[b*zones+z];
            for(auto &g:s.blocks)g.score=g.direct;
            for(auto &w:ws)if(w.path.size()>2 && w.load<1000){
                auto &t=w.path;
                for(auto &g:s.blocks){
                    V left=g.direct-g.home;
                    V low=g.score;
                    for(int j=1;j+1<(int)t.size();j++){
                        V right=from(g,t[j].p);
                        low=smaller(low,left+right-(short)t[j-1].d);
                        left=right;
                    }
                    low=smaller(low,left+g.home-(short)t[t.size()-2].d);
                    g.score=g.volume>(short)(1000-w.load)?g.score:low;
                }
            }
            for(auto &g:s.blocks)for(int j=0;j<8;j++){
                auto &v=est[g.dest[j]];
                v=min(v,(short)g.score[j]);
            }
        }
    }
    void rank_offers(double price){
        if(sections.empty())index_stock();
        cheap.resize(nb);
        vector<pair<int,int>> offers;
        // Pre-map each copy to one minimum per free article, or one
        // separate price for its current owner. No random stock lookups
        // inside the batch loop. Extra lanes write to an unused sentinel.
        int m=copies.size();
        vector<int> dest(item_article);
        for(auto &s:sections)for(int j=0;j<s.size;j++){
            int i=s.units[j];
            if(stock[i].used)dest[i]=m++;
            s.blocks[j/8].dest[j%8]=dest[i];
        }
        for(auto &s:sections)for(int j=s.size;j%8;j++)s.blocks[j/8].dest[j%8]=m;
        vector<short> est(m+1);
        struct Offer {int n,offset,o;int key[6];};
        vector<Offer> ladder;
        for(int o=0;o<(int)req.size();o++){
            auto &q=req[o];
            auto &f=ladder.emplace_back();
            f.o=o; f.n=q.n;
            f.offset=(q.loc<end?8:0);
            for(int l=0;l<q.n;l++)f.key[l]=q.loc<end?dest[q.bound[l]]:q.a[l];
        }
        for(int b=0;b<nb;b++){
            make_prices(b,est);
            offers.clear();
            for(auto &f:ladder){
                int o=f.o;auto &q=req[o];
                if(q.loc/limit==b)continue;
                int val=0;
                for(int k=0;k<f.n;k++)val+=est[f.key[k]];
                offers.emplace_back(int(val-q.reward-q.n*price)+f.offset,o);
            }
            int keep=min(256,(int)offers.size());
            partial_sort(offers.begin(),offers.begin()+keep,offers.end());
            cheap[b].clear();
            for(int k=0;k<keep;k++)cheap[b].push_back(offers[k].second);
        }
    }
