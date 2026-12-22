#include "ENGINE"
#include <cstdio>
#include <fstream>
#include <vector>
int main(int c,char**v){ std::ifstream f(v[1],std::ios::binary); const int M=20; std::vector<float> x(3141819L*M); f.read((char*)x.data(),x.size()*4); static Controls k; for(int i=0;i<32;i++)k.ch[i].src=i; k.ch[16].role=k.ch[17].role=4;k.ch[18].role=k.ch[19].role=19;k.ch[18].pair=19;k.ch[19].pair=18;
 auto e=std::make_unique<Engine>(k); e->init(48000,M); float o[512]; double T=0;int n=0; for(long a=0;a+256<47*48000;a+=256){ for(int i=0;i<256;i++){float*q=&x[(a+i)*M];float m=q[18];for(int j=0;j<16;j++)q[j]*=1e-4f;q[16]+=m*.03f;q[17]+=m*.03f;} e->process(&x[a*M],M,o,256); double s=a/48000.; T+=pow(10,k.ch[17].mOut/10);n++; if(s>43.6&&n>=19){printf("%.2f out %.1f in %.1f ref %.1f trim %.1f exp %.1f auto %.1f act %d bleed %d\n",s,10*log10(T/n),e->s[17].inDb,e->s[17].ref,e->s[17].trimDb,e->s[17].expDb,e->s[17].autoDb,e->s[17].active,e->s[17].bleed);} if(n>=19)T=n=0; if(s>45.6)break; } }
