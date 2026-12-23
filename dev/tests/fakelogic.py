# A pretend Logic Pro for testing Run Logic: a mixer with banks of 8, that only sends what changed, like the real thing.
import socket,os,threading,time,math,sys
CH="Kick In,Snare Up G,Rack,Rack 2,Floor,Hi Hat,OH L,OH R,Bass DI,EG 1L,EG 1R,AG 1,Keys 1L,Keys 1R,Pads L,Pads R,iMac L,iMac R,Choir Mic L,Choir Mic R,Mic 1,Mic 2,Mic 3,Mic 4,Mic 5,P-Wireless,LAV 1,Baptismal MIC,Crowd 1L,Crowd 1R,Click,Talkback 2".split(',')
AUX="Drums,Drums 2,Vocals,Verb 1,Verb 2,Verb 3,Slap Delay,Delay 1,Delay 3,Band,Vocals,Extra,Master Aux".split(',')
OUT=["Stereo Out","Master"]
def short(n):
    s=n.replace(' ','').replace('-','')
    i=len(s)-1
    while len(s)>6 and i>0:
        if s[i] in 'aeiou': s=s[:i]+s[i+1:]
        i-=1
    return s[:6]
def db2pos(d): return 0 if d<=-59.9 else round(min(1,90*10**(d/40)/127)*16383)
def pos2db(p): v=p*127/16383; return -60 if v<.5 else max(-60,40*math.log10(v/90))
class Logic:
    def __init__(s,path,names=None,faders={},tracks_only=False,align=True,answer=True,refresh=True):
        s.refresh=refresh
        s.path=path;s.lock=threading.RLock();s.allv=CH+AUX+OUT if names is None else names;s.trk=[n for n in s.allv if n in CH] if tracks_only else s.allv
        s.f=[db2pos(faders.get(i,faders.get(n,-8.0))) for i,n in enumerate(s.allv)];s.mute=[False]*len(s.allv);s.glob=False;s.off=0;s.align=align;s.answer=answer
        s.lcd=' '*56;s.sp=[None]*8;s.sm=[None]*8;s.touch=[False]*8;s.log=[];s.bad=[];s.moves=[];s.writes=0
        s.so=socket.socket(socket.AF_UNIX,socket.SOCK_DGRAM);p=path+'.logic'
        if os.path.exists(p):os.unlink(p)
        s.so.bind(p);open(path+'.open','w').close();s.run=True;s.t=threading.Thread(target=s.loop,daemon=True);s.t.start()
        if answer: s.wake()
    def wake(s): s.lcd='\0'*56;s.sp=[None]*8;s.sm=[None]*8;s.show()
    def close(s):
        s.run=False;os.unlink(s.path+'.open');s.so.close();os.unlink(s.path+'.logic')
    def tx(s,b):
        try:s.so.sendto(bytes(b),s.path+'.cm')
        except OSError:pass
    def view(s):
        v=list(range(len(s.allv))) if s.glob else [s.allv.index(n) for n in s.trk] if s.trk is not s.allv else list(range(len(s.allv)));return v
    def slot(s,k):
        v=s.view();return v[s.off+k] if s.off+k<len(v) else None
    def show(s):
        with s.lock:
            t=''.join(((short(s.allv[s.slot(k)]) if s.slot(k) is not None else '').ljust(7)) for k in range(8))
            i=0
            while i<56:   # only the changed characters
                if t[i]!=s.lcd[i]:
                    j=i
                    while j<56 and t[j]!=s.lcd[j]: j+=1
                    s.tx([0xf0,0,0,0x66,0x14,0x12,i]+[ord(c) for c in t[i:j]]+[0xf7]);i=j
                else:i+=1
            s.lcd=t
            for k in range(8):
                x=s.slot(k);p=0 if x is None else s.f[x];m=x is not None and s.mute[x]
                if p!=s.sp[k] and not s.touch[k]: s.sp[k]=p;s.tx([0xe0+k,p&127,p>>7])
                if m!=s.sm[k]: s.sm[k]=m;s.tx([0x90,0x10+k,127 if m else 0])
    def loop(s):
        while s.run:
            try:b=s.so.recv(2048)
            except OSError:return
            if not s.answer: continue
            time.sleep(.004)
            with s.lock:
                h=b[0]&0xf0
                if h==0xe0:
                    k=b[0]&15;x=s.slot(k);p=b[1]|b[2]<<7
                    if not s.touch[k]: s.bad.append('fader without touch')
                    if x is None: s.bad.append('moved an empty strip')
                    else: s.f[x]=p;s.sp[k]=p;s.writes+=1;s.moves.append((time.time(),x,pos2db(p)))
                elif h==0x90:
                    n,v=b[1],b[2]
                    if 0x68<=n<0x70: s.touch[n-0x68]=v>0;(v==0 and s.show())
                    elif 0x10<=n<0x18:
                        if v: 
                            x=s.slot(n-0x10);s.mute[x]=not s.mute[x];s.log.append(('mute',x,s.mute[x]));s.show()
                    elif n in(0x2e,0x2f):
                        if v:
                            L=len(s.view());o=s.off+(8 if n==0x2f else -8)
                            if n==0x2f: s.off=(min(o,max(0,L-8)) if s.align else o if o<L else s.off)
                            else: s.off=max(0,o)
                            s.show()
                    elif n==0x33:
                        s.bad.append('changed the view of the mixer')
                        if v: s.glob=not s.glob;s.off=0;s.tx([0x90,0x33,127 if s.glob else 0]);s.show()
                    else: s.bad.append('pressed %02x'%n)
                elif b[0]==0xf0 and b[5]==1: (s.wake() if s.refresh else s.show())   # a desk that was just switched on
                elif b[0]!=0xf0: s.bad.append(b.hex())
    def hand(s,i,db):
        with s.lock: s.f[i]=db2pos(db);s.show()
    def db(s,i): return pos2db(s.f[i])
