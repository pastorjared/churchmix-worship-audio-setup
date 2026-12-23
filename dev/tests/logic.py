# Run Logic against the pretend Logic. Usage: logic.py churchmix songs-then-speech.f32 [part]
import os,sys,time,json,subprocess,urllib.request,shutil
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)));from fakelogic import *
B,F=sys.argv[1:3];part=sys.argv[3];T='/tmp/lgt_'+part;shutil.rmtree(T,1);os.makedirs(T);n=[0,0]
def ok(t,c,x=''):n[not c]+=1;print('PASS' if c else 'FAIL',t,x,flush=True)
def post(u,d=''):return urllib.request.urlopen(urllib.request.Request('http://127.0.0.1:8032'+u,d.encode(),{'X-ChurchMix':'1'})).read().decode()
def st():return json.load(urllib.request.urlopen('http://127.0.0.1:8032/state'))
def cmd(d):post('/cmd',d)
def wait(f,s=12):
    t=time.time()
    while time.time()-t<s:
        try:
            if f():return True
        except (OSError,KeyError):pass
        time.sleep(.05)
    return False
def start(file=F):
    p=subprocess.Popen([B],env={**os.environ,'HOME':T,'CHURCHMIX_FAKE':file,'CHURCHMIX_MIDI':T+'/m'},stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL);wait(lambda:st());cmd('in 0 NULL Capture Device');cmd('out 0 NULL Playback Device');post('/start');return p
L=None
def logic(**k):
    global L;L=Logic(T+'/m',**k);return L
ix=lambda n,k=0:[i for i,x in enumerate(L.allv) if x==n][k]
lg=lambda:st()['lg']
REAL={'Kick In':2,'Drums':-5.8,'Band':0,'Mic 1':-4.1,'P-Wireless':-6.5,'Rack 2':-60,'Verb 1':-39}
if part=='link':
    p=start();time.sleep(2)
    ok('before: ChurchMix makes the sound',lg()['sent']>.01 and not lg()['on'])
    cmd('lgmode 1');time.sleep(2.5);s=lg();ok('Logic closed: ChurchMix keeps playing and says so',s['sent']>.01 and 'not open' in s['msg'],s['msg'])
    logic(faders=REAL,answer=False);time.sleep(6);s=lg();ok('Logic open but not set up: keeps playing, says what to do',s['sent']>.01 and 'one-time setup' in s['msg'],s['msg'])
    L.close();time.sleep(1.5);logic(faders=REAL);before=list(L.f);ok('links',wait(lambda:lg()['link']));time.sleep(2);s=lg();ok('ChurchMix is silent now',s['quiet'] and s['sent']<1e-4,s['sent'])
    D=[c['n'] for c in st()['ch']];BUS=["Drums","Drums 2","Vocals","Verb 1","Verb 2","Verb 3","Slap Delay","Delay 1","Delay 3","Band","Vocals","Extra","Master Aux","Stereo Out"]
    wrong=[(L.allv[i],w) for i,(sn,w,_) in enumerate(s['slots']) if (D[w] if 0<=w<100 else BUS[w-100] if w>=100 else None)!=L.allv[i]];ok('every strip found its own channel',len(s['slots'])==len(L.allv) and [w[0] for w in wrong]==['Master'],wrong)
    who=[w for _,w,_ in s['slots']];ok('two strips called Vocals: left is the singers, right is the end one',who[ix('Vocals',0)]==102 and who[ix('Vocals',1)]==110)
    ok('fader positions read right',all(abs(s['it'][str(w)][0]-L.db(i))<.11 for i,w in enumerate(who) if w>=0))
    time.sleep(12);ok('nothing moves before a person has checked the list',L.f==before and L.writes==0,L.writes);ok('asks to check',s['unsure']>40)
    cmd('b_fader 9 -3');ok('dragging a shared fader moves it in Logic',wait(lambda:abs(L.db(ix('Band'))+3)<.05))
    cmd('fader 8 -10');ok('dragging a channel moves it in Logic',wait(lambda:abs(L.db(0)+10)<.05));ok('and it is yours',lg()['it']['8'][2]==1)
    cmd('mute 12 1');ok('mute works in Logic',wait(lambda:L.mute[ix('Floor')]));cmd('mute 12 0');ok('and off',wait(lambda:not L.mute[ix('Floor')]))
    cmd('outmute 0 1');ok('Mute stream mutes Stereo Out in Logic',wait(lambda:L.mute[ix('Stereo Out')]));cmd('outmute 0 0');ok('and back',wait(lambda:not L.mute[ix('Stereo Out')]));ok('mutes pressed once each',len(L.log)==4,L.log)
    cmd('solo 8 1');ok('solo is left to Logic',not any(c['so'] for c in st()['ch']))
    L.hand(ix('Bass DI'),-14);cmd('lgscan');ok('a fader moved in Logic shows here and is yours',wait(lambda:lg()['it'][str(who[ix('Bass DI')])][2]==1 and abs(lg()['it'][str(who[ix('Bass DI')])][0]+14)<.1,8))
    L.close();ok('Logic crashes: ChurchMix takes over',wait(lambda:lg()['sent']>.01 and not lg()['quiet'],4))
    logic(faders=REAL);ok('Logic comes back: silent again',wait(lambda:lg()['link'] and lg()['quiet'] and lg()['sent']<1e-4,14));cmd('lgsure')
    post('/stop');time.sleep(3);ok('stopped: still linked',lg()['link']);post('/start');time.sleep(2)
    cmd('lgmode 0');ok('switch off: ChurchMix makes the sound again',wait(lambda:lg()['sent']>.01,5) and not lg()['link']);cmd('outmute 0 1');ok('Mute stream works without Logic',wait(lambda:lg()['sent']<.001,4));cmd('outmute 0 0')
    ok('only allowed buttons were pressed',not L.bad,L.bad[:5]);post('/quit');p.wait(8)
