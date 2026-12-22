import numpy as np,wave,subprocess,sys,csv,os
W=sys.argv[1];exe=sys.argv[2];tag=sys.argv[3];sys.path.insert(0,W);from an import load;from scipy.signal import iirnotch,filtfilt
def rd(f,a,n):
    w=wave.open(f);w.setpos(48000*a);return np.frombuffer(w.readframes(48000*n),'<i2')/32768
def render(name,x,role=6):
    d=f'{W}/{tag}{name}';os.makedirs(d,exist_ok=True);w=wave.open(d+'/01 v.wav','wb');w.setparams((1,2,48000,0,'NONE',''));w.writeframes((np.clip(x,-1,1)*32767).astype('<i2').tobytes());w.close();open(d+'/channels.txt','w').write(f'role 0 {role}\n');subprocess.run([exe,'--render',d,d+'.wav'],stdout=subprocess.DEVNULL)
    r=np.array(list(csv.reader(open(d+'.wav.csv')))[1:],float);return load(d+'.wav')[:,0],r[:,7].max()
v=np.tile(rd(W+'/sim/15 Baptism.wav',121,6),4);t=np.arange(len(v))/48000
tone=lambda x,f,s:20*np.log10(2*abs(np.mean(x[s*48000:s*48000+48000]*np.exp(-2j*np.pi*f*np.arange(48000)/48000)))+1e-9)
A,n=render('A',v);print('clean voice, notches used:',n)
for f in(641,1200,2513,4100):
    B,n=render('B',v+(t>4)*10**(-35/20)*np.sin(2*np.pi*f*t));bq=lambda x:filtfilt(*iirnotch(f,3,48000),x);a,b=bq(A),bq(B);c=[10*np.log10(np.mean(b[s*48000:(s+1)*48000]**2)/np.mean(a[s*48000:(s+1)*48000]**2)) for s in(8,14,20)];print(f'ring {f}: before {tone(B,f,4):.0f} after 2s {tone(B,f,6):.0f} 6s {tone(B,f,10):.0f} 16s {tone(B,f,20):.0f} | voice change',np.round(c,1),'notches',n)
import glob
from scipy.signal import iirnotch
for g in sorted(glob.glob(W+'/es_*.wav')):
    w=wave.open(g);x=np.frombuffer(w.readframes(w.getnframes()),'<i2')/32768;x=x/np.sqrt(np.mean(x**2))*10**(-28/20);x=x+np.random.default_rng(0).normal(size=len(x))*10**(-70/20);nm=g.split('es_')[1][:-4];t=np.arange(len(x))/48000
    A,n=render('E',x);out=[f'{nm} {len(x)//48000}s clean notches {n:.0f}']
    for f in(410,820,1650,3100):
        B,n=render('F',x+(t>4)*10**(-34/20)*np.sin(2*np.pi*f*t));out.append(f'{f}Hz: {tone(B,f,4):.0f}>{tone(B,f,7):.0f}>{tone(B,f,16):.0f} n{n:.0f}')
    print(' | '.join(out))
pad=rd(W+'/sim/10 Pads.wav',67,25);pn=rd(W+'/sim/09 Piano.wav',67,25);q=x[:len(pad)]
print('speech + pad and piano bleed, notches:',render('Q',q+(pad*.12+pn*.03)[:len(q)],4)[1]);print('stand-in pastor clean:',render('P',rd(W+'/sim/14 Pastor.wav',43,50),4)[1])
