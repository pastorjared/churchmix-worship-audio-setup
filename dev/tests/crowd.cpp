#include "ENGINE"
#include <cstdio>
#include <fstream>
#include <vector>
// real song, then the room empties: only background noise on the crowd mics (rumble + hiss at a realistic level)
int main(int c,char**v){ std::ifstream f(v[1],std::ios::binary); const int M=20; static const int R[M]={7,8,9,10,10,9,11,12,14,14,15,15,1,2,2,17,0,0,0,0}; long N=48000L*22; std::vector<float> x(N*M); f.read((char*)x.data(),x.size()*4); double e=0; for(long n=0;n<N;n++)e+=x[n*M+15]*x[n*M+15]; float nz=sqrt(e/N)*pow(10,-22/20.),lo=0; for(long n=0;n<N;n++){ float w=(rand()%2001/1000.f-1)*1.7f; lo+=.01f*(w-lo); float b=nz*(.5f*w+6*lo); x[n*M+15]=(n>48000*17?0:x[n*M+15])+b; }
 static Controls k; for(int i=0;i<32;i++)k.ch[i].src=i; for(int i=0;i<M;i++)k.ch[i].role=R[i]; auto en=std::make_unique<Engine>(k); en->init(48000,M); float o[512]; double p=0;int n=0; for(long a=0;a+256<=N;a+=256){ if(a>48000*17)for(int i=0;i<256;i++)for(int j=0;j<15;j++)x[(a+i)*M+j]=0; en->process(&x[a*M],M,o,256); p+=pow(10,k.ch[15].mOut/10); n++; if(n==375){ if(a>48000*11)printf("%.0fs crowd %.1f fader %.1f gate %.1f  stream %.1f\n",a/48000.,10*log10(p/n),(float)k.ch[15].fader,en->s[15].expDb,10*log10((double)o[0]*o[0]+1e-9)); p=n=0; } } }
