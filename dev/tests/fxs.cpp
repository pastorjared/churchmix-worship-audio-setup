#include "../../src/engine.h"
#include <cstdio>
#include <fstream>
#include <vector>
int main(int c,char**v){ std::ifstream f(v[1],std::ios::binary); const int M=20; static const int R[M]={7,8,9,10,10,9,11,12,14,14,15,15,1,2,2,17,4,4,19,19}; long N=48000L*30; std::vector<float> x(N*M); f.read((char*)x.data(),x.size()*4);
 // 1: random knobs, nothing may blow up. 2: manual gate really gates
 { static Controls k; for(int i=0;i<32;i++)k.ch[i].src=i; for(int i=0;i<M;i++)k.ch[i].role=R[i]; auto e=std::make_unique<Engine>(k); e->init(48000,M); float o[512]; double mx=0; bool bad=false; srand(3);
  for(long a=0;a+256<=N/2;a+=256){ if(a%2048==0)for(int q=0;q<4;q++){int i=rand()%M,p=rand()%X_COUNT; k.ch[i].fx[p]=rand()%4==0?FX_AUTO:FXS[p].lo+(FXS[p].hi-FXS[p].lo)*(rand()%1001)/1000.f; k.ch[i].dirty++;} e->process(&x[a*M],M,o,256); for(float s:o){if(!std::isfinite(s))bad=true;mx=std::max(mx,(double)fabsf(s));} } printf("random knobs: finite %d, loudest sample %.3f\n",!bad,mx); }
 for(int mode=0;mode<3;mode++){ static Controls K[3]; Controls&k=K[mode]; for(int i=0;i<32;i++)k.ch[i].src=i; k.ch[1].role=8; if(mode==1){k.ch[1].fx[X_GTHR]=-20;k.ch[1].fx[X_GRED]=60;} if(mode==2){k.ch[1].fx[X_GT]=0;} auto e=std::make_unique<Engine>(k); e->init(48000,M); float o[512]; std::vector<float> l; double p=0; int n=0; for(long a=0;a+256<=N/2;a+=256){ e->process(&x[a*M],M,o,256); for(int i=0;i<256;i++)p+=o[i*2]*o[i*2]; if(++n==4){ if(a>48000*5)l.push_back(10*log10(p/1024+1e-12)); p=n=0; } } std::sort(l.begin(),l.end()); printf("snare alone, %s: between hits %.0f dB, on hits %.0f dB\n",mode==0?"auto gate":mode==1?"gate by hand":"gate off",l[l.size()/5],l[l.size()*97/100]); } }
