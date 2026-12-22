# the user's board: mixed local + stage box sources, sent to USB through user routing in a different order
import socket,struct,subprocess,time,urllib.request,json,os,shutil
W='.';H='/tmp/hb11';shutil.rmtree(H,ignore_errors=True);os.makedirs(H)
emu=subprocess.Popen(['/tmp/emu/X32','-i','127.0.0.1'],cwd='/tmp/emu',stdout=subprocess.DEVNULL)
time.sleep(.6);s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM);pad=lambda b:b+b'\0'*(4-len(b)%4)
def setv(p,t,v):
    d=pad(v.encode()) if t=='s' else struct.pack('>'+t,v); s.sendto(pad(p.encode())+pad(b','+t.encode())+d,('127.0.0.1',10023));time.sleep(.004)
N='Keys L,Keys R,Andre keys L,Andre keys R,EG,Bass,Tracks L,Tracks R,Kick,Snare,Rack Tom 1,Rack Tom 2,Floor tom,HiHat,OverHLeft,OverHRight,iMac,Mic1,Mic2,Mic3,Mic4,Mic5,Choir L,Choir R,Baptismal,Handheld,Headset,Ashley TB,Andres TB,Click,Crowd L,Crowd R'.split(',')
A=lambda n:32+n
src=[A(1),A(2),A(3),A(4),A(5),A(6),A(41),A(42),A(33),A(34),A(35),A(36),A(37),A(38),A(39),A(40),30,2,25,26,27,28,A(14),A(15),A(16),1,32,A(29),A(31),A(43),7,8]
muted={12,23,24,25,30}
for i,r in enumerate(('1-8','9-16','17-24','25-32')): setv('/config/routing/IN/'+r,'i',20+i); setv('/config/routing/CARD/'+r,'i',26+i)
usb=list(reversed(src)); usb[31-4]=0   # USB order is reversed; EG (ch 5) is not sent at all
for i in range(32):
    setv(f'/config/userrout/in/{i+1:02d}','i',src[i]);setv(f'/config/userrout/out/{i+1:02d}','i',usb[i])
    setv(f'/ch/{i+1:02d}/config/source','i',i+1);setv(f'/ch/{i+1:02d}/config/name','s',N[i]);setv(f'/ch/{i+1:02d}/mix/on','i',0 if i+1 in muted else 1)
for h in range(128): setv(f'/headamp/{h:03d}/gain','f',42/72)
def post(p,b=''): return urllib.request.urlopen(urllib.request.Request('http://127.0.0.1:8032'+p,b.encode(),{'X-ChurchMix':'1'})).read().decode()
st=lambda:json.load(urllib.request.urlopen('http://127.0.0.1:8032/state'))
a=subprocess.Popen(['/tmp/churchmix'],env={**os.environ,'HOME':H,'CHURCHMIX_FAKE':W+'/fake.f32'});time.sleep(1)
ok=lambda n,c,x='':print('PASS' if c else 'FAIL',n,x)
try:
    LN='Keys 1L,Keys 1R,EG 1L,EG 1R,AG 1,Bass DI,Pads L,Pads R,Kick In,Snare Up G,Rack,Rack 2,Floor,Hi Hat,OH L,OH R,iMac L,Mic 1,Mic 2,Mic 3,Mic 4,Mic 5,Choir Mic L,Choir Mic R,Baptismal MIC,P-Wireless,LAV 1,iMac R'.split(',')
    x=st();ok('first open has the layout',[c['n'] for c in x['ch'][:28]]==LN,[c['n'] for c in x['ch'][:32]]);R0=[c['r'] for c in x['ch'][:32]]
    post('/cmd','ip 0 127.0.0.1');t=time.time();print(post('/names'),'(%.1fs)'%(time.time()-t))
    x=st();
    # by position: channel j must read USB 31-j, ch 5 none
    key=next((k for k in ('s',) if k in x['ch'][0]),None);got=[c.get(key) for c in x['ch'][:32]];print(key,got)
    want=[-1 if j==4 else 31-16 if j==27 else 31-j for j in range(32)];ok('inputs',[int(got[j]) for j in range(32) if j not in (28,29)]==[want[j] for j in range(32) if j not in (28,29)],got);ok('names stay ours',[c['n'] for c in x['ch'][:28]]==LN)
    print('pairs',[(x['ch'][i]['n'],x['ch'][c['pr']]['n']) for i,c in enumerate(x['ch']) if c['pr']>i])
    post('/cmd','in 0 NULL Capture Device');post('/cmd','out 0 NULL Playback Device');post('/start');time.sleep(3);x=st();ok('gain link',x['glink']>=29,x['glink'])
    ok('desk mutes',[i+1 for i,c in enumerate(x['ch']) if c['dm']]==[12,23,24,25,30],[i+1 for i,c in enumerate(x['ch']) if c['dm']])
    setv('/ch/25/mix/on','i',1);setv('/ch/31/mix/on','i',0);time.sleep(.5);x=st();ok('unmute baptism, muted crowd stays',not x['ch'][24]['dm'] and not x['ch'][30]['dm'])
    post('/cmd','deskmutes 0 0');time.sleep(.4);ok('follow off',not any(c['dm'] for c in st()['ch']));
    post('/cmd','pan 8 0.5');post('/cmd','pan 2 0.25');time.sleep(.3);x=st();ok('pan reaches the mix',x['ch'][8]['p']==.5 and x['ch'][2]['p']==.25)
    post('/cmd','deskmutes 0 1');post('/stop');emu.terminate();emu.wait();post('/start');time.sleep(14);ok('board gone: nothing stays muted',not any(c['dm'] for c in st()['ch']))
finally:
    try: post('/quit')
    except Exception as e: print(e)
    emu.terminate();a.wait(5)
print(open(H+'/.churchmix/settings.txt').read()[:0])
