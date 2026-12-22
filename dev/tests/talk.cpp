#include "/home/user/churchmix-worship-audio-setup/src/engine.h"
#include <cstdio>
#include <fstream>
#include <string>
std::vector<float> wav(std::string p){ std::ifstream f(p,std::ios::binary); std::vector<char> b((std::istreambuf_iterator<char>(f)),{}); int k=*(short*)&b[34]/8; std::vector<float> x; for(size_t j=44;j+k<=b.size();j+=k){ unsigned char*q=(unsigned char*)&b[j]; x.push_back((k==3?(q[0]<<8|q[1]<<16|q[2]<<24):(q[0]<<16|q[1]<<24))/2147483648.f);} return x; }
// 20 s of the real drums, then 75 s of a real voice picked up by every drum mic, peaking at LEVEL
int main(int c,char**v){ std::string W=v[1]; const char*nm[]={"01 Kick","02 Snare","03 Rack Tom","06 Floor Tom","04 OverHLeft","05 OverHRight"}; int rl[]={7,8,9,21,10,10}; std::vector<std::vector<float>> d; for(auto n:nm)d.push_back(wav(W+"/real/kk0/"+n+".wav"));
 for(auto who:{"es_en-us.wav","es_en-gb.wav","sim/15 Baptism.wav"}) for(float lev:{-35.f,-28.f,-22.f}){ auto s=wav(W+"/"+who); float pk=0; for(float a:s)pk=std::max(pk,fabsf(a)); auto kp=std::make_unique<Controls>(); auto&k=*kp; for(int i=0;i<32;i++)k.ch[i].src=i; for(int i=0;i<6;i++)k.ch[i].role=rl[i]; auto e=std::make_unique<Engine>(k); e->init(48000,6); long A=48000L*20,N=48000L*95; float in[256*6],o[512]; double play[6]={},talk[6]={},op[6]={}; int n1=0,n2=0;
  for(long p=0;p+256<=N;p+=256){ for(int j=0;j<256;j++)for(int i=0;i<6;i++)in[j*6+i]=p<A?d[i][p+j]:s[(p-A+j)%s.size()]/pk*powf(10,lev/20); e->process(in,6,o,256); bool a=p>A/2&&p<A,b=p>A+48000*3; n1+=a;n2+=b; for(int i=0;i<6;i++){ double q=pow(10,k.ch[i].mOut/10); if(a)play[i]+=q; if(b){talk[i]+=q;op[i]+=k.ch[i].mGate>-6;} } }
  printf("%-20s peak %.0f:",who,lev); for(int i=0;i<6;i++)printf("  %s drums %.0f talk %.0f open %.0f%%",nm[i]+3,10*log10(play[i]/n1+1e-12),10*log10(talk[i]/n2+1e-12),100*op[i]/n2); puts(""); } }
