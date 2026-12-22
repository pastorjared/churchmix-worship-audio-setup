# compares what a fresh ChurchMix loads with the decoded Logic template, channel by channel
import re,subprocess,sys,json,os,time,urllib.request
W='/tmp/claude-0/s/489986055379/scratchpad/lgs/'
H='/tmp/htpl';subprocess.run(['rm','-rf',H]);os.makedirs(H)
a=subprocess.Popen(['/tmp/churchmix'],env={**os.environ,'HOME':H,'CHURCHMIX_FAKE':W+'../band.f32'});time.sleep(2)
G=lambda p:json.load(urllib.request.urlopen('http://127.0.0.1:8032'+p));S=G('/state');D=G('/devices')
R={}
for l in subprocess.run([W+'tdump'],capture_output=True,text=True).stdout.split('\n'):
    if l: r,*x=l.split('|');R[int(r)]=[[float(v) for v in y.split()] for y in x]
T={};cur=None
for l in open(W+'em.txt'):
    m=re.match(r"## Audio \d+ \['([^']*)'.*fader (\S+) pan (\S+) mute (\d) in (\d+)",l)
    if l.startswith('##'):
        cur=None
        if m and int(m[5])<59: cur={'eq':[],'cmp':[],'gate':None,'fader':float(m[2]),'pan':int(m[3]),'in':int(m[5])};T.setdefault(m[1],cur)
    elif cur is not None:
        if ' EQ ' in l:
            for k,f,g,q in re.findall(r'(HP|LP|LS|HS|\d) ([\d.]+)/([-\d.]+)/([\d.]+)',l): cur['eq'].append((k,float(f),float(g),float(q)))
        elif ' CMP ' in l: cur['cmp'].append([float(v) for v in re.match(r'\s+\d CMP (\S+) ([\d.]+):1 ([\d.]+)/([\d.]+)',l).groups()])
        elif 'Noise Gate' in l: g=json.loads(l[l.index('['):]);cur['gate']=[g[2],g[9],g[8],g[6],g[7]]
AL={'IMac L':'iMac L'};bad=0;n=0;miss=[]
names={c['n']:i for i,c in enumerate(S['ch'])};print('ChurchMix',list(names))
low={k.lower():k for k in T}
for nm,i in names.items():
    c=S['ch'][i]
    if not c['r']: continue
    k=low.get(nm.lower())
    if not k: miss.append(nm);continue
    t=T[k];r=R[c['r']];x={a:b for a,b in c['x'].items()} if isinstance(c['x'],dict) else {};d=[]
    def near(a,b,p=.012): return abs(a-b)<=max(abs(b)*p,.02)
    hp=[e for e in t['eq'] if e[0]=='HP'];lp=[e for e in t['eq'] if e[0]=='LP'];be=[e for e in t['eq'] if e[0].isdigit()];hs=[e for e in t['eq'] if e[0]=='HS']
    lc=c['t'][0] or r[0][0]
    if hp and not near(lc,hp[0][1]): d.append(('low cut',lc,hp[0][1]))
    if hp and bool(r[0][1])!=(hp[0][2]==8): d.append(('low cut slope',r[0][1],hp[0][2]))
    if lp and not near(r[5][0],lp[0][1]): d.append(('high cut',r[5][0],lp[0][1]))
    if not lp and r[5][0]: d.append(('high cut not in template',r[5][0]))
    q0=lambda q,g:q/(1+.3*abs(g))
    mine=[]
    for b in (1,2,3):
        f=x.get(f'f{b}',r[b][0]);g=x.get(f'g{b}',r[b][1]);q=q0(x[f'q{b}'],g) if f'q{b}' in x else r[b][2]
        if g: mine.append((f,g,q))
    if c['r']==7: mine.append((50,-1,.6))
    for e in be:
        if not any(near(m[0],e[1]) and near(m[1],e[2]) and near(m[2],e[3],.03) for m in mine): d.append(('EQ band missing',e))
    if len(mine)!=len(be): d.append(('band count',mine,be))
    if hs and not(near(r[4][0],hs[0][1]) and near(r[4][1],hs[0][2])): d.append(('high shelf',r[4],hs))
    if not hs and r[4][1]: d.append(('shelf not in template',r[4]))
    C=t['cmp'][0];m=[x.get('thr',r[6][0]),x.get('rat',r[6][1]),x.get('att',r[6][2]),x.get('rel',r[6][3])]
    if any(not near(a,b) for a,b in zip(m,C)): d.append(('comp',m,C))
    g=r[7] if r[7][0] and x.get('gt',1)!=0 else None
    if bool(g)!=bool(t['gate']) or (g and any(not near(a,b) for a,b in zip(g,t['gate']))): d.append(('gate',g,t['gate']))
    if abs(c['p']-t['pan']/64)>.04: d.append(('pan',c['p'],t['pan']/64))
    if c['s']+1!=t['in']: d.append(('input',c['s']+1,t['in']))
    n+=1;bad+=bool(d);print('SAME' if not d else 'DIFF',nm,'' if not d else d)
print(n,'channels compared,',bad,'differ; not found by name:',miss)
print(json.dumps(S['ch'][names['Rack 2']]['x']),S['ch'][names['Rack 2']]['f'],S['ch'][names['Rack 2']]['man'])
urllib.request.urlopen(urllib.request.Request('http://127.0.0.1:8032/quit',b'',{'X-ChurchMix':'1'}));a.wait(8)