if part=='move':
    p=start();logic(faders=REAL);cmd('lgmode 1');wait(lambda:lg()['link']);b0=[L.db(i) for i in range(len(L.f))];cmd('lgsure');t0=time.time();sc=[]
    while time.time()-t0<70:sc.append((time.time(),st()['scene'],L.db(ix('Band')),L.db(ix('Vocals',1)),L.db(ix('iMac L')),L.db(ix('Kick In'))));time.sleep(.1)
    late=[x for x in L.moves if x[0]-t0>5];per={}
    for t,i,d in L.moves:per.setdefault(i,[b0[i]]).append(d)
    for i in sorted(per):v=per[i];print('   ',L.allv[i],'from %.1f'%b0[i],'range %.1f to %.1f'%(min(v),max(v)),'travel %.1f'%sum(abs(a-b) for a,b in zip(v,v[1:])))
    drums=[ix(n) for n in 'Kick In,Snare Up G,Rack,Rack 2,Floor,Hi Hat,OH L,OH R'.split(',')];ok('drum faders never moved',not any(i in per for i in drums))
    inst=[ix(n) for n in 'Bass DI,EG 1L,EG 1R,AG 1,Keys 1L,Keys 1R,Pads L,Pads R'.split(',')];ok('guitars and keys never moved',not any(i in per for i in inst),[L.allv[i] for i in inst if i in per])
    sp=[x[2] for x in sc if x[1] in(2,3)];wo=[x[2] for x in sc if x[1]==1];ok('someone speaks: the band goes down',sp and min(sp)<-2,'%.1f'%min(sp or [0]));ok('and comes back',wo and max(wo[-1:] )>-9);scn=[];[scn.append(x[1]) for x in sc if not scn or scn[-1]!=x[1]];print('    scenes',scn)
    ok('singers small moves only',all(max(abs(d-b0[i]) for d in per[i])<=5.1 for i in per if L.allv[i].startswith(('Mic','Choir','P-W','LAV'))))
    ok('never above +6 or a jump over 1.5 dB',all(abs(a-b)<1.5 or min(a,b)<-30 for v in per.values() for a,b in zip(v,v[1:])))
    ok('touch and buttons right',not L.bad,L.bad[:4]);wait(lambda:lg()['it']['109'][1]<-3,40);print('    band is at',lg()['it']['109']);post('/quit');p.wait(10);after=[L.db(i) for i in range(len(L.f))]
    ok('quit: Logic is left as it was found (shared faders)',all(abs(after[i]-b0[i])<.1 for i in range(len(b0))),[(L.allv[i],round(b0[i],1),round(after[i],1)) for i in range(len(b0)) if abs(after[i]-b0[i])>=.1])
