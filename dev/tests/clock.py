import subprocess,os,time,json,shutil,sys,urllib.request,datetime
from zoneinfo import ZoneInfo
W='.';H='/tmp/hclk';shutil.rmtree(H,ignore_errors=True);os.makedirs(H);Z=ZoneInfo('America/Chicago')
at=lambda *a:int(datetime.datetime(*a,tzinfo=Z).timestamp())
def post(p,b=''): return urllib.request.urlopen(urllib.request.Request('http://127.0.0.1:8032'+p,b.encode(),{'X-ChurchMix':'1'})).read().decode()
st=lambda:json.load(urllib.request.urlopen('http://127.0.0.1:8032/state'));cmd=lambda x:post('/cmd',x);ok=lambda n,c,x='':print('PASS' if c else 'FAIL',n,x)
def go(t):
    a=subprocess.Popen(['/tmp/churchmix'],env={**os.environ,'HOME':H,'TZ':'America/Chicago','CHURCHMIX_FAKE':W+'/fake.f32','CHURCHMIX_CLOCK':str(t)})
    for _ in range(30):
        time.sleep(.2)
        try: st();break
        except Exception: pass
    time.sleep(.8);return a
def end(a): post('/quit');a.wait(8);time.sleep(.3)
a=go(at(2026,12,27,10,29,54));s=st();ok('starts in Rehearsal, next is Sunday 10:30',not s['live'] and s['next']==at(2026,12,27,10,30),s['sched'])
cmd('in 0 NULL Capture Device');cmd('out 0 NULL Playback Device');post('/start');time.sleep(2);cmd('solo 8 1');time.sleep(.6);ok('soloing just before',st()['ch'][8]['so']==1);time.sleep(4);s=st()
ok('10:30: goes Live, solo cleared, audio untouched',s['live']==1 and not any(c['so'] for c in s['ch']) and s['running']==1 and s['auto_at']==at(2026,12,27,10,30))
b=[c['n'] for c in s['ch']];cmd('name 3 Test');r=post('/board'),post('/names'),post('/practice','x');cmd('out 0 Other');cmd('in 0 Other');s=st();ok('Live locks board, names, practice, devices',all('Live' in x for x in r) and s['ch'][3]['n']=='Test' and s['out']=='NULL Playback Device' and s['in']=='NULL Capture Device')
cmd('fader 5 -7');cmd('mute 6 1');s=st();ok('Live: faders and mutes work',s['ch'][5]['f']==-7 and s['ch'][6]['m']==1)
cmd('live 0 0');time.sleep(1.5);ok('switching back by hand sticks',not st()['live']);end(a)
a=go(at(2026,12,27,11,15));ok('reopened mid service: hand choice still respected',not st()['live']);end(a)
a=go(at(2027,1,3,9,0));ok('next Sunday 9:00: Rehearsal',not st()['live']);end(a)
a=go(at(2027,1,3,10,50));ok('opened late at 10:50: Live',st()['live']==1);cmd('live 0 0');end(a)
a=go(at(2027,1,10,15,0));ok('opened Sunday 3 PM: left alone',not st()['live']);cmd('sched 0 0 10:30,3 19:0,bad,9 1:1,3 19:00');s=st();ok('Wednesday added, junk ignored',s['sched']=='0 10:30,3 19:00',s['sched']);cmd('sched 0 0 10:30,3 19:00,0 14:30');time.sleep(1);ok('adding a time already past does not flip it now',not st()['live']);cmd('sched 0 0 10:30,3 19:00');end(a)
a=go(at(2027,1,13,18,59,57));time.sleep(3.5);ok('Wednesday 7 PM: Live',st()['live']==1);cmd('live 0 0');end(a)
a=go(at(2027,3,14,10,29,57));time.sleep(3.5);ok('right on the clock-change Sunday',st()['live']==1);cmd('live 0 0');cmd('sched 0 ');end(a)
a=go(at(2027,3,21,10,31));s=st();ok('all times removed: never switches',not s['live'] and s['sched']=='' and s['next']==0);end(a)
