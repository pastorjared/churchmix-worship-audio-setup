#include "ENGINE"
#include <cstdio>
#include <fstream>
#include <vector>
int main(int c,char**v){ std::ifstream f(v[1],std::ios::binary); const int M=20; std::vector<float> x(3141819L*M); f.read((char*)x.data(),x.size()*4); long N=f.gcount()/4/M; static const int R[M]={7,8,9,10,10,9,11,12,14,14,15,15,1,2,2,17,4,4,19,19};
 for(int mode=0;mode<8;mode++){ static Controls C[8]; Controls&k=C[mode]; for(int i=0;i<32;i++)k.ch[i].src=i; for(int i=0;i<M;i++)k.ch[i].role=R[i]; int P[]={8,10,18};for(int a:P){k.ch[a].pair=a+1;k.ch[a+1].pair=a;}
  std::vector<float> y=x; bool imac=mode>=3&&mode<7; static std::vector<float> ref0; for(long n=0;n<N;n++){ float*q=&y[n*M]; float m=q[18]; for(int i=0;i<16;i++)if(imac)q[i]*=1e-4f; if(mode==6)for(int i=0;i<18;i++)q[i]=0; else if(!imac){if(mode!=7)q[18]=q[19]=0;} else {q[16]+=m*.03f;q[17]+=m*.03f;} if(mode==1||mode==2)q[12]*=2.5f; }
  auto e=std::make_unique<Engine>(k); e->init(48000,M); std::vector<float> o(N*2); double L=0,T=0,I=0,G=0;int n=0;
  const char*nm[]={"normal","lead sings 8 dB louder","lead louder AND fader +10 by hand","iMac, nobody muted it","iMac fader at 0 by hand","iMac, P-Wireless muted","x","x"}; printf("== %s\n",nm[mode]);
  if(mode==2){k.ch[12].fader=10;k.ch[12].manual=true;} if(mode==4)for(int j:{18,19}){k.ch[j].fader=0;k.ch[j].manual=true;} if(mode==5)k.ch[16].mute=true; if(mode>=6)k.ch[18].mute=k.ch[19].mute=true;
  double sl=0,st=0,sg=0;int sn=0; for(long a=0;a+256<=N;a+=256){ e->process(&y[a*M],M,&o[a*2],256); double s=a/48000.; auto p=[&](int j){return pow(10,k.ch[j].mOut/10);}; L+=p(12);G+=p(12)+p(13)+p(14);T+=p(16)+p(17);I+=p(18)+p(19);n++;
   bool sp=(s>25&&s<38)||(s>47&&s<60); if(sp){sl+=p(12);sg+=p(12)+p(13)+p(14);st+=p(16)+p(17);sn++;}
   int q=a/24000; if(q!=(a+256)/24000){ double w=q*.5; if(imac&&(w==10||w==20||(w>=22&&w<=24.5)||w==30||w==37||w==41||w==42.5||w==43.5||w==44.5||w==46||w==55||w==64))printf("  %4.1fs iMac %.1f  pastor %.1f  scene %d fader %.1f\n",w,10*log10(I/n+1e-12),10*log10(T/n+1e-12),(int)k.scene,(float)k.ch[18].fader); L=T=I=G=0;n=0;} }
  if(mode==0)ref0=o; if(mode==6||mode==7||mode==3){double q=0,d=0,b=0;for(long i=48000*10;i<48000*20;i++)q+=o[i*2]*o[i*2];if(mode==7)for(size_t i=0;i<o.size();i++){d+=(o[i]-ref0[i])*(o[i]-ref0[i]);b+=ref0[i]*ref0[i];}printf("  stream %.1f dB | band channel meter %.1f | mode7: change caused by the muted iMac %.1f dB\n",10*log10(q/480000+1e-14),(float)k.bus[B_BAND].m,10*log10(d/(b+1e-9)+1e-14));}
  if(!imac)printf("  while speaking: pastor over the lead %.1f dB, over all singers %.1f dB\n",10*log10(st/sl),10*log10(st/sg)); } }
