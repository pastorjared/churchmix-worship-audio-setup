#include "/home/user/churchmix-worship-audio-setup/src/engine.h"
#include <cstdio>
#include <fstream>
#include <string>
#include <sstream>
// mix a "save this part" folder; print trims and gain reduction per channel
int main(int c,char**v){ std::string d=v[1]; std::vector<std::string> nm; std::vector<int> rl; { std::ifstream f(d+"/channels.txt"); std::string l; while(std::getline(f,l)){ int i,r; char b[99]; if(sscanf(l.c_str(),"name %d %98[^\n]",&i,b)==2){nm.push_back(b);rl.push_back(0);} if(sscanf(l.c_str(),"role %d %d",&i,&r)==2&&i<(int)rl.size())rl[i]=r; } }
 int M=nm.size(); std::vector<std::vector<float>> x(M); long N=1L<<40; for(int i=0;i<M;i++){ char p[16]; snprintf(p,16,"/%02d ",i+1); std::ifstream f(d+p+nm[i]+".wav",std::ios::binary); std::vector<char> b((std::istreambuf_iterator<char>(f)),{}); int bits=*(short*)&b[34]; int k=bits/8; long n=(b.size()-44)/k; for(long j=0;j<n;j++){ unsigned char*q=(unsigned char*)&b[44+j*k]; int s=k==3?(q[0]<<8|q[1]<<16|q[2]<<24):(q[0]<<16|q[1]<<24); x[i].push_back(s/2147483648.f);} N=std::min(N,n);} 
 static Controls k; for(int i=0;i<32;i++)k.ch[i].src=i; for(int i=0;i<M;i++){k.ch[i].role=rl[i]; if(nm[i].find("Floor")==0&&R_COUNT>20&&c>2)k.ch[i].role=21;} auto e=std::make_unique<Engine>(k); e->init(48000,M); std::vector<float> in(256*M); float o[512]; std::vector<float> lo(M,99),hi(M,-99),last(M),tr(M),lk(M); double t=0; int P=3;
 for(int pass=0;pass<P;pass++){ long Z=pass==1?48000*20:0; for(long p=0;p+256<=N+Z;p+=256){ for(int i=0;i<M;i++)for(int j=0;j<256;j++)in[j*M+i]=p+j<N?x[i][p+j]:0; e->process(in.data(),M,o,256); t+=256/48000.; for(int i=0;i<M;i++){ float f=k.ch[i].fader; if(t>60){ lo[i]=std::min(lo[i],f);hi[i]=std::max(hi[i],f);tr[i]+=fabsf(f-last[i]);} last[i]=f;
#ifdef NEW
 if(!lk[i]&&k.ch[i].mSet)lk[i]=t;
#endif
 } } }
 for(int i=0;i<M;i++)printf("%-12.12s range %5.1f travel %6.1f last %.1f set at %.0fs\n",nm[i].c_str(),hi[i]-lo[i],tr[i],last[i],lk[i]); }