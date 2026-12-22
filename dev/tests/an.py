import numpy as np,sys,glob,wave
from scipy.signal import welch,sosfilt,butter,bilinear
B=[(30,60),(60,120),(120,250),(250,500),(500,1000),(1000,2000),(2000,4000),(4000,8000),(8000,15000)]
def load(f):
    w=wave.open(f);n=w.getsampwidth();b=np.frombuffer(w.readframes(w.getnframes()),np.uint8)
    if n==2:return b.view('<i2').reshape(-1,2)/32768
    b=b.reshape(-1,3);return ((b[:,0].astype(int)|b[:,1].astype(int)<<8|b[:,2].astype(np.int8).astype(int)<<16)/8388608).reshape(-1,2)
def an(x):
    m,s=(x[:,0]+x[:,1])/2,(x[:,0]-x[:,1])/2;f,p=welch(m,48000,nperseg=8192);_,q=welch(s,48000,nperseg=8192)
    e=np.array([p[(f>=a)&(f<b)].sum() for a,b in B]);es=np.array([q[(f>=a)&(f<b)].sum() for a,b in B]);tot=(e+es)
    st=10*np.log10(np.array([np.mean(x[i:i+144000]**2)*2 for i in range(0,len(x)-144000,48000)])+1e-12)
    return np.r_[10*np.log10(tot/tot.sum()),10*np.log10(es.sum()/e.sum()),10*np.log10(es[4:7].sum()/e[4:7].sum()),20*np.log10(abs(x).max())-10*np.log10(np.mean(x**2)*2),np.median(st),np.ptp(st)]
if __name__=='__main__':
    H=['30','60','120','250','500','1k','2k','4k','8k','S/M','S/Mmid','crest','rms','range'];print('   ',' '.join(f'{h:>6}' for h in H))
    for g in sys.argv[1:]:
        A=np.array([an(load(f)) for f in sorted(glob.glob(g))]);print(g.split('/')[-1][:8],len(A));print('med',' '.join(f'{v:6.1f}' for v in np.median(A,0)));print('iqr',' '.join(f'{v:6.1f}' for v in np.subtract(*np.percentile(A,[75,25],axis=0))))
