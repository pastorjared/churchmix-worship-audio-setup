import wave,numpy as np,sys,os,shutil
G={'Kick':10,'Snare':6,'Rack Tom':10,'Floor Tom':4};W='/tmp/claude-0/s/489986055379/scratchpad/'
for n in ('kk0','band','join','pfull','ppiano'):
    S=W+'real/'+n+'/';D=W+'live/'+n;os.makedirs(D,exist_ok=True)
    for f in os.listdir(S):
        k=f[3:-4]
        if k in G and f.endswith('.wav'):
            w=wave.open(S+f);p=w.getparams();b=np.frombuffer(w.readframes(p.nframes),np.uint8).reshape(-1,p.sampwidth);x=np.zeros(len(b),np.int32)
            for i in range(p.sampwidth):x|=b[:,i].astype(np.int32)<<(8*(4-p.sampwidth+i))
            x=np.clip(x*10**(G[k]/20),-2147480000,2147480000).astype(np.int32);o=np.stack([(x>>(8*(4-p.sampwidth+i)))&255 for i in range(p.sampwidth)],1).astype(np.uint8);q=wave.open(D+'/'+f,'wb');q.setparams(p);q.writeframes(o.tobytes());q.close()
        else: shutil.copy(S+f,D)