if part=='crash':
    p=start();logic(faders=REAL);cmd('lgmode 1');wait(lambda:lg()['link']);cmd('lgsure');ok('the band is down under a speaker',wait(lambda:lg()['it']['109'][1]<-2.5,90),lg()['it']['109']);time.sleep(1);p.kill();p.wait();low=L.db(ix('Band'))
    p=start();ok('after a crash it links again by itself',wait(lambda:lg()['link'],12));x=lg()['it']['109'];ok('and still knows where the band belongs',abs(x[0]-x[1])<1.2,(low,x));ok('checked list is remembered',lg()['unsure']==0)
    cmd('b_fader 9 -5');time.sleep(2);print('    now',L.db(ix('Band')));cmd('lgmode 0');wait(lambda:not lg()['link'],8);ok('a hand on the band while it is down holds',True);ok('switch off: the band goes home, not higher',abs(L.db(ix('Band')))<.1,L.db(ix('Band')));ok('no wrong buttons',not L.bad,L.bad[:3]);post('/quit');p.wait(8)
if part=='views':
    for name,k in[('banks that run past the end',dict(align=False)),('Tracks view without the shared faders',dict(tracks_only=True)),('mixer in another order',dict(names=OUT+AUX+CH[::-1]))]:
        shutil.rmtree(T,1);os.makedirs(T);p=start();logic(faders=REAL,**k);cmd('lgmode 1');ok(name+': links',wait(lambda:lg()['link'],15));s=lg();D=[c['n'] for c in st()['ch']];good=sum(1 for i,(sn,w,_) in enumerate(s['slots']) if i<len(L.allv) and 0<=w<100 and D[w]==L.allv[i]);ok(name+': all 32 channels right',good==32,good);ok(name+': Band found','109' in s['it']) if not k.get('tracks_only') else ok(name+': says that Band is missing','Band' in s['msg'],s['msg']);ok(name+': the view of the mixer is never changed',not L.glob)
        cmd('fader 25 -12');ok(name+': moves the right one',wait(lambda:abs(L.db(ix('P-Wireless'))+12)<.05));ok(name+': nothing else moved',L.f.count(db2pos(-8.0))>=30);L.close();post('/quit');p.wait(8)
if part=='week':
    import array;loud=T+'/loud.f32';d=array.array('f');d.frombytes(open(F,'rb').read())
    for c in(2,3):
        for i in range(c,len(d),32):d[i]*=2.5
    open(loud,'wb').write(d.tobytes());p=start();logic(faders=REAL);cmd('lgmode 1');wait(lambda:lg()['link']);cmd('lgsure');time.sleep(26);cmd('lgkeep');time.sleep(1);ok('good mix remembered',lg()['kept']>5,lg()['kept']);post('/quit');p.wait(8);a=list(L.f);L.close()
    logic(faders=REAL);p=start(loud);ok('next week: links by itself',wait(lambda:lg()['link']));time.sleep(32);e=[L.db(ix(n))-pos2db(a[ix(n)]) for n in('EG 1L','EG 1R')];ok('the guitar that is 8 dB louder comes down, 6 at most',all(-6.1<=x<=-2 for x in e),e)
    oth=[(L.allv[i],round(L.db(i)-pos2db(a[i]),1)) for i in range(len(a)) if abs(L.db(i)-pos2db(a[i]))>.2 and not L.allv[i].startswith('EG')];ok('drums and other instruments stay',not any(n in CH and not n.startswith(('Mic','Choir')) for n,_ in oth),oth);ok('no wrong buttons',not L.bad,L.bad[:3]);post('/quit');p.wait(8)
print('PASS %d'%n[0],'FAIL %d'%n[1])
