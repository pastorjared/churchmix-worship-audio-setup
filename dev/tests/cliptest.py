import subprocess,os,time,json,shutil,urllib.request,wave,csv,glob
import numpy as np
W='.';H='/tmp/hc';shutil.rmtree(H,ignore_errors=True);os.makedirs(H)
def post(p,b=''): return urllib.request.urlopen(urllib.request.Request('http://127.0.0.1:8032'+p,b.encode(),{'X-ChurchMix':'1'})).read().decode()
st=lambda:json.load(urllib.request.urlopen('http://127.0.0.1:8032/state'))
a=subprocess.Popen(['/tmp/churchmix'],env={**os.environ,'HOME':H,'CHURCHMIX_FAKE':W+'/fake.f32'})
for _ in range(20):
    time.sleep(.5)
    try: st();break
    except Exception: pass
print('before record:',post('/clip'));post('/cmd','in 0 NULL Capture Device');post('/cmd','out 0 NULL Playback Device');post('/start');time.sleep(3);print('rec',repr(post('/rec')))
time.sleep(5);post('/cmd','fader 5 -20');time.sleep(5);post('/cmd','fader 5 -3');time.sleep(3);print(post('/clip'));time.sleep(2);print(st()['clip'],'still recording',st()['rec'],'drops',st()['drops'],'fail',st()['recFail'])
time.sleep(82);print(post('/clip'));time.sleep(3);print(st()['clip']);post('/rec');time.sleep(1);print('after stop:',post('/clip'));time.sleep(2);print(st()['clip'])
R=H+'/Music/ChurchMix Recordings/';full=[d for d in os.listdir(R) if d[0]=='2'][0];C=sorted(glob.glob(R+'Send to Claude/*'))
print('full folder has',[f for f in sorted(os.listdir(R+full)) if not f.endswith('.wav')])
def rd(f):
    w=wave.open(f);b=np.frombuffer(w.readframes(10**9),np.uint8);k=w.getsampwidth();return (b.reshape(-1,k)[:,-2].astype(int)|b.reshape(-1,k)[:,-1].astype(np.int8).astype(int)<<8),w.getframerate()
for c in C:
    fs=os.listdir(c);big=max(os.path.getsize(c+'/'+f) for f in fs)/1e6;about=open(c+'/about.txt').read();st0=float(about.split()[1]);bad=0;n=0
    for f in fs:
        if not f.endswith('.wav') or f.startswith('Mix'):continue
        x,sr=rd(c+'/'+f);y,_=rd(R+full+'/'+f);o=round(st0*sr);n+=1;bad+=not np.array_equal(x,y[o:o+len(x)])
    m=list(csv.reader(open(c+'/moves.csv')));i=m[0].index('fader6');print(os.path.basename(c),len(fs),'files, biggest %.1f MB'%big,'start',st0,'secs',len(x)/sr,'channels',n,'wrong',bad,'moves rows',len(m)-1,'fader6 values',sorted({r[i] for r in m[1:]})[:6],'cols ok',{len(r) for r in m})
post('/quit');a.wait(5)
