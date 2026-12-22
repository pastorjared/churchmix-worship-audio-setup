#include "../../src/engine.h"
#include <cstdio>
#include <vector>
#include <fstream>
#include <random>
// stream must be bit-identical whether or not someone solos into the headphones
int main(int c, char** v) { std::ifstream f(v[1], std::ios::binary); std::vector<float> x(48000 * 32 * 14); f.read((char*)x.data(), x.size() * 4); long N = f.gcount() / 4 / 32;
  static const int R[32] = {14,14,15,15,12,11,16,16,7,8,9,9,9,10,10,10,19,1,2,2,2,2,3,3,6,4,4,0,0,0,17,17};
  auto run = [&](int mode, std::vector<float>& out, std::vector<float>& ph) { static Controls C[8]; Controls& k = C[mode]; for (int i = 0; i < 32; i++) k.ch[i].role = R[i]; k.soloPhones = mode >= 2; auto e = std::make_unique<Engine>(k); e->init(48000, 32); out.assign(N * 2, 0); ph.assign(N * 2, 0); std::mt19937 g(3);
    for (long o = 0; o + 256 <= N; o += 256) { double t = o / 48000.; if (mode == 3) { if (o % 12800 == 0) k.ch[g() % 32].solo = g() & 1; k.compare = fmod(t, 3) > 1.5; } if (mode == 4) { k.ch[8].solo = t > 6; } if (mode == 5) k.compare = t > 6; if (mode == 6) { k.ch[8].solo = t > 6; k.ch[8].mute = true; } if (mode == 1) k.ch[8].solo = t > 6; if (mode == 6) { k.soloPhones = false; k.lockSolo = true; k.ch[8].mute = false; }
      e->process(&x[o * 32], 32, &out[o * 2], 256, mode >= 2 ? &ph[o * 2] : nullptr); } };
  std::vector<float> o[7], p[7]; for (int m = 0; m < 7; m++) run(m, o[m], p[m]);
  auto same = [&](std::vector<float>& a, std::vector<float>& b) { return memcmp(a.data(), b.data(), a.size() * 4) == 0; }; auto db = [&](std::vector<float>& a, double s, double e) { double q = 0; long n = 0; for (long i = s * 96000; i < e * 96000 && i < (long)a.size(); i++) q += a[i] * a[i], n++; return 10 * log10(q / n + 1e-12); };
  printf("secs %.1f\nstream identical: option on, nothing soloed %d | on, random soloing and compare %d | on, solo kick %d | on, compare %d | LIVE, soloing %d\n", N / 48000., same(o[0], o[2]), same(o[0], o[3]), same(o[0], o[4]), same(o[0], o[5]), same(o[0], o[6]));
  printf("option off: solo changes stream as before %d\n", !same(o[0], o[1]));
  double d = 0; for (size_t i = 0; i < p[2].size(); i++) d = std::max(d, (double)fabsf(p[2][i] - o[2][i])); printf("headphones, nothing soloed: biggest difference from stream %.4f\n", d);
  printf("dB 7-12s: stream %.1f | phones kick solo %.1f | muted kick soloed %.1f | no processing %.1f\n", db(o[0], 7, 12), db(p[4], 7, 12), db(p[6], 7, 12), db(p[5], 7, 12));
  float pk = 0, step = 0; for (long i = 2; i < (long)p[3].size(); i++) { pk = std::max(pk, fabsf(p[3][i])); step = std::max(step, fabsf(p[3][i] - p[3][i - 2])); } printf("phones peak %.2f nan %d\n", pk, !std::isfinite(pk)); FILE* q = fopen(v[2], "wb"); fwrite(o[1].data(), 4, o[1].size(), q); fclose(q); q = fopen(v[3], "wb"); fwrite(o[0].data(), 4, o[0].size(), q); fclose(q); }
