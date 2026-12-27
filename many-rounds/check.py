"""Independent MULTI audit. Python standard library, uses no replay or policy code."""
import argparse
import json
import sys
from collections import Counter
from itertools import accumulate
from bisect import bisect_right

def require(ok, msg):
    if not ok:
        raise ValueError(msg)

def trip(y,x,r,a):
    # Enumerate the allowed cross aisles. On departure from row zero
    # verify.py also offers the 98 - through_middle shortcut to negative rows.
    if x == a:
        return abs(y-r)
    dx = abs(x-a)
    if y == 0:
        return dx + min(abs(r),98-abs(r))
    return dx + min(abs(y-h)+abs(r-h) for h in (-50,0,49))

def audit(instance, routefile, rounds=101):
    require(sys.byteorder=='little','requires little endian')
    with open(instance,'rb') as f:
        w=memoryview(f.read()).cast('i')
    a,m,n,z,limit,goal,initial,first=w[:8]
    volumes=w[8:8+a]
    off=list(accumulate(w[8+a:8+a+n],initial=0))
    items=w[8+a+n:]
    require(len(items)==(m+initial)*5 and off[-1]==m,'bad instance')
    stop=off[first]
    extra_end=m+initial-stop
    done=bytearray(n)
    used=bytearray(m+initial)
    born=[]
    outstanding=[]
    history=[]
    for t,line in enumerate(routefile):
        require(t<rounds,'extra rounds')
        try:
            plan=json.loads(line)
            require(type(plan)==list,'round format')
            released=bisect_right(off,stop)-1
            new=released-len(born)
            outstanding.append(new)
            born.extend([t]*new)
            spent=picked=orders=0
            fulfilled=Counter()
            for batch in plan:
                require(type(batch)==list and len(batch)==2,'batch format')
                selected,routes=batch
                require(type(selected)==list and type(routes)==list,'array format')
                require(len(selected)<=limit,'batch too big')
                need=Counter()
                for o in selected:
                    require(type(o)==int and 0<=o<released,'unreleased order')
                    require(not done[o],'order reused')
                    done[o]=1
                    outstanding[born[o]]-=1
                    fulfilled[t-born[o]]+=1
                    orders+=1
                    for j in range(off[o],off[o+1]):
                        need[items[5*j+1]]+=1
                for tour in routes:
                    require(type(tour)==list,'tour format')
                    load=y=x=0
                    zone=None
                    for i in tour:
                        require(type(i)==int and (0<=i<stop or m<=i<extra_end),'unreleased unit')
                        require(not used[i],'stock reused')
                        used[i]=1
                        sku,row,aisle,q=items[5*i+1:5*i+5]
                        require(0<=sku<a and 0<=q<z,'invalid stock')
                        if zone is None: zone=q
                        require(zone==q,'mixed zones')
                        load+=volumes[sku]
                        need[sku]-=1
                        spent+=trip(y,x,row,aisle)
                        y,x=row,aisle
                        picked+=1
                    require(load<=1000,'overloaded')
                    spent+=abs(y)+abs(x)
                require(not any(need.values()),'wrong SKU counts')
            require(picked>=goal,'below minimum')
            ages=outstanding[::-1]
            while ages and not ages[-1]: ages.pop()
            served=[fulfilled[k] for k in range(1+max(fulfilled))]
            history.append(dict(round=t,chain_end=stop,released=released,arrivals=new,
                                batches=len(plan),distance=spent,items=picked,orders=orders,
                                open=sum(ages),oldest=len(ages)-1,waiting=ages,served=served))
            if t+1<rounds:
                stop+=picked
                require(stop<=m,'chain exhausted')
        except (TypeError,ValueError,IndexError) as e:
            raise ValueError(f'round {t}: {e}') from e
    require(len(history)==rounds,'wrong round count')
    return history

if __name__=='__main__':
    arg=argparse.ArgumentParser()
    arg.add_argument('instance')
    arg.add_argument('solution')
    opts=arg.parse_args()
    with open(opts.solution,'rb') as solution:
        print(json.dumps(audit(opts.instance,solution),separators=(',',':')))
