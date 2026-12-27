"""Online environment. Only visible records cross the pipe to the single-threaded policy."""
import os
for var in 'OMP_NUM_THREADS MKL_NUM_THREADS OPENBLAS_NUM_THREADS VECLIB_MAXIMUM_THREADS'.split():
    os.environ[var] = '1'
import sys, time, struct, subprocess, json
import numpy as np

def run(instance,out,log,args,rounds=101):
    raw=np.memmap(instance,dtype='<i4',mode='r')
    a,n,m,z,b,g,s,k=map(int,raw[:8])
    sizes=raw[8+a:8+a+m]
    offsets=np.concatenate(([0],sizes.cumsum()))
    records=raw[8+a+m:].reshape(-1,5)
    assert len(records)==n+s and offsets[-1]==n
    end=int(offsets[k])
    extras=s-end
    prev=old=0
    with subprocess.Popen(args,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=log) as p:
        send=p.stdin.write
        send(struct.pack('<4i',a,z,b,g))
        send(raw[8:8+a].tobytes())
        for t in range(rounds):
            assert end<=n
            visible=int(np.searchsorted(offsets,end,side='right'))-1
            send(struct.pack('<3i',end-prev,extras if t==0 else 0,visible-old))
            # Supply the index in the binary, never the original pre-shuffle ID.
            for l,r in [(prev,end)]+([(n,n+extras)] if t==0 else []):
                block=records[l:r].copy()
                block[:,0]=np.arange(l,r,dtype='<i4')
                send(block.tobytes())
            send(sizes[old:visible].tobytes())
            send(records[offsets[old]:offsets[visible],1].tobytes())
            p.stdin.flush()
            line=p.stdout.readline()
            if not line: raise RuntimeError(f'no response at {t}')
            count=sum(len(route) for _,routes in json.loads(line) for route in routes)
            if count<g: raise ValueError('short round')
            out.write(line)
            prev,old=end,visible
            end+=count
        p.stdin.close()
        if p.wait(): raise RuntimeError(p.returncode)
if __name__=='__main__':
    run(sys.argv[1],sys.stdout.buffer,sys.stderr,sys.argv[3:],int(sys.argv[2]))
