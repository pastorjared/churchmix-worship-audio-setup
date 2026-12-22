# loop the full-band section for 100 s; change one preamp at t=40 and compare its level in the mix with an unchanged run
import numpy as np,wave,subprocess,sys,csv,os,shutil
from concurrent.futures import ThreadPoolExecutor
W,exe,tag=sys.argv[1:4];sr=48000;names=sorted(f for f in os.listdir(W+'/sim') if f.endswith('.wav'));T=100
def rd(n):
    w=wave.open(f'{W}/sim/{n}');w.setpos(sr*8);return np.tile(np.frombuffer(w.readframes(sr*25),'<i2')/32768,4)
X={n:rd(n) for n in names[:13]}
STG=sum(X[names[k]] for k in(0,1,3,5));STG=STG/np.sqrt(np.mean(STG**2))*10**(-50/20)
def run(job):
    ch,g,at=job;d=f'{W}/g{tag}_{ch}_{g}_{at}';os.makedirs(d,exist_ok=True)
    for i,n in enumerate(X):
        x=X[n]*1.0
        if g is None or g=='stop':
            if i+1==ch:
                k=int(at*sr);x[k:]=(X[names[10]][k:]*10**(-14/20) if ch==12 else 0)+(x[k:]*0+STG[k:]*(1 if ch>10 else 10**(-25/20)))
        elif i+1==ch: x[int(at*sr):]*=10**(g/20)
        w=wave.open(f'{d}/{n}','wb');w.setparams((1,2,sr,0,'NONE',''));w.writeframes((np.clip(x,-1,1)*32767).astype('<i2').tobytes());w.close()
    shutil.copy(W+'/sim/channels.txt',d);subprocess.run([exe,'--render',d,d+'.wav'],stdout=subprocess.DEVNULL)
    a=np.array(list(csv.reader(open(d+'.wav.csv')))[1:],float);shutil.rmtree(d);os.remove(d+'.wav');return a
jobs=[(0,0,40)]+[(c,g,40) for c in(9,11,14-1) for g in(10,-10,-20)]+[(9,10,0),(9,-10,0),(11,-10,0)]
jobs+=[(12,'stop',40),(9,'stop',40),(11,'stop',40)]
with ThreadPoolExecutor(3) as p: R=list(p.map(run,jobs))
def lv(a,ch,t0,t1): m=(a[:,0]>=t0)&(a[:,0]<t1);return 10*np.log10(np.mean(10**(a[m,5+3*(ch-1)]/10))+1e-12)
N={9:'piano',11:'lead',13:'BGV2'}
for (c,g,at),a in zip(jobs[1:],R[1:]):
    if g=='stop': print(f'ch {c} player really stops: level vs before',[round(float(lv(a,c,40+s,43+s)-lv(R[0],c,40+s,43+s)),1) for s in(2,5,10,20,40)]);continue
    pts=[(at+s,at+s+3) for s in((1,4,8,15,25,45) if at else(3,8,15,30))];print(f'{N[c]:6} {g:+} dB at {at}s: error after',' '.join(f'{p[0]-at}s {lv(a,c,*p)-lv(R[0],c,*p):+.1f}' for p in pts))
