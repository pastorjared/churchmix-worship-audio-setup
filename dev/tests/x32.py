import socket,re
s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM);s.bind(('127.0.0.1',10023));s.settimeout(25)
N='Kick,Snare,Tom 1,OH,Bass,EG 1,EG 2,Acoustic,Piano,Pads,WL Sarah,BGV Alto,BGV Tenor,Pastor,Baptism,Click,Talkback'.split(',')
pad=lambda b:b+b'\0'*(4-len(b)%4)
try:
  while 1:
    d,a=s.recvfrom(512);m=re.match(rb'/ch/(\d\d)/config/name',d);i=int(m[1])-1;s.sendto(pad(m[0])+pad(b',s')+pad((N[i] if i<len(N) else '').encode()),a)
except Exception: pass
