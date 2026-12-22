import subprocess,os,time,json,shutil,urllib.request,sys
W='/tmp/claude-0/s/489986055379/scratchpad';H='/tmp/hlay';ok=lambda n,c,x='':print('PASS' if c else 'FAIL',n,'' if c else x)
get=lambda p:json.load(urllib.request.urlopen('http://127.0.0.1:8032'+p))
def post(p,b=''): return urllib.request.urlopen(urllib.request.Request('http://127.0.0.1:8032'+p,b.encode(),{'X-ChurchMix':'1'})).read().decode()
def go(b='/tmp/churchmix'):
    a=subprocess.Popen([b],env={**os.environ,'HOME':H,'CHURCHMIX_FAKE':W+'/fake.f32'})
    for _ in range(40):
        time.sleep(.2)
        try: get('/state');return a
        except Exception: pass
def end(a): post('/quit');a.wait(8);time.sleep(.4)
# read off the two photos, left to right: name, input, pan, sends lit
PH='''Kick In|9|0|;Snare Up G|10|0|D2 V2;Rack|11|0|D2 V2;Rack 2|12|-1|D2 V3;Floor|13|0|D2 V2;Hi Hat|14|0|;OH L|15|-64|;OH R|16|63|;*Drums|Bus 3|-5.8;*Drums 2|Bus 5|-16;Bass DI|6|0|;EG 1L|3|-64|;EG 1R|4|63|;AG 1|5|-20|V1;Keys 1L|1|-64|V1;Keys 1R|2|63|;Pads L|7|0|;Pads R|8|0|;iMac L|17|-64|;iMac R|17|63|;Choir Mic L|23|0|;Choir Mic R|24|0|;Mic 1|18|0|;Mic 2|19|0|;Mic 3|20|0|;Mic 4|21|0|;Mic 5|22|0|;*Vocals|Bus 7|-7.6;P-Wireless|26|0|;LAV 1|27|0|;Baptismal MIC|25|2|;Crowd 1L|31|-64|;Crowd 1R|32|63|;*Verb 1|B 15|-39;*Verb 2|B 17|-17.5;*Verb 3|B 13|-17;*Slap Delay|B 21|-60;*Delay 1|B 19|-60;*Delay 3|B 23|-13.2;*Band|B 51|0;*Vocals|B 53|-3.5;*Extra|B 55|-6.9;*Master Aux|B 41|0'''.split(';')
S=['D2','V1','V2','V3','SL','D1','D3']
def check(t):
    d,s=get('/devices'),get('/state');L=[x for x in d['layout'].split() if x not in('28','29')];bad=[]
    if len(L)!=len(PH): bad.append((len(L),len(PH)))
    for x,w in zip(L,PH):
        w=w.split('|')
        if x.isdigit():
            c=s['ch'][int(x)];g=(c['n'],c['s']+1,' '.join(k for k,v in zip(S,c['sn']) if v>-59.5));e=(w[0],int(w[1]),w[3])
            if g!=e or abs(c['p']-int(w[2])/64)>.03 or not c['r']: bad.append((g,e,c['p'],w[2]))
        else:
            i=[b['k'] for b in d['bus']].index(x);b=d['bus'][i];g=('*'+b['n'],b['i']);
            if g!=(w[0],w[1]) or abs(s['bus'][i]['f']-float(w[2]))>.05: bad.append((g,w,s['bus'][i]['f']))
    ok(t+': all %d strips match the photos'%len(PH),not bad,bad)
shutil.rmtree(H,ignore_errors=True);os.makedirs(H);a=go();check('brand new');post('/cmd','name 3 Violin');post('/cmd','role 9 0');post('/cmd','b_fader 1 -30');print(post('/board'));check('after Load our Logic layout');end(a)
shutil.rmtree(H);os.makedirs(H);a=go('/tmp/cm10')
for c in ('out 0 NULL Playback Device','in 0 NULL Capture Device','name 3 Old name','band 0 2','ip 0 127.0.0.9','sched 0 3 19:00'): post('/cmd',c)
time.sleep(1);end(a);a=go();check('upgraded from 0.10');s=get('/state');f=[p for p,_,q in os.walk(H) for n in q if 'before 0.11' in n];ok('old settings kept in a file',f,f);post('/cmd','nudge 2 0');time.sleep(1.5);st=open(H+'/.churchmix/settings.txt').read() if os.path.exists(H+'/.churchmix/settings.txt') else ''
ok('devices, X32 address and schedule kept',all(k in st for k in ('NULL Playback','NULL Capture','127.0.0.9','3 19:00')),st[:900]);post('/cmd','name 3 Mine');post('/cmd','b_fader 0 -9');time.sleep(1);end(a);a=go();s=get('/state');ok('later changes survive the next open',s['ch'][3]['n']=='Mine' and s['bus'][0]['f']==-9);end(a)
