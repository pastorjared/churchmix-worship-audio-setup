import subprocess,os,time,json,shutil,sys,urllib.request,re
W='.';H='/tmp/hl';shutil.rmtree(H,ignore_errors=True);os.makedirs(H)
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
a=go('band.f32');time.sleep(12);s=st();print({c['n']:round(c['f'],1) for c in s['ch'] if c['i']>-60},'scene',s['scene'])
b=avg(EG);cmd('fader %d %g'%(EG,b-5));cmd('fader %d %g'%(ER,b-5));time.sleep(4);cmd('auto %d 0'%EG);cmd('auto %d 0'%ER);m=st()['lmsg'];time.sleep(4);v=avg(EG)
ok('EG pulled 5 down, given to Auto: it stays down',abs(v-(b-5))<1.2 and st()['ch'][EG]['man']==0,'was %.1f set %.1f auto keeps %.1f | %s'%(b,b-5,v,m));ok('right side learned with it',abs(st()['ch'][EG]['ta']-st()['ch'][ER]['ta'])<.8,(st()['ch'][EG]['ta'],st()['ch'][ER]['ta']))
b2=avg(BASS);cmd('fader %d %g'%(BASS,b2+3));time.sleep(.6);cmd('auto %d 0'%BASS);ok('grabbed by accident: nothing learned',st()['ch'][BASS]['tn']==0)
cmd('fader %d -60'%BASS);time.sleep(3.6);cmd('auto %d 0'%BASS);ok('pulled all the way out: nothing learned',st()['ch'][BASS]['tn']==0)
cmd('learn 0 0');cmd('fader %d %g'%(SN,avg(SN,3)+3));time.sleep(3.6);cmd('auto %d 0'%SN);ok('learning switched off: nothing learned',st()['ch'][SN]['tn']==0);cmd('learn 0 1')
cmd('live 0 1');cmd('fader %d %g'%(SN,avg(SN,3)+3));time.sleep(3.6);cmd('auto %d 0'%SN);ok('Live: nothing learned',st()['ch'][SN]['tn']==0);ok('Live: ideal mix locked','Live' in post('/ideal','save'));cmd('live 0 0')
# second, different correction moves it further, not all the way back
c0=st()['ch'][EG]['ta'];cmd('fader %d %g'%(EG,b));time.sleep(3.8);cmd('auto %d 0'%EG);c1=st()['ch'][EG]['ta'];ok('second correction pulls it most of the way',c0<c1<0.5,(round(c0,1),round(c1,1)))
cmd('s_verb2 9 -4');cmd('b_fader 3 -22');cmd('pres 9 2');before=st();time.sleep(2);s=st();ok('Auto never moves reverb, sends or tone',s['ch'][9]['sn']==before['ch'][9]['sn'] and s['bus'][3]['f']==-22 and s['ch'][9]['t'][3]==2)
# whole balance at once
f0={i:avg(i,2) for i in (EG,BASS,SN,V2)};cmd('fader %d %g'%(SN,f0[SN]+3));cmd('fader %d %g'%(V2,f0[V2]-4));time.sleep(1);print(post('/ideal','save'));s=st();ok('ideal mix: snare up, singer down, all back on Auto',s['ch'][SN]['ta']>1.5 and s['ch'][V2]['ta']<-3 and not any(c['man'] for c in s['ch']) and s['ideal']==1,(round(s['ch'][SN]['ta'],1),round(s['ch'][V2]['ta'],1)))
t1=[round(c['ta'],2) for c in s['ch']];time.sleep(1);post('/ideal','save');t2=[round(c['ta'],2) for c in st()['ch']];ok('saving again changes nothing',max(abs(x-y) for x,y in zip(t1,t2))<.15,max(abs(x-y) for x,y in zip(t1,t2)))
cmd('taste 9 -5');cmd('b_fader 0 -20');cmd('fader 4 -30');print(post('/ideal','load'));s=st();ok('go back to it restores everything',abs(s['ch'][9]['ta']-t2[9])<.05 and abs(s['bus'][0]['f']+5.8)<.05 and s['ch'][4]['man']==0);print(post('/ideal','undo'));s=st();ok('undo',s['ch'][9]['ta']==-5 and s['bus'][0]['f']==-20 and s['ch'][4]['man']==1);post('/ideal','load')
keep=[(c['ta'],c['tn']) for c in st()['ch']];end(a);a=go('talk.f32');ok('remembered after restart',keep==[(c['ta'],c['tn']) for c in st()['ch']])
time.sleep(9);s=st();ok('speaking now',s['scene'] in (2,3),s['scene']);r=[c['f'] for c in s['ch']]
b=avg(5,3);cmd('fader 5 %g'%(b-4));time.sleep(4);cmd('auto 5 0');s=st();ok('correction under a speaker is kept separately',s['ch'][5]['ts']<-2.5 and abs(s['ch'][5]['ta']-keep[5][0])<.01,(round(s['ch'][5]['ts'],1),s['lmsg']))
print(post('/ideal','forget'));ok('forget all',all(c['ta']==0 and c['tn']==0 for c in st()['ch']));end(a)
