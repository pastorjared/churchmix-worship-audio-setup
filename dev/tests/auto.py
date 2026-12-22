import subprocess,os,time,json,shutil,sys,urllib.request,re
W='/tmp/claude-0/s/489986055379/scratchpad';H='/tmp/hauto';shutil.rmtree(H,ignore_errors=True);os.makedirs(H)
def post(p,b=''): return urllib.request.urlopen(urllib.request.Request('http://127.0.0.1:8032'+p,b.encode(),{'X-ChurchMix':'1'})).read().decode()
st=lambda:json.load(urllib.request.urlopen('http://127.0.0.1:8032/state'));cmd=lambda x:post('/cmd',x);ok=lambda n,c,x='':print('PASS' if c else 'FAIL',n,x)
def go(f):
    a=subprocess.Popen([sys.argv[1] if len(sys.argv)>1 else '/tmp/churchmix'],env={**os.environ,'HOME':H,'CHURCHMIX_FAKE':W+'/'+f})
    for _ in range(30):
        time.sleep(.2)
        try: st();break
        except Exception: pass
    cmd('in 0 NULL Capture Device');cmd('out 0 NULL Playback Device');post('/start');return a
def end(a): post('/quit');a.wait(8);time.sleep(.3)
F=lambda i:st()['ch'][i]['f'];avg=lambda i,n=10:sum((F(i),time.sleep(.2))[0] for _ in range(n))/n
EG,ER,BASS,SN,V2,PW=2,3,5,9,18,25

a=go('band.f32');time.sleep(12);on=[i for i,c in enumerate(st()['ch']) if c['r']]
s=st();f0={i:s['ch'][i]['f']+(0 if s['ch'][i]['man'] else s['ch'][i]['ud']) for i in on};cmd('automix 0 0');time.sleep(.4);s=st();f1={i:s['ch'][i]['f'] for i in on};d=max(abs(f0[i]-f1[i]) for i in on)
ok('Auto mix off: every channel is by hand at once',s['auto']==0 and all(s['ch'][i]['man'] for i in on));ok('nothing jumps',d<1,d)
g=s['ch'][EG]['o'];time.sleep(4);s=st();ok('and nothing moves on its own',all(abs(s['ch'][i]['f']-f1[i])<.05 for i in on))
cmd('auto %d 0'%EG);ok('one channel cannot slip back to Auto',st()['ch'][EG]['man']==1)
cmd('fader %d %g'%(BASS,f1[BASS]-5));cmd('fader %d %g'%(EG,f1[EG]+3));time.sleep(6)
print(post('/ideal','save'));s=st();ok('Save as ideal mix by hand: faders stay by hand',s['auto']==0 and all(s['ch'][i]['man'] for i in on) and abs(s['ch'][BASS]['f']-(f1[BASS]-5))<.05);t=s['ch'][BASS]['ta'],s['ch'][EG]['ta'],s['ch'][SN]['ta'];ok('and Auto learned it',t[0]<-2.5 and t[1]>1,t)
cmd('autoall 0 0');time.sleep(8);s=st();ok('back to Auto in one press',s['auto']==1 and not any(c['man'] for c in s['ch']));ok('learned once, not twice',s['ch'][BASS]['ta']==t[0],s['ch'][BASS]['ta']);v=avg(BASS);ok('Auto follows it',v<f0[BASS]-2.5,(round(v,1),f0[BASS]))
cmd('automix 0 0');time.sleep(.4);cmd('fader %d %g'%(SN,F(SN)-4));time.sleep(4.5);cmd('autoall 0 0');s=st();ok('without saving: only the fader that was moved is learned','Snare' in s['lmsg'] and 'more' not in s['lmsg'] and ',' not in s['lmsg'],s['lmsg'])
cmd('live 0 1');cmd('automix 0 0');time.sleep(.3);ok('works in Live too',all(st()['ch'][i]['man'] for i in on));cmd('live 0 0');cmd('fader 5 -14');time.sleep(1.5);end(a)
a=go('band.f32');time.sleep(2);s=st();ok('still by hand after a restart',s['auto']==0 and all(s['ch'][i]['man'] for i in on) and s['ch'][5]['f']==-14,s['ch'][5]['f']);cmd('autoall 0 0');cmd('fader 5 -6');time.sleep(1.5);end(a)
p=H+'/.churchmix/settings.txt';x=''.join(l for l in open(p) if not l.startswith(('scale ','automix ','frozen ')));open(p,'w').write(x)
a=go('band.f32');time.sleep(1);s=st();ok('settings from 0.15: hand fader moved to the new scale',s['ch'][5]['f']==-20 and s['auto']==1,s['ch'][5]['f']);end(a)
a=go('band.f32');time.sleep(1);ok('and only once',F(5)==-20,F(5));end(a)
