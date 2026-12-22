#include "ENGINE"
#include <cstdio>
#include <fstream>
#include <vector>
// a speaker who gets softer (backs off the mic), with the room feeding the finished mix back into the mic
int main(int c,char**v){ std::ifstream f(v[1],std::ios::binary); const int M=20; std::vector<float> x(3141819L*M); f.read((char*)x.data(),x.size()*4); long N=f.gcount()/4/M; std::vector<float> sp; for(long n=22.5*48000;n<37*48000&&n<N;n++)sp.push_back(x[n*M+16]);
 double e=0;for(float a:sp)e+=a*a; float g0=pow(10,-30/20.)/sqrt(e/sp.size());
 for(float loop:{0.f,.02f,.03f,.045f,.06f}) for(int quiet:{0,1}){ if(loop==0&&quiet==0)continue; static Controls C[10]; static int q=0; Controls&k=C[q++]; for(int i=0;i<32;i++)k.ch[i].src=i; k.ch[0].role=4; k.ch[1].role=12;
  auto E=std::make_unique<Engine>(k); E->init(48000,2); std::vector<float> dl(960,0); int dp=0; Biquad bp; bp.band(48000,1100,1.5f); float in[512],out[512],pk=0,mx=-99,mn=99,rate=0,last=0; double rg=0,fbm=0,spm=0,wr=-99; int S=85*48000;
  for(long a=0;a+256<=S;a+=256){ double s=a/48000.; float g=g0*(quiet&&s>30&&s<70?pow(10,-12/20.):1); for(int i=0;i<256;i++){ float fb=bp.run(dl[(dp+i)%960]); float z=sp[(a+i)%sp.size()]*g+fb*loop+1e-5f*((rand()%2000)/1000.f-1); fbm+=fb*loop*fb*loop;spm+=(z-fb*loop)*(z-fb*loop); in[i*2]=std::max(-1.f,std::min(1.f,z)); in[i*2+1]=0; }
   E->process(in,2,out,256); for(int i=0;i<256;i++)dl[(dp+i)%960]=(out[i*2]+out[i*2+1])*.5f; dp=(dp+256)%960;
   float fd=k.ch[0].fader; if(s>12){mx=std::max(mx,fd);mn=std::min(mn,fd);} if((a/256)%375==374){ if(s>12)wr=std::max(wr,10*log10(fbm/spm+1e-12)); fbm=spm=0;} int t=a/48000; if(t!=(a+256)/48000){ if(s>12)rate=std::max(rate,fabsf(fd-last)); last=fd; if(loop==0&&(t%10==9))printf("   %3ds fader %5.1f trim %5.1f whole gain %5.1f out %.1f LUFS\n",t+1,fd,E->s[0].trimDb,fd+E->s[0].trimDb+E->lev+EXTRA,(float)k.lufs); if(k.ch[0].mNotch)rg++; } }
  printf("room %.2f %s: fader %.1f to %.1f, fastest move %.1f dB in a second, loudest feedback vs voice %.0f dB\n",loop,quiet?"softer 30-70 s":"steady voice",mn,mx,rate,wr); } }
