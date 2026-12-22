import subprocess,os,time,json,shutil,urllib.request,wave
import numpy as np
W='.';H='/tmp/hp';shutil.rmtree(H,ignore_errors=True);os.makedirs(H)
def post(p,b=''): return urllib.request.urlopen(urllib.request.Request('http://127.0.0.1:8032'+p,b.encode(),{'X-ChurchMix':'1'})).read().decode()
st=lambda:json.load(urllib.request.urlopen('http://127.0.0.1:8032/state'));cmd=lambda x:post('/cmd',x);ok=lambda n,c,x='':print('PASS' if c else 'FAIL',n,x)
def go():
    a=subprocess.Popen(['/tmp/churchmix'],env={**os.environ,'HOME':H,'CHURCHMIX_FAKE':W+'/fake.f32'})
    for _ in range(30):
        time.sleep(.3)
        try: st();return a
        except Exception: pass
cfg=lambda:open(H+'/.churchmix/settings.txt').read()
a=go();O='NULL Playback Device'
try:
    cmd('in 0 NULL Capture Device');cmd('out 0 '+O);cmd('nudge 4 -2');cmd('fader 5 -9');cmd('pres 8 3');cmd('band 0 1.5');cmd('pan 4 -0.5');cmd('src 9 10')
    ok('option is off at first',st()['ph']=='')
    cmd('phones 0 '+O);ok('refuses the stream output',st()['ph']=='' and 'cannot' in st()['phmsg'],st()['phmsg']);cmd('phones 0 My Multi-Output Device');ok('refuses combined outputs',st()['ph']=='')
    post('/start');time.sleep(3);post('/rec');time.sleep(8);b0=st()['drops'];cmd('phones 0 TEST Headphones');time.sleep(2);s=st();ok('listening device opens while live',s['phok']==1 and s['running']==1 and s['rec']==1 and s['drops']==b0,s['phmsg'])
    cmd('solo 8 1');time.sleep(1.5);s=st();ok('others still in the stream during solo',sum(c['o']>-100 for c in s['ch'])>5)
    cmd('phones 0 Unplugged Headphones');time.sleep(.3);cmd('solo 8 1');time.sleep(2.5);s=st();ok('headphones missing: stream fine, solo still private',s['running']==1 and s['rec']==1 and s['drops']==b0 and sum(c['o']>-100 for c in s['ch'])>5,s['phmsg'])
    cmd('phones 0 ');s=st();ok('turning it off clears solo first',not any(c['so'] for c in s['ch']) and s['ph']=='')
    cmd('phones 0 TEST Headphones');time.sleep(2);cmd('out 0 TEST Headphones');s=st();ok('choosing it as the output turns the option off',s['ph']=='');cmd('out 0 '+O);cmd('phones 0 TEST Headphones');time.sleep(1.5)
    r=urllib.request.urlopen('http://127.0.0.1:8032/recordings').read().decode();ok('practice refused while live','Stop' in post('/practice',r.split('\n')[0]))
    post('/rec');time.sleep(.5);post('/stop');time.sleep(1.5);d0=st();post('/start');post('/stop');time.sleep(1.5)
    print('practice',repr(post('/practice',r.split('\n')[0])));before=cfg();time.sleep(3);s=st();ok('recording plays',s['prac']==1 and s['running']==1 and s['pos']>=1 and s['len']>10 and max(c['i'] for c in s['ch'])>-40,(s['pos'],s['len'],s['status']))
    cmd('seek 0 9');time.sleep(1);p=st()['pos'];ok('jump',9<=p<=11,p);cmd('fader 5 -30');cmd('fader 0 -7');cmd('band 0 -3');cmd('type 0');cmd('role 2 0');cmd('pres 8 -9');time.sleep(11)
    ok('live settings file untouched while practising',cfg()==before)
    print(post('/practice/end'));s=st();k=lambda s:[(c['n'],c['r'],c['m'],c['man'],c['nu'],c['s'],c['t'],c['pa'],c['f'] if c['man'] else 0) for c in s['ch']]
    ok('live settings back exactly',k(s)==k(d0) and s['band']==d0['band'] and s['prac']==0 and s['running']==0);strip=lambda t:sorted(l for l in t.splitlines());ok('settings file the same',strip(cfg())==strip(before),set(strip(cfg()))^set(strip(before)))
    post('/practice',r.split('\n')[0]);time.sleep(2);cmd('fader 5 -12');cmd('role 2 0');post('/practice/end','keep');s=st();ok('keep: mix moves over, types stay',s['ch'][5]['f']==-12 and s['ch'][5]['man']==1 and s['ch'][2]['r']==12 and s['ch'][9]['s']==10)
    post('/practice',r.split('\n')[0]);time.sleep(1.5);cmd('fader 5 -40');b=cfg();a.kill();a.wait();a=go();ok('crash during practice: live settings survive',st()['ch'][5]['f']==-12 and cfg()==b and st()['prac']==0)
    ok('option remembered',st()['ph']=='TEST Headphones');post('/start');time.sleep(3);ok('live starts normally afterwards',st()['running']==1 and st()['prac']==0)
finally:
    post('/quit');a.wait(8)
