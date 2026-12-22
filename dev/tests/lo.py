import socket,fcntl,struct,os,sys
s=socket.socket();fcntl.ioctl(s,0x8914,struct.pack('16sh14x',b'lo',0x1|0x40));os.execvp('sh',['sh','-c',sys.argv[1]])
