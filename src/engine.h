// ChurchMix engine: channel strips, buses, effects, mastering, and the automatic mixer.
// No allocation or locking inside process(); controls and meters are atomics.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstring>
#include <memory>
#include <vector>

static const int MAXCH = 32;
static const float PI_F = 3.14159265358979f;
inline float db2lin(float d) { return powf(10.f, d * 0.05f); }
inline float lin2db(float l) { return 20.f * log10f(std::max(l, 1e-7f)); }
inline float pow2db(float p) { return 10.f * log10f(std::max(p, 1e-14f)); }
inline float clampf(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
inline float slew(float cur, float want, float up, float down) { return want > cur ? std::min(want, cur + up) : std::max(want, cur - down); }

struct Biquad {
  float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
  inline float run(float x) { float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
  void set(double B0, double B1, double B2, double A0, double A1, double A2) { b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0; }
  void flat() { b0 = 1; b1 = b2 = a1 = a2 = 0; }
  void hp(float sr, float f, float q = 0.7071f) { double w = 2 * M_PI * f / sr, c = cos(w), al = sin(w) / (2 * q); set((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al); }
  void lp(float sr, float f, float q = 0.7071f) { double w = 2 * M_PI * f / sr, c = cos(w), al = sin(w) / (2 * q); set((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al); }
  void band(float sr, float f, float q) { double w = 2 * M_PI * f / sr, al = sin(w) / (2 * q); set(al, 0, -al, 1 + al, -2 * cos(w), 1 - al); }
  void peak(float sr, float f, float g, float q) { double A = pow(10, g / 40), w = 2 * M_PI * f / sr, c = cos(w), al = sin(w) / (2 * q); set(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A); }
  void shelf(float sr, float f, float g, bool high) {
    double A = pow(10, g / 40), w = 2 * M_PI * f / sr, c = cos(w), s = sin(w), al = s / 2 * sqrt(2.0), k = 2 * sqrt(A) * al, d = high ? 1 : -1;
    set(A * ((A + 1) + d * (A - 1) * c + k), -d * 2 * A * ((A - 1) + d * (A + 1) * c), A * ((A + 1) + d * (A - 1) * c - k),
        (A + 1) - d * (A - 1) * c + k, d * 2 * ((A - 1) - d * (A + 1) * c), (A + 1) - d * (A - 1) * c - k);
  }
};

struct Comp {  // feed-forward, soft knee, gain in dB
  float thr = 0, ratio = 1, att = 0, rel = 0, env = 0, gr = 0;
  void set(float sr, float t, float r, float aMs, float rMs) { thr = t; ratio = r; att = expf(-1.f / (sr * aMs * .001f)); rel = expf(-1.f / (sr * rMs * .001f)); }
  inline float gain(float level) {
    if (ratio <= 1.f) return 1.f;
    float over = lin2db(level) - thr, k = 6.f, g;
    if (over <= -k / 2) g = 0; else if (over < k / 2) g = (over + k / 2) * (over + k / 2) / (2 * k); else g = over;
    g *= (1.f - 1.f / ratio);
    env = g > env ? att * env + (1 - att) * g : rel * env + (1 - rel) * g;
    gr = env; return db2lin(-env);
  }
};

enum Tweak { T_LOWCUT, T_LOW, T_MUD, T_PRES, T_AIR, T_COMP, T_COUNT };  // the user's changes on top of the role preset
// The plug-in windows. A value of FX_AUTO means "whatever suits this type of channel".
enum Fx { X_EQ, X_LSF, X_F1, X_G1, X_Q1, X_F2, X_G2, X_Q2, X_F3, X_G3, X_Q3, X_HSF, X_HSG, X_CP, X_THR, X_RAT, X_ATT, X_REL, X_GT, X_GRED, X_GTHR, X_GATT, X_GHOLD, X_GREL, X_DS, X_DTHR, X_DRNG, X_RS, X_COUNT };
static const float FX_AUTO = -999;
struct FxDef { const char* key; float lo, hi; };
static const FxDef FXS[X_COUNT] = {{"x_eq", 0, 1}, {"x_lsf", 30, 500}, {"x_f1", 20, 18000}, {"x_g1", -18, 18}, {"x_q1", .1f, 10}, {"x_f2", 20, 18000}, {"x_g2", -18, 18}, {"x_q2", .1f, 10},
  {"x_f3", 20, 18000}, {"x_g3", -18, 18}, {"x_q3", .1f, 10}, {"x_hsf", 1500, 16000}, {"x_hsg", -18, 18}, {"x_cp", 0, 1}, {"x_thr", -60, 0}, {"x_rat", 1, 30}, {"x_att", .5f, 200}, {"x_rel", 10, 1000},
  {"x_gt", 0, 1}, {"x_gred", 0, 100}, {"x_gthr", -70, 0}, {"x_gatt", .1f, 50}, {"x_ghold", 5, 1000}, {"x_grel", 10, 2000}, {"x_ds", 0, 1}, {"x_dthr", -50, -10}, {"x_drng", 0, 20}, {"x_rs", 0, 1}};
enum Role { R_OFF, R_LEAD, R_BGV, R_CHOIR, R_PASTOR, R_SPEECH, R_BAPTISM, R_KICK, R_SNARE, R_TOM, R_OH, R_BASS, R_EGTR, R_AGTR, R_PIANO, R_KEYS, R_TRACKS, R_ROOM, R_OTHER, R_VIDEO, R_HAT, R_FLOOR, R_LAV, R_COUNT };
enum Group { G_LEAD, G_VOX, G_SPEECH, G_DRUMS, G_BASS, G_GTR, G_KEYS, G_ETC, G_COUNT };
enum Scene { S_IDLE, S_WORSHIP, S_PREACH, S_ALTAR, S_COUNT };

// The shared channels, laid out like the church's Logic template (photos of 21 December).
enum Bus { B_DRUMS, B_DRUMS2, B_VOX, B_VERB1, B_VERB2, B_VERB3, B_SLAP, B_DLY1, B_DLY3, B_BAND, B_VOCALS, B_EXTRA, B_MASTER, B_COUNT };
enum Send { SD_D2, SD_V1, SD_V2, SD_V3, SD_SLAP, SD_D1, SD_D3, SD_COUNT };
struct BusDef { const char *key, *name, *in; float home, zero, len, exc, comp; };  // home: fader in the template. zero: fader position that means "as designed". len: verb length % or delay ms
static const BusDef BUSES[B_COUNT] = {
  {"drums", "Drums", "Bus 3", -5.8f, -5.8f, 0, 0, 2}, {"drums2", "Drums 2", "Bus 5", -16, -16, 0, 0}, {"vox", "Vocals", "Bus 7", -7.6f, -7.6f, 0, 0, 2},
  {"verb1", "Verb 1", "B 15", -39, -18, 100, 0}, {"verb2", "Verb 2", "B 17", -17.5f, -12, 100, 0}, {"verb3", "Verb 3", "B 13", -17, -9, 100, 0},
  {"slap", "Slap Delay", "B 21", -60, -12, 129, 0}, {"delay1", "Delay 1", "B 19", -60, -12, 422, 0}, {"delay3", "Delay 3", "B 23", -13.2f, -13.2f, 316, 0},
  {"band", "Band", "B 51", 0, 0, 0, 2}, {"vocals", "Vocals", "B 53", -3.5f, -3.5f, 0, 2, 2}, {"extra", "Extra", "B 55", -6.9f, -6.9f, 0, 1, 2}, {"master", "Master Aux", "B 41", 0, 0, 0, 0}};
static const float SEND_ON[SD_COUNT] = {0, -14, -9, -8, -10, -10, -12};  // level a send starts at when switched on
static const float VOX_SENDS[SD_COUNT] = {-60, -10, -60, -60, -10, -10, -60};  // Vocals feeds Verb 1, Delay 1 and Slap Delay

struct RoleDef {
  const char* name; int group; float hpf;
  float f1, g1, q1, f2, g2, q2, f3, g3, q3, shF, shG;  // three bells and a high shelf
  float cThr, cRat, cAtt, cRel;
  float expDepth;            // how far a channel is pulled down when nobody is using it (dB)
  float target;              // mix level in worship (dB RMS)
  float hall, room;          // reverb sends (dB)
  float width;               // spread for several of the same thing
};
// Low cut, EQ and compressor of every type are the church's own, read out of its Logic template (0.22). Logic narrows an EQ dip the harder it
// cuts; lq() turns the Q shown in Logic into the real one (fitted to the EQ pictures in the template). Compressor thresholds are
// Logic's own numbers, at the mic: control() moves them along with the level ChurchMix adds in front, so they always mean the same thing.
static constexpr float lq(float q, float g) { return q * (1 + .3f * g); }
static const RoleDef ROLES[R_COUNT] = {
  {"Off",              G_ETC,   20, 0,0,1, 0,0,1, 0,0,1, 0,0, 0,1,10,100, 0, -120, -120,-120, 0},
  {"Lead vocal",       G_LEAD, 226, 400,-10,lq(.18f,10), 900,0,1, 3000,-6.5f,lq(.79f,6.5f), 10000,0, -35,2.1f,15,51, 14, -18.1f, -11,-26, 0},
  {"Background vocal", G_VOX,  226, 400,-10,lq(.18f,10), 900,-1,lq(.3f,1), 3000,-6.5f,lq(.79f,6.5f), 7500,1, -35,2.1f,15,51, 16, -25.5f, -8.5f,-26, .6f},
  {"Choir",            G_VOX,  226, 400,-10,lq(.18f,10), 900,0,1, 3000,-6.5f,lq(.79f,6.5f), 9000,0, -35,2.1f,15,51, 10, -24.6f, -8.5f,-120, .8f},
  {"Pastor",           G_SPEECH, 198, 400,-9.5f,lq(.31f,9.5f), 1000,0,1, 3100,-2.5f,lq(.64f,2.5f), 9000,0, -20.5f, 25, 5, 10, 12, -20, -120,-120, 0},
  {"Host / speech",    G_SPEECH,230, 400,-9.5f,lq(.31f,9.5f), 1000,0,1, 3100,-2.5f,lq(.64f,2.5f), 9000,0, -40, 5, 15, 150, 16, -20, -120,-120, 0},
  {"Baptism mic",      G_SPEECH, 120,300, 0,.9f, 1000, 0,1.2f, 3200, 0,1, 9000,0, -20, 2.1f, 15, 51, 20, -20, -120,-120, 0},
  {"Kick",             G_DRUMS, 20, 386,-22,lq(.14f,22), 4560,-6,lq(.35f,6), 9900,4,lq(.35f,4), 9000,0, -15,5,15,460, 80, -24.5f, -120,-120, 0},
  {"Snare",            G_DRUMS, 83, 126,3,lq(.6f,3), 406,-13.5f,lq(.14f,13.5f), 8900,9,lq(.35f,9), 9000,0, -6.5f,5,3,350, 80, -24.4f, -20,-9, 0},
  {"Tom",              G_DRUMS, 70, 510,-15,lq(.14f,15), 1220,0,1, 4960,-4.5f,lq(.71f,4.5f), 9000,0, -12.5f,4.1f,14,260, 80, -27, -28,-11, .5f},
  {"Overhead/cymbals", G_DRUMS,120, 476,-3.5f,lq(.71f,3.5f), 1000,0,1, 3700,-5,lq(.48f,5), 11000,0, -25,8,15,150, 3, -29.6f, -120,-16, .9f},
  {"Bass",             G_BASS,  20, 260,0,1, 750,-3,lq(.41f,3), 2460,-2,lq(.3f,2), 6000,0, -24.5f,4.8f,10,460, 0, -24.4f, -120,-120, 0},
  {"Electric guitar",  G_GTR, 120, 510,-3,lq(.88f,3), 860,-4.5f,lq(.33f,4.5f), 2160,-6.5f,lq(.41f,6.5f), 9000,0, -26,4.1f,20,5, 0, -27.5f, -12,-17, .65f},
  {"Acoustic guitar",  G_GTR, 132, 340,-5.5f,lq(.88f,5.5f), 770,-7,lq(.6f,7), 5000,0,1, 10000,0, -34,4.8f,10,460, 0, -27.5f, -18,-24, .45f},
  {"Piano",            G_KEYS, 120, 380,-4.5f,lq(.48f,4.5f), 900,0,1, 2000,-7,lq(1.1f,7), 9000,0, -35,2.1f,3.5f,100, 0, -26, -15,-120, .5f},
  {"Keys / pads",      G_KEYS, 120, 380,-4.5f,lq(.48f,4.5f), 1000,0,1, 4160,-3.5f,lq(1.1f,3.5f), 9000,0, -37,2.1f,98,180, 0, -28, -14,-120, .8f},
  {"Tracks",           G_ETC,   35, 300,-1.5f,1, 1000,0,1, 3000,-1,1, 9000,0, -20,2,20,200, 0, -28, -120,-120, .9f},
  {"Room / crowd mic", G_ETC, 300, 206,-10.5f,lq(.14f,10.5f), 1320,-4.5f,lq(.64f,4.5f), 4400,-6,lq(.54f,6), 9000,0, -30.5f,2.1f,50,460, 14, -36, -120,-120, 1},
  {"Other instrument",            G_ETC,  115, 300,0,1, 1000,0,1, 3000,0,1, 9000,0, -20,2.1f,15,51, 0, -30, -22,-120, 0},
  {"Video / computer",  G_ETC, 20, 300,0,1, 1000,0,1, 3000,0,1, 9000,0, -20, 2.1f, 15, 51, 3, -29, -120,-120, 0},
  {"Hi-hat",           G_DRUMS,580, 840,-8.5f,lq(.35f,8.5f), 1000,0,1, 3700,-6,lq(.48f,6), 11000,0, -18,4.1f,8,260, 3, -29.6f, -120,-60, 0},
  {"Floor tom",        G_DRUMS, 51, 510,-16,lq(.14f,16), 1220,-2,lq(.71f,2), 4960,-4.5f,lq(.71f,4.5f), 9000,0, -12.5f,4.1f,14,260, 80, -26.6f, -28,-11, .5f},
  {"Pastor lapel mic",           G_SPEECH,230, 400,-9.5f,lq(.31f,9.5f), 1000,0,1, 3100,-2.5f,lq(.64f,2.5f), 9000,0, -40, 5, 15, 150, 12, -20, -120,-120, 0},
};
// The rest of the template's channel settings. lo2: the low cut is a gentle one. hc: high cut in Hz, hc2: a gentle one. sub: stands in for the SubBass plug-in on the kick, dB at 62 Hz
struct Shape { bool lo2; float hc; bool hc2; float sub; };
inline Shape shapeOf(int r) { switch (r) { case R_KICK: return {false, 0, false, 3.5f}; case R_BASS: return {false, 3360, false, 0}; case R_EGTR: return {true, 6500, false, 0}; case R_AGTR: return {true, 9900, true, 0};
  case R_PIANO: case R_KEYS: case R_OTHER: case R_ROOM: case R_PASTOR: case R_SPEECH: case R_LAV: case R_BAPTISM: case R_VIDEO: return {true, 0, false, 0}; default: return {false, 0, false, 0}; } }
// The drum gates of the template. They listen to the raw mic, and only to the part of the sound between lo and hi, so a voice or a cymbal does not open them.
struct DrumGate { float thr, lo, hi, hold, rel; };
inline DrumGate gateOf(int r) { switch (r) { case R_KICK: return {-22, 20, 440, 50, 109}; case R_SNARE: return {-30, 120, 1000, 40, 99}; case R_TOM: return {-14, 95, 1400, 200, 234}; case R_FLOOR: return {-16, 95, 1400, 200, 234}; default: return {0, 0, 0, 100, 150}; } }
inline int kin(int r) { return r == R_FLOOR ? R_TOM : r == R_HAT ? R_OH : r; }  // counted together
// Which shared effects a new channel of this type feeds. Same pattern as the template.
inline float sendFor(int r, int k) {
  r = r == R_FLOOR ? R_TOM : r;
  if (k == SD_D2) return r == R_SNARE || r == R_TOM ? 0 : -60;
  if (k == SD_V2) return r == R_SNARE ? -9 : r == R_TOM ? -11 : -60;
  if (k == SD_V1) return r == R_AGTR || r == R_PIANO ? -14 : r == R_OTHER ? -20 : -60;
  return -60;
}
// Fixed gain after the compressor, so that in a normal service Auto's faders sit where the church's own Logic faders sit (photos of 21 December):
// kick 0, lead -4, bass -10, pastor 0. It never changes on its own, so what is left above a fader is real headroom.
static const float MAKEUP[R_COUNT] = {0, 18.4f, 10.8f, 9.7f, 10.5f, 15, 9, 2.5f, 17.4f, 6.2f, 3.9f, 9.3f, 9.3f, 9, 14.5f, 7, 6, -3, 5, 0, 3.9f, 7.7f, 15};
static const float AUTO_TOP = 2;      // Auto never pushes a fader higher than this
static const float SPEECH_RIDE = 3;   // dB Auto lifts a speaker who gets softer. More would bring up the room and make the mic ring
inline bool isSpeech(int r) { return r == R_PASTOR || r == R_SPEECH || r == R_BAPTISM || r == R_LAV; }
inline bool isSinger(int);
inline bool isVoice(int r) { return isSpeech(r) || isSinger(r); }
inline bool isSinger(int r) { return r == R_LEAD || r == R_BGV || r == R_CHOIR; }
inline bool isInstr(int r) { return (r >= R_KICK && r <= R_TRACKS) || r == R_OTHER || r == R_HAT || r == R_FLOOR; }

struct RingHunter {  // finds a steady single tone with no harmonics (feedback) and notches it
  static const int N = 4096; static constexpr float SPAN = 14, MARG = 16, LOW = 280, SHARP = 12, STEADY = .25f;
  float buf[N]; int pos = 0; float sr = 48000;
  std::complex<float> fx[N], tw[N / 2]; float win[N]; float mag[N / 2];
  struct Cand { int hits = 0; } cand; static const int H = 18; float hist[H][N / 2], low[N / 2], span[N / 2]; int hp = 0, seen = 0;
  struct Notch { Biquad q; float f = 0; float depth = 0, want = 0; float age = 0; } n[4];
  void init(float s) {
    sr = s; memset(buf, 0, sizeof buf);
    for (int i = 0; i < N; i++) win[i] = .5f - .5f * cosf(2 * PI_F * i / N);
    for (int i = 0; i < N / 2; i++) tw[i] = std::polar(1.f, -2 * PI_F * i / N);
  }
  void analyse() {
    for (int i = 0, j = 0; i < N; i++) { fx[j] = buf[i] * win[i]; int m = N >> 1; while (m >= 1 && (j & m)) { j ^= m; m >>= 1; } j |= m; }
    for (int len = 2; len <= N; len <<= 1) for (int i = 0; i < N; i += len) for (int k = 0; k < len / 2; k++) {
      auto u = fx[i + k], v = fx[i + k + len / 2] * tw[k * (N / len)]; fx[i + k] = u + v; fx[i + k + len / 2] = u - v; }
    for (int i = 0; i < N / 2; i++) mag[i] = pow2db(std::norm(fx[i]) / (N * N / 16.f));
    memcpy(hist[hp], mag, sizeof mag); hp = (hp + 1) % H; if (seen < H) { seen++; return; }
    // a voice moves around; feedback sits on one frequency. Look at what never went away.
    for (int i = 1; i < N / 2 - 1; i++) { float a0 = 0, a1 = 0, a2 = 0, hi = -200; for (int h = 0; h < H; h++) { float m = std::max(hist[h][i], std::max(hist[h][i - 1], hist[h][i + 1])); hi = std::max(hi, m); if (m < a0) { a2 = a1; a1 = a0; a0 = m; } else if (m < a1) { a2 = a1; a1 = m; } else a2 = std::min(a2, m); }
      low[i] = a2; span[i] = hi - a2; }  // third lowest: a voice crossing the ring may cancel it for a moment
    low[0] = low[N / 2 - 1] = -140; int lo = (int)(LOW * N / sr), top = (int)(9000 * N / sr), best = 0; float bestV = MARG, bestF = 0;
    int needles = 0, last = -99;
    for (int i = lo; i < top; i++) { if (low[i] < -66 || span[i] > SPAN || low[i] < low[i - 1] || low[i] < low[i + 1]) continue; if (low[i] - std::max(low[std::max(1, i - 6)], low[i + 6]) < SHARP) continue;
      float around = 0; for (int d = 8; d < 32; d++) around += low[std::max(1, i - d)] + low[i + d]; around /= 48; if (low[i] - around < MARG) continue; if (i - last > 4) needles++; last = i;
      float f[H], mean = 0; for (int h = 0; h < H; h++) { float* m = hist[h]; int k = i; if (m[k - 1] > m[k]) k--; else if (m[k + 1] > m[k]) k++; float l = m[k - 1], c = m[k], r = m[k + 1], den = l - 2 * c + r; f[h] = k + (fabsf(den) > .01f ? clampf(.5f * (l - r) / den, -1, 1) : 0); }
      std::sort(f, f + H); for (int h = 4; h < H - 4; h++) mean += f[h] / (H - 8); if (f[H - 5] - f[4] > STEADY) continue;  // a voice wavers, feedback does not
      if (low[i] - around > bestV) { bestV = low[i] - around; best = i; bestF = mean; } }
    if (needles > 3) best = 0;  // many steady tones at once is a held vowel or an instrument
    bool ring = best > 0;
    if (ring) { auto near = [&](int b) { float m = -140; for (int i = std::max(1, b - 2); i <= std::min(N / 2 - 1, b + 2); i++) m = std::max(m, low[i]); return m; };
      auto stands = [&](int b) { float ar = 0; for (int d = 8; d < 24; d++) ar += low[std::max(1, b - d)] + low[std::min(N / 2 - 1, b + d)]; return near(b) > ar / 32 + 12 && near(b) > low[best] - 30; };
      if (stands(best * 2) || stands(best / 2) || stands(best * 3 / 2) || stands(best / 3)) ring = false; }
    if (ring) { cand.hits = 9; }
    else cand.hits = 0;
    if (cand.hits >= 9) {  // a steady lone tone for about 0.6 s
      float f = bestF * sr / N; int slot = 0; float oldest = -1;
      for (int i = 0; i < 4; i++) {
        if (n[i].want < 0 && fabsf(n[i].f - f) < f * .04f) { n[i].want = std::max(-24.f, n[i].want - 6); n[i].age = 0; seen = 0; return; }
        float a = n[i].want == 0 ? 1e6f : n[i].age; if (a > oldest) { oldest = a; slot = i; } }
      n[slot].f = f; n[slot].want = -12; n[slot].age = 0; n[slot].depth = 0; seen = 0;
    }
  }
  inline float run(float x) {
    buf[pos++] = x; if (pos == N) { analyse(); memmove(buf, buf + N / 2, sizeof(float) * N / 2); pos = N / 2; }
    for (auto& k : n) if (k.depth < 0) x = k.q.run(x);
    return x;
  }
  void tick(float dt) { for (auto& k : n) { if (k.f == 0) continue; k.age += dt; if (k.age > 60) k.want = 0; float d = slew(k.depth, k.want, 1.f * dt, 60 * dt); if (d != k.depth) { k.depth = d; k.q.peak(sr, k.f, d, 14); } } }
  int active() const { int a = 0; for (auto& k : n) a += k.depth < -1; return a; }
};

struct Reverb {  // 8-line feedback network
  std::vector<float> d[8], pre; int p[8] = {}, pp = 0; float g[8], lp[8] = {}, damp = .35f; Biquad hp, lpq;
  float t60_ = 1, sr_ = 48000; void time(float k) { for (int i = 0; i < 8; i++) g[i] = powf(10.f, -3.f * d[i].size() / (sr_ * t60_ * k)); }
  void init(float sr, float t60, float size, float preMs, float dampen) {
    sr_ = sr; t60_ = t60;
    const float ms[8] = {29.7f, 37.1f, 41.1f, 43.7f, 53.3f, 59.9f, 67.7f, 73.1f}; damp = dampen;
    for (int i = 0; i < 8; i++) { int n = (int)(ms[i] * size * sr / 1000) | 1; d[i].assign(n, 0); g[i] = powf(10.f, -3.f * n / (sr * t60)); }
    pre.assign(std::max(1, (int)(preMs * sr / 1000)), 0); hp.hp(sr, 220); lpq.lp(sr, 7500);
  }
  inline void run(float x, float& L, float& R) {
    float in = pre[pp]; pre[pp] = lpq.run(hp.run(x)); if (++pp == (int)pre.size()) pp = 0;
    float o[8], s = 0; for (int i = 0; i < 8; i++) { lp[i] += (1 - damp) * (d[i][p[i]] - lp[i]); o[i] = lp[i] * g[i]; s += o[i]; }
    s *= .25f;
    for (int i = 0; i < 8; i++) { d[i][p[i]] = in * ((i & 1) ? -.5f : .5f) + o[i] - s + 1e-20f; if (++p[i] == (int)d[i].size()) p[i] = 0; }
    L += .85f * (o[0] - o[2] + o[4] - o[6]); R += .85f * (o[1] - o[3] + o[5] - o[7]);
  }
};

struct Delay {  // stereo echo; with bounce the repeats swap sides
  std::vector<float> a, b; int p = 0; float t = 4800, want = 4800, fb = .3f; bool bounce = false; Biquad hp, lp;
  void init(float sr, float ms, float f, bool bo) { a.assign((size_t)(sr * 1.3f), 0); b = a; t = want = ms * sr / 1000; fb = f; bounce = bo; hp.hp(sr, 200); lp.lp(sr, 4500); }
  inline float tap(const std::vector<float>& d) const { int N = (int)d.size(); float q = p - t; if (q < 0) q += N; int i = (int)q; float f = q - i; i %= N; return d[i] + f * (d[(i + 1) % N] - d[i]); }
  inline void run(float x, float& L, float& R) { t += .0002f * (want - t); float u = tap(a), v = tap(b); x = lp.run(hp.run(x)); a[p] = x + fb * (bounce ? v : u) + 1e-20f; b[p] = (bounce ? 0 : x) + fb * (bounce ? u / std::max(fb, .05f) : v) + 1e-20f; if (++p == (int)a.size()) p = 0; L += u; R += v; }
};

struct BusFx {  // tone, compression and exciter of one shared channel
  Biquad eq[2][4], xh[2]; Comp cp; float mk = 1, ex = 0; bool on = false, tone = false; int seen = -1; float gain = -1;
  void set(float sr, const float* v, bool drums = false) {  // low, mud, clarity, air, comp, exciter
    tone = v[0] || v[1] || v[2] || v[3]; for (int c = 0; c < 2; c++) { eq[c][0].shelf(sr, 120, v[0], false); eq[c][1].peak(sr, 350, v[1], .9f); eq[c][2].peak(sr, 3000, v[2], .8f); eq[c][3].shelf(sr, 8000, v[3], true); xh[c].hp(sr, 4000); }
    cp.set(sr, -8 - v[4] * 1.5f, v[4] > 0 ? 4.1f : 1.f, drums ? 10 : 3, drums ? 740 : 660); mk = db2lin(v[4] * .3f); ex = v[5] * .1f; on = tone || v[4] > 0 || ex > 0; if (v[4] <= 0) cp.gr = cp.env = 0; }
  inline void run(float& l, float& r) { if (!on) return; if (tone) for (int i = 0; i < 4; i++) { l = eq[0][i].run(l); r = eq[1][i].run(r); }
    if (cp.ratio > 1) { float g = cp.gain(std::max(fabsf(l), fabsf(r))) * mk; l *= g; r *= g; } if (ex > 0) { l += ex * .15f * tanhf(xh[0].run(l) * 9); r += ex * .15f * tanhf(xh[1].run(r) * 9); } }
};

struct Limiter {  // look-ahead: output never passes the ceiling
  int N = 256; std::vector<float> dl, dr, box, qv; std::vector<long> qi; int p = 0; long t = 0; int qh = 0, qn = 0; double sum = 0; float rel = 0, held = 1, ceil = .8f, gr = 0;
  void init(float sr, float ceilDb) { N = (int)(sr * .005f); dl.assign(N, 0); dr.assign(N, 0); box.assign(N, 1); qv.assign(N + 2, 0); qi.assign(N + 2, 0); sum = N; rel = 1 - expf(-1.f / (sr * .12f)); ceil = db2lin(ceilDb); }
  inline void run(float& L, float& R) {
    float pk = std::max(fabsf(L), fabsf(R)), g = pk > ceil ? ceil / pk : 1; int Q = N + 2;
    while (qn && qv[(qh + qn - 1) % Q] >= g) qn--;
    qv[(qh + qn) % Q] = g; qi[(qh + qn) % Q] = t; qn++;
    while (qi[qh] <= t - N) { qh = (qh + 1) % Q; qn--; }
    float m = qv[qh]; held = m < held ? m : std::min(m, held + (1 - held) * rel);
    sum += held - box[p]; box[p] = held; float a = (float)(sum / N);
    float oL = dl[p] * a, oR = dr[p] * a; dl[p] = L; dr[p] = R; if (++p == N) { p = 0; double s = 0; for (float b : box) s += b; sum = s; }
    t++; gr = 1 - a; L = clampf(oL, -ceil, ceil); R = clampf(oR, -ceil, ceil);
  }
};

// GOLD STANDARD: see MIXING STANDARD.md before changing any of this, then run tools/check_standard.py.
// Tone and width measured from official 30-second previews of 24 UPPERROOM live songs: ten credited to mix engineer Brandon Meyer
// (UPPERROOM's audio director and co-founder of AudioLink), and the rest of the same album (1350). The balance below (BAND_UP, bass
// level) comes from splitting those songs into vocals, drums, bass and the rest, measured the same way as ChurchMix's own output.
static const float BAND_UP = 2.4f;  // how far the band sits up in worship, dB
static const float SPEECH_OVER = 10;  // dB a speaker stays over all the singers together, the leader included, even if a fader is held up by hand
static const float VIDEO_UNDER = 22;  // dB the computer (iMac) drops under a speaker
static const float LEAD_OVER = 6;   // dB the leader stays over all the backing singers together, moment by moment
struct Reference {
  static const int NB = 8; const float f[NB] = {90, 180, 350, 700, 1400, 2800, 5600, 10500};
  const float want[NB] = {-7.1f, -7.0f, -7.2f, -7.6f, -9.8f, -11.5f, -15.6f, -19.6f}; const float side = -4.9f;  // band balance (dB), side/mid (dB)
  Biquad m[2][NB], eq[2][NB]; double acc[NB] = {}, mid = 0, sid = 0; float p[NB] = {}, g[NB] = {}, pm = 0, ps = 0, wide = .6f, wideNow = 0, sr = 48000; std::vector<float> d; int dp = 0; Biquad dh, dl;
  void init(float s) { sr = s; for (int i = 0; i < NB; i++) for (int c = 0; c < 2; c++) { m[c][i].band(sr, f[i], 1.4f); eq[c][i].flat(); } d.assign((int)(sr * .013f), 0); dh.hp(sr, 220); dl.lp(sr, 9000); }
  // adds width that disappears cleanly when a phone plays the stream in mono
  inline void widen(float& l, float& r) { float x = d[dp]; d[dp] = dl.run(dh.run(.5f * (l + r))); if (++dp == (int)d.size()) dp = 0; float sd = .5f * (l - r) * wideNow * .55f; l += wideNow * x + sd; r -= wideNow * x + sd; }
  inline void run(float& l, float& r) { for (int i = 0; i < NB; i++) { l = eq[0][i].run(l); r = eq[1][i].run(r); } for (int i = 0; i < NB; i++) { float a = m[0][i].run(l), b = m[1][i].run(r); acc[i] += a * a + b * b; } float x = l + r, y = l - r; mid += x * x; sid += y * y; }
  void tick(float dt, bool learn, bool music, float amount) {
    float a = dt / 12, tot = 1e-12f; for (int i = 0; i < NB; i++) { if (learn) p[i] += a * ((float)acc[i] - p[i]); acc[i] = 0; tot += p[i]; }
    if (learn) { pm += a * ((float)mid - pm); ps += a * ((float)sid - ps); } mid = sid = 0;
    if (learn) { wide = clampf(wide + .03f * dt * clampf(side - (pow2db(ps) - pow2db(pm)), -4, 4), 0, 1.f); }
    wideNow = slew(wideNow, music ? wide * amount : 0, .3f * dt, .3f * dt); 
    for (int i = 0; i < NB; i++) { float t = 0;  // speech keeps its own clear tone
      if (music) { float e = want[i] - pow2db(p[i] / tot); t = learn ? clampf(g[i] + clampf(e, -5, 5) * .05f * dt, i > 4 ? -3 * amount : -5 * amount, 4 * amount) : g[i]; }
      float n = music && learn ? t : slew(g[i], music ? g[i] : 0, 1.5f * dt, 1.5f * dt); if (n != g[i]) { g[i] = n; for (int c = 0; c < 2; c++) eq[c][i].peak(sr, f[i], n, 1.1f); } }
  }
};

// Spreads guitars, keys and pads out to the sides and leaves the middle to the singers, the bass and whoever is speaking.
// It opens up the real left/right difference first, then adds a smeared copy of the middle, opposite on each side: that copy cancels
// itself in mono, so on a one-speaker phone the instruments are simply a little softer, never hollow.
struct Spread {
  static constexpr float GOAL = 3.0f;  // side against middle, dB
  struct AP { std::vector<float> b; int p = 0; void init(int n) { b.assign(n, 0); } inline float run(float x) { float d = b[p], v = x + .6f * d; b[p] = v; if (++p == (int)b.size()) p = 0; return d - .6f * v; } } a[4];
  Biquad hp, sh[2]; float amt = 0, now = 0, k = 1, kNow = 1, open = 1; double pm = 0, ps = 0, pd = 0, pc = 0; float am = 0, as = 0, ad = 0, ac = 0;
  void init(float sr) { const float ms[4] = {3.1f, 5.3f, 8.9f, 13.7f}; for (int i = 0; i < 4; i++) a[i].init((int)(sr * ms[i] * .001f)); hp.hp(sr, 160); }
  inline void run(float& l, float& r) { float m = .5f * (l + r), s = .5f * (l - r), x = hp.run(m) + 1e-18f; for (auto& q : a) x = q.run(x); pm += m * m; ps += s * s; pd += x * x; pc += x * s; float y = (s * open + x * now) * kNow; m *= kNow; l = m + y; r = m - y; }
  void tick(float dt, float want) {
    float a1 = std::min(1.f, dt / 3); am += a1 * ((float)pm - am); as += a1 * ((float)ps - as); ad += a1 * ((float)pd - ad); ac += a1 * ((float)pc - ac); pm = ps = pd = pc = 0; if (am + as < 1e-7f) return;
    float o = 1 + .5f * want, goal = am * db2lin(GOAL) * db2lin(GOAL), A = ad + 1e-9f, B2 = o * ac, C2 = o * o * as - goal, disc = B2 * B2 - A * C2;  // how much smear reaches the goal
    float g = C2 >= 0 ? 0 : clampf((-B2 + sqrtf(std::max(0.f, disc))) / A, 0, 1.5f) * want; if (C2 > 0) o = std::max(1.f, sqrtf(goal / (as + 1e-9f)));
    float after = am + o * o * as + g * g * ad + 2 * o * g * ac; k = powf(clampf((am + as) / (after + 1e-9f), .1f, 1), .1f);  // the middle keeps nearly all its level, so nothing thins out in mono
    now = slew(now, g, .4f * dt, .4f * dt); open = slew(open, o, .4f * dt, .4f * dt); kNow = slew(kNow, k, .3f * dt, .3f * dt); }
};

struct ChanCtl {  // set from the UI
  std::atomic<float> fx[X_COUNT], mLev{-120}, mThr{-120}, mGate{0}, mRing[4]; std::atomic<float> mUnd{0}, mPlace{-120}; std::atomic<int> mSet{0}, mMiss{0};
  std::atomic<bool> frozen{false};  // by hand only because Auto mix was switched off: nobody has touched this fader since
  std::atomic<int> src{0}; std::atomic<bool> solo{false}, panAuto{true}; std::atomic<float> pan{0}, mGr{0}, mPan{0}; std::atomic<float> tw[T_COUNT]; std::atomic<int> dirty{0}, pair{-1};  // pair: the other half of a stereo source
  std::atomic<bool> deskMute{false}; std::atomic<float> gainStep{0};  // preamp change reported by the mixer, dB
  std::atomic<float> snd[SD_COUNT], taste{0}, tasteS{0}, mBase{-120}, mBaseS{-120}, mHeard{0}, mHand{0}; std::atomic<int> tn{0}, tnS{0}, moved{0}, handScene{0};  // taste: what the saved ideal mix adds to Auto. mBase: where Auto alone would put the fader
  ChanCtl() { for (auto& f : fx) f = FX_AUTO; for (auto& f : mRing) f = 0; for (auto& t : tw) t = 0; for (auto& t : snd) t = -60; }
  std::atomic<int> role{R_OFF}; std::atomic<bool> mute{false}, manual{false}; std::atomic<float> fader{-10}, nudge{0};
  std::atomic<float> ref{-120};  // learned mic level, remembered between runs
  std::atomic<float> mIn{-120}, mOut{-120}, mGain{-120}; std::atomic<bool> mActive{false}; std::atomic<int> mNotch{0};
};
enum { BV_LOW, BV_MUD, BV_PRES, BV_AIR, BV_COMP, BV_EXC, BV_COUNT };
struct BusCtl { std::atomic<float> fader{0}, v[BV_COUNT], len{100}, m{-120}, gr{0}; std::atomic<bool> mute{false}; std::atomic<int> dirty{0}; };
struct Controls {
  ChanCtl ch[MAXCH]; BusCtl bus[B_COUNT]; std::atomic<float> vsnd[SD_COUNT], follow{100};
  void busHome() { for (int b = 0; b < B_COUNT; b++) { auto& u = bus[b]; u.fader = BUSES[b].home; for (auto& x : u.v) x = 0; u.v[BV_EXC] = BUSES[b].exc; u.v[BV_COMP] = BUSES[b].comp; u.len = BUSES[b].len; u.mute = false; u.dirty++; } for (int k = 0; k < SD_COUNT; k++) vsnd[k] = VOX_SENDS[k]; }
  std::atomic<bool> soloPhones{false}, compare{false}, lockSolo{false};  // soloPhones: solo is heard only on the listening device and can never reach the stream
  std::atomic<bool> autoOn{true}, outMute{false}, silent{false};  // silent: Logic makes the sound now
  std::atomic<float> sent{0}, mDuck{0}, mSing{0}, mVid{0}; std::atomic<int> sceneForce{-1}; std::atomic<int> relearn{0};
  std::atomic<float> verb{0}, under{0}, band{0}, loud{-16}, match{70}, wide{100};
  std::atomic<float> mL{-120}, mR{-120}, lufs{-120}, limGr{0}; std::atomic<int> scene{S_IDLE};
  std::atomic<float> master{0};
  Controls() { busHome(); for (int i = 0; i < MAXCH; i++) ch[i].src = i; }
};

// The Multipressor on every voice in the template: four bands, each squeezed about 2 to 1 on its own, so no part of a voice jumps out.
struct Multi {
  Biquad lp[3][2]; Comp cp[4]; float env[4] = {}, thr = 0;
  void set(float sr) { const float f[3] = {240, 1500, 8400}; for (int i = 0; i < 3; i++) { lp[i][0].lp(sr, f[i], .5f); lp[i][1].flat(); } const float r[4] = {2.51f, 2.02f, 2.02f, 2.02f}, rel[4] = {200, 100, 100, 50}; for (int i = 0; i < 4; i++) cp[i].set(sr, 0, r[i], i ? 49 : 61, rel[i]); }
  void level(float base) { const float t[4] = {-29.5f, -24, -31, -31.5f}; for (int i = 0; i < 4; i++) cp[i].thr = t[i] + base; }
  inline float run(float x) { float y = 0, rest = x; for (int i = 0; i < 4; i++) { float b = i < 3 ? lp[i][0].run(rest) : rest; rest -= b; float a = fabsf(b); env[i] += (a > env[i] ? .05f : .002f) * (a - env[i]); y += b * cp[i].gain(env[i]); } return y; }
};

struct Strip {
  int role = -1; Biquad hpf[2], eq[4], user[4], sib; int dirtySeen = -1; RingHunter ring; Comp c1, c2; float sibEnv = 0, sibK = 0, fastEnv = 0;
  float gAcc = 0, cT1 = 0, cT2 = 60, off = 0; bool first = false; Multi multi; bool mp = false;  // cT1, cT2: compressor thresholds at the mic. first: the compressor comes before the EQ, as on the drums. off: level inside minus level at the mic
  bool locked = false, fix = false; float lockT = 0, tryT = 0, lockAge = 0, offT = 0, bvG = 0, und = 0, undL = 0;  // locked: Auto has found this channel's level and leaves it alone. und: what is taken off under a speaker or the leader, without moving the fader
  float phG = 0, trimDb = 0, trim = 1, ref = -120, noise = -90, activeT = 0, idleT = 1e3f, expDb = 0, longP = 0, autoDb = -10, sceneDb = 0, guard = 0, faderDb = -60, gain = 0, panL = .7f, panR = .7f, toL = -1, toR = -1;
  double inP = 0, outP = 0; float inPk = 0; int n = 0; float inDb = -120, outDb = -120; bool active = false, everActive = false, bleed = false; float hold = 0;
  float w[MAXCH], envP = 0, pkA = -120, pkB = -120, pkRef = -120, longSafe = 0, dropT = 0, used = 0, longT = 0, longRef = -120, eDb = -70, mean = -70, var = 1, cov[MAXCH] = {}; int pkN = 0; Biquad det; float bal = NAN, joint = -120; int src = -2;  // bal: how much this side of a stereo pair is lifted to match the other
  bool dbl = false; float dly[2048] = {}; int dp = 0; float x = 0, sg[SD_COUNT] = {}; bool byHand = false; float glide = 0, useDb = -10, baseAvg = -120, baseAvgS = -120, heardT = 0, heardS = 0, handT = 0; int movedSeen = 0; float mk = 1, setT = 0, mid = 0, ringCap = 99, ringT = 0; int rings = 0; bool rang = false;
  float depth = 0, gThr = 0, gLow = 0, gFloor = 1, gAtt = 0, gRel = 0, gEnv = 0, gG = 1, sThr = .028f, sMin = .4f, levPk = 0; int gHold = 0, gLeft = 0; bool gHand = false, ringOn = true;  // plug-in windows
  Biquad kH, kL, hc[2], sub, low; bool dg = false, drum = false; bool plain = false; float gt0 = 0, kThr = 1, kLow = 1, kPk = 0, hist[16] = {}, missT = 0; int hp2 = 0, miss = 0;  // drum gate: kH, kL what it listens to.
};

static inline float soft(float x, float t) { float a = fabsf(x); if (a <= t) return x; float y = t + (1 - t) * .55f * tanhf((a - t) / ((1 - t) * .55f)); return x < 0 ? -y : y; }

struct Engine {
  float sr = 48000; Controls& c; std::unique_ptr<Strip[]> s{new Strip[MAXCH]}; int nch = 0;
  Reverb hall, room, burst; Delay slap, dly1, dly3; BusFx fx[B_COUNT]; float bg[B_COUNT] = {}, bpk[B_COUNT] = {}, vs[SD_COUNT] = {}, gateEnv = 0, gateG = 0; int gateN = 0, gateHold = 0; double bandN = 0, leadN = 0; float bandShortN = 0, leadShortN = 0; bool wasAuto = true, ticked = false;
  Limiter lim; Reference ref; Spread spread; Comp drumPar, bandGlue, mstGlue, fat; float dense = 0; Biquad mLow[2], mAir[2], kA[2], kB[2], bLow[2];
  int scene = S_IDLE; float talk = 0, speechHold = 0, musicHold = 0, singHold = 0, quietT = 0, duck = 0, duckG = 1; int relearnSeen = 0; float songP = 0, crowdUp = 0;
  float levDb[S_COUNT] = {0, 0, 3, 0}, lev = 0, levG = 1; double kP = 0; float kShort = 0, pkL = 0, pkR = 0; int ctlN = 0, ctlLen = 480;
  float leadShort = 0, bandShort = 0; double bandP = 0, leadP = 0; float outG = 1, bandWarm = 0;

  Engine(Controls& C) : c(C) {}
  void init(float rate, int channels) {
    sr = rate; nch = std::min(channels, MAXCH); ctlLen = (int)(sr * .01f);
    hall.init(sr, 2.6f, 1.35f, 35, .38f); room.init(sr, .75f, .55f, 8, .3f); burst.init(sr, .55f, .42f, 4, .2f); slap.init(sr, 129, .12f, false); dly1.init(sr, 422, .35f, true); dly3.init(sr, 316, .3f, true); for (int b = 0; b < B_COUNT; b++) bg[b] = busGain(b); lim.init(sr, -1.5f);
    ref.init(sr); spread.init(sr); drumPar.set(sr, -34, 8, 3, 120); bandGlue.set(sr, -20, 2, 30, 250); fat.set(sr, -30, 5, 4, 180); mstGlue.set(sr, -18, 1.8f, 30, 200);
    for (int i = 0; i < 2; i++) { mLow[i].shelf(sr, 90, .8f, false); mAir[i].shelf(sr, 11000, 1.2f, true); bLow[i].peak(sr, 300, -1, .8f);
      kA[i].shelf(sr, 1500, 4, true); kB[i].hp(sr, 38, .5f); }
    for (int i = 0; i < nch; i++) { s[i].ring.init(sr); float r = c.ch[i].ref; s[i].ref = r; }
  }
  float busGain(int b) const { auto& u = c.bus[b]; float f = u.fader; return u.mute || f <= -59.5f ? 0 : db2lin(b == B_MASTER ? std::min(0.f, f) : f - BUSES[b].zero); }
  void setup(int i, int r) {
    Strip& t = s[i]; const RoleDef& d = ROLES[r];
    if (t.src >= 0 && c.ch[i].src == t.src && t.role != r && isSinger(t.role) && isSinger(r) && t.ref > -100) {  // someone else leads now: same mic, same voice, so keep everything learned and glide to the new place
      float dm = MAKEUP[r] - MAKEUP[t.role]; t.mk = db2lin(MAKEUP[r]); t.gain *= db2lin(-dm); t.longP *= powf(10.f, dm * .1f); t.outDb += dm; t.faderDb -= dm; if (c.ch[i].manual) c.ch[i].fader = clampf(c.ch[i].fader - dm, -60, 12);
      float by = d.target - ROLES[t.role].target - dm; t.autoDb += by; if (t.baseAvg > -100) t.baseAvg += by; if (t.baseAvgS > -100) t.baseAvgS += by; t.glide -= by + dm; t.role = r; tone(i, r); return; }
    t.mk = db2lin(MAKEUP[r]);
    if (t.role != -1) { t.ref = -120; t.longP = 0; } t.pkRef = -120; t.longSafe = 0; t.dropT = 0; t.joint = -120; if (t.role != -1) { t.used = 0; t.bal = 0; } else if (t.ref > (isSpeech(r) || isSinger(r) ? -40 : -49)) t.used = 99; t.role = r; t.setT = 0; t.ringCap = 99; t.ringT = 0; t.autoDb = (isSpeech(r) ? 4 : -10) - MAKEUP[r];  // a speaker has to be heard from the first word
    t.locked = t.fix = false; t.lockT = t.tryT = t.lockAge = t.offT = 0; t.activeT = 0; t.everActive = false; t.heardT = t.heardS = 0; t.baseAvg = t.baseAvgS = -120; for (auto& w : t.w) w = .003f;
    tone(i, r);
  }
  static float C2THR(int r) { return isSinger(r) ? -43.f : 60.f; }  // -40 in the template, after 3 dB of gain
  void tone(int i, int r) {
    Strip& t = s[i]; const RoleDef& d = ROLES[r]; auto g = gateOf(r); Shape h = shapeOf(r); t.drum = g.hi > 0; t.gt0 = g.thr; t.miss = 0; if (t.drum) { t.kH.hp(sr, g.lo); t.kL.lp(sr, g.hi); }
    if (h.hc > 0) { t.hc[0].lp(sr, h.hc, h.hc2 ? .707f : .54f); if (h.hc2) t.hc[1].flat(); else t.hc[1].lp(sr, h.hc, 1.31f); } else { t.hc[0].flat(); t.hc[1].flat(); } if (h.sub) t.sub.peak(sr, 62, h.sub, 1.1f); else t.sub.flat(); if (r == R_KICK) t.low.peak(sr, 50, -1, lq(.6f, 1)); else if (r == R_PASTOR) t.low.shelf(sr, 82.5f, .5f, false); else t.low.flat();  // two small touches in the template
    if (d.f1 > 0) { t.eq[0].peak(sr, d.f1, d.g1, d.q1); t.eq[1].peak(sr, d.f2, d.g2, d.q2); t.eq[2].peak(sr, d.f3, d.g3, d.q3); t.eq[3].shelf(sr, d.shF, d.shG, true); }
    else for (auto& e : t.eq) e.flat();
    t.first = t.drum || r == R_OH || r == R_HAT; t.mp = (isSinger(r) || isSpeech(r)) && r != R_BAPTISM; t.multi.set(sr); t.cT1 = d.cThr; t.cT2 = C2THR(r); t.c1.set(sr, d.cThr, d.cRat, d.cAtt, d.cRel); bool voice = isSpeech(r) || isSinger(r);
    if (isSinger(r)) t.c2.set(sr, C2THR(r), 4.1f, 15, 5); else t.c2.set(sr, 60, 1, 1.5f, 60); t.sib.hp(sr, 6200); t.sibK = 1 - expf(-1.f / (sr * .004f)); t.det.hp(sr, voice ? 150 : 40);
    for (auto& q : t.ring.n) { q.f = 0; q.want = q.depth = 0; }
    t.dirtySeen = -1; pans();
  }
  int mate(int i) const { int m = c.ch[i].pair; return m >= 0 && m < nch && m != i && c.ch[m].pair == i && s[m].role == s[i].role && s[i].role > R_OFF ? m : -1; }
  void tweak(int i) {  // fold the user's EQ, compression and reverb changes into the strip
    Strip& t = s[i]; ChanCtl& cc = c.ch[i]; if (t.role < 0) return; const RoleDef& d = ROLES[t.role]; float f = cc.tw[T_LOWCUT] > 0 ? (float)cc.tw[T_LOWCUT] : d.hpf;
    Shape sh = shapeOf(t.role); bool soft2 = sh.lo2; t.hpf[0].hp(sr, f, soft2 ? .67f : .54f); if (soft2) t.hpf[1].flat(); else t.hpf[1].hp(sr, f, 1.31f); t.user[0].shelf(sr, 120, cc.tw[T_LOW], false); t.user[1].peak(sr, 350, cc.tw[T_MUD], .9f); t.user[2].peak(sr, 3000, cc.tw[T_PRES], .8f); t.user[3].shelf(sr, 8000, cc.tw[T_AIR], true);
    auto v = [&](int k, float def) { float x = cc.fx[k]; return x <= FX_AUTO ? def : x; };
    bool eq = v(X_EQ, 1) > .5f, cp = v(X_CP, 1) > .5f, gt = v(X_GT, 1) > .5f;
    if (d.f1 > 0) { t.eq[0].peak(sr, v(X_F1, d.f1), v(X_G1, d.g1), v(X_Q1, d.q1)); t.eq[1].peak(sr, v(X_F2, d.f2), v(X_G2, d.g2), v(X_Q2, d.q2)); t.eq[2].peak(sr, v(X_F3, d.f3), v(X_G3, d.g3), v(X_Q3, d.q3)); t.eq[3].shelf(sr, v(X_HSF, d.shF), v(X_HSG, d.shG), true); }
    if (cc.fx[X_LSF] > FX_AUTO) t.user[0].shelf(sr, cc.fx[X_LSF], cc.tw[T_LOW], false);
    if (!eq) { t.hpf[0].hp(sr, 8, .54f); t.hpf[1].hp(sr, 8, 1.31f); for (auto& e : t.eq) e.flat(); for (auto& e : t.user) e.flat(); }
    t.cT1 = cp ? v(X_THR, d.cThr - cc.tw[T_COMP]) : 1e3f; t.c1.set(sr, t.cT1, v(X_RAT, d.cRat), v(X_ATT, d.cAtt), v(X_REL, d.cRel)); t.cT2 = cp ? C2THR(t.role) : 1e3f; t.mp = cp && isVoice(t.role) && t.role != R_BAPTISM; t.plain = !eq;
    t.depth = gt ? v(X_GRED, d.expDepth) : 0; t.gHand = gt && cc.fx[X_GTHR] > FX_AUTO; t.dg = gt && t.drum && !t.gHand; auto dg = gateOf(t.role);  // by hand: a real gate with its own threshold. Otherwise it opens when Auto hears the channel being used
    float th = v(X_GTHR, -40); t.gThr = db2lin(th); t.gLow = db2lin(th - 4); t.gFloor = db2lin(-t.depth); t.gAtt = 1 - expf(-1.f / (sr * v(X_GATT, 1) * .001f)); t.gRel = 1 - expf(-1.f / (sr * v(X_GREL, dg.rel) * .001f)); t.gHold = (int)(sr * v(X_GHOLD, dg.hold) * .001f);
    t.sThr = v(X_DS, 1) > .5f ? db2lin(v(X_DTHR, -31)) : 1e6f; t.sMin = db2lin(-v(X_DRNG, 6)); t.ringOn = v(X_RS, 1) > .5f;
  }
  void pans() {
    int cnt[R_COUNT] = {}, k[R_COUNT] = {}; for (int i = 0; i < nch; i++) if (s[i].role >= 0 && mate(i) < 0) cnt[s[i].role]++;
    for (int i = 0; i < nch; i++) { int r = s[i].role; if (r < 0) continue; float w = ROLES[r].width, p = 0; int m = mate(i);
      if (m >= 0) p = m > i ? -.95f : .95f;
      else { if (cnt[r] > 1) p = w * (2.f * k[r] / (cnt[r] - 1) - 1); k[r]++;
      if (cnt[r] == 1 && r == R_AGTR) p = .3f; if (cnt[r] == 1 && r == R_EGTR) p = -.3f; if (cnt[r] == 1 && r == R_OH) p = .3f; }
      s[i].dbl = m < 0 && cnt[r] == 1 && r == R_EGTR && c.ch[i].panAuto; if (s[i].dbl) p = -.6f;
      if (!c.ch[i].panAuto) p = c.ch[i].pan;
      c.ch[i].mPan = p; bool first = s[i].toL < 0; s[i].toL = cosf((p + 1) * PI_F / 4); s[i].toR = sinf((p + 1) * PI_F / 4); if (first || s[i].gain < 1e-4f) { s[i].panL = s[i].toL; s[i].panR = s[i].toR; } }
  }

  // Someone turned a preamp down: the whole channel got quieter at once and stayed there. Learn the new level
  // instead of treating the player as gone. Mics that only hear others are left alone.
  void followGainDown(int i, float dt, bool voice) {
    Strip& t = s[i]; int r = t.role; if (r == R_OFF || r == R_ROOM) return; float e = pow2db(t.envP); if (t.ref < -100) return;
    bool own = e > std::max(-66.f, t.noise + 8);
    if (voice) { if (t.bleed) own = false;  // hearing the band, or moving in step with a louder voice: not this singer
      for (int j = 0; own && j < nch; j++) if (j != i && s[j].eDb > t.eDb + 6 && (isSinger(s[j].role) || isSpeech(s[j].role)) && t.cov[j] / sqrtf(t.var * s[j].var + .5f) > .8f) own = false; }
    else { float others = 1e-12f; for (int j = 0; j < nch; j++) if (j != i && s[j].role != R_OFF) others += s[j].envP; own = own && t.envP > others * .0004f; }
    if (t.drum && t.dg) own = own && t.gLeft > 0; if ((r == R_OH || r == R_HAT) && hasKit) { if (kitT > .8f) { own = false; t.dropT = 0; } }  // only while someone drums: a voice near the kit is not a quieter drum
    if (own) { t.pkA = std::max(t.pkA, e); }
    if (++t.pkN >= 150) { t.pkN = 0; t.pkB = t.pkA; t.pkA = -120; }  // loudest moment of the last 1.5 to 3 s
    float pk = std::max(t.pkA, t.pkB); if (pk < -100) { t.dropT = 0; return; }
    if (t.pkRef < -100) { t.pkRef = std::max(pk, t.ref + 3); return; }  // a level remembered from last time counts too
    if (pk > t.pkRef) t.pkRef = pk; else if (t.pkRef - pk < 5) t.pkRef += .03f * dt * (pk - t.pkRef);
    float drop = t.pkRef - pk, wait = kin(r) == R_TOM || (t.locked && (r == R_OH || r == R_HAT)) ? 1e9f : r == R_SNARE || r == R_KICK || voice ? 6.f : 1.5f;
    if (drop < 3) t.longSafe = t.longP; if (own && t.active && t.ref > (voice ? -40 : -49)) t.used += dt;  // really being played or sung into
    if (t.locked && !voice) { t.dropT = 0; return; }  // a player who plays softer is not a gain change. Real ones are read from the X32
    if (drop > 5 && t.used > 5) t.dropT += dt; else t.dropT = 0;
    if (isSpeech(r)) return;  // for a speaker, a sudden drop is someone backing off the mic. Lifting that at once is what made it ring
    if (t.dropT > wait && drop > 5) { float d = drop - 1.5f; t.ref -= d; t.pkRef -= d; if (t.locked) { t.trimDb = clampf(t.trimDb + d, -15, 40); t.gAcc -= d; t.longP *= powf(10.f, d * .1f); if (t.longSafe > 0) t.longP = t.longSafe; t.offT = 0; t.dropT = 0; return; }  // same place in the mix, same squeeze
      t.trimDb = clampf(-17 - t.ref, -15, 40); if (t.longSafe > 0) t.longP = t.longSafe; else if (t.active && t.longT > 1) { t.autoDb -= d; t.longP *= powf(10.f, d * .1f); } t.dropT = 0; }
  }

  bool hasKit = false; float kitT = 99;  // seconds since a drum was hit
  // Nothing is changed here: this only notices when a drum is clearly being hit but too softly to open its gate, so the window can say so.
  void hits(int i, float dt) {
    Strip& t = s[i]; float pk = lin2db(t.kPk); t.kPk = 0; auto h = [&](int back) -> float { return t.hist[(t.hp2 + 32 - back) % 16]; };  // back 0 = newest
    t.hp2 = (t.hp2 + 1) % 16; t.hist[t.hp2] = pk; float thr = t.gt0, c0 = h(9); t.missT += dt; if (t.missT > 20) t.miss = 0;
    bool top = true, sharp = c0 > std::max(h(12), h(13)) + 16 && std::max(h(0), h(1)) < c0 - 10; for (int k = 5; k < 14; k++) top &= c0 >= h(k);
    if (top && sharp && c0 > thr - 16) {
      if (c0 > thr) t.miss = 0;
      else { bool own = true; if (t.role != R_KICK) for (int j = 0; j < nch; j++) if (j != i && s[j].drum) { float o = -120; for (float q : s[j].hist) o = std::max(o, q); own &= c0 > o - (kin(s[j].role) == R_TOM ? 8 : 3); }  // these mics also hear the other drums
        if (own) { t.missT = 0; t.miss++; } } }
    t.kThr = db2lin(thr); t.kLow = db2lin(thr - 11.5f);
  }
  void control() {  // every 10 ms: listen, decide, move
    const float dt = .01f; bool automatic = c.autoOn;
    if (!automatic && wasAuto && ticked) {  // Auto mix switched off: every fader stays exactly where it is and belongs to the person at the desk
      for (int i = 0; i < nch; i++) if (s[i].role > R_OFF) { auto& q = c.ch[i]; q.fader = clampf(s[i].faderDb, -60, 12); q.manual = true; s[i].sceneDb = s[i].bvG = s[i].und = s[i].undL = 0; }
      singDuck = vidDuck = 0; }
    ticked = true;
    int rl = c.relearn; if (rl != relearnSeen) { relearnSeen = rl; for (int i = 0; i < nch; i++) { s[i].ref = s[i].pkRef = -120; s[i].longP = 0; s[i].activeT = 0; s[i].locked = s[i].fix = false; s[i].lockT = s[i].tryT = s[i].lockAge = s[i].offT = 0; } }
    for (int i = 0; i < nch; i++) { Strip& t = s[i]; int r = c.ch[i].role; if (r != t.role) setup(i, r); 
      int sc = c.ch[i].src;  // a different input: forget what was learned
      if (sc != t.src) { if (t.src != -2) setup(i, r); t.src = sc; }
      int dy = c.ch[i].dirty; if (dy != t.dirtySeen) { tweak(i); pans(); t.dirtySeen = dy; }
      float p = t.n ? (float)(t.inP / t.n) : 0; t.inDb = pow2db(p); t.outDb = t.n ? pow2db((float)(t.outP / t.n)) : -120; t.inP = t.outP = 0; t.n = 0;
      t.envP += .18f * (p - t.envP); }
    for (int i = 0; i < nch; i++) { Strip& t = s[i]; t.eDb = clampf(pow2db(t.envP), -75, 0); float a = dt / 1.5f; t.mean += a * (t.eDb - t.mean); t.var += a * ((t.eDb - t.mean) * (t.eDb - t.mean) - t.var); }
    for (int i = 0; i < nch; i++) if (isSinger(s[i].role) || isSpeech(s[i].role)) for (int j = 0; j < nch; j++) if (j != i && (isSinger(s[j].role) || isSpeech(s[j].role))) s[i].cov[j] += dt / 1.5f * ((s[i].eDb - s[i].mean) * (s[j].eDb - s[j].mean) - s[i].cov[j]);
    for (int i = 0; i < nch; i++) { float d = c.ch[i].gainStep.exchange(0); if (d == 0) continue; Strip& t = s[i];  // the mixer told us exactly how far the knob moved
      if (t.ref > -100) { t.ref += d; t.trimDb -= d; t.mid -= d; if (t.ringCap < 90) t.ringCap -= d; if (mate(i) >= 0) t.bal -= d; } if (t.pkRef > -100) { t.pkRef += d; t.pkA += d; t.pkB += d; } if (upT > 10) { t.gt0 += d; t.gAcc += d; } t.noise += d; t.dropT = 0; float k = powf(10.f, d * .1f); for (auto& w : t.w) w *= k; for (int j = 0; j < nch; j++) if (j != i) s[j].w[i] /= k; }
    kitT += dt; hasKit = false; for (int i = 0; i < nch; i++) hasKit |= s[i].drum && s[i].dg; int cnt[R_COUNT] = {}; bool speech = false, singing = false, music = false, video = false;
    for (int i = 0; i < nch; i++) {
      Strip& t = s[i]; int r = t.role; ChanCtl& cc = c.ch[i]; bool voice = isSpeech(r) || isSinger(r);
      t.noise = t.inDb < t.noise ? t.noise + .02f * (t.inDb - t.noise) : t.noise + .5f * dt; t.noise = clampf(t.noise, -100, -50);
      float floorDb = voice ? -48.f : -56.f; if (t.ref > -100) floorDb = std::max(-66.f, std::min(floorDb, t.ref - 14));
      if (voice) {  // learn how much of the band leaks into this mic, and ignore that much
        float pred = 0, nrm = 1e-12f; for (int j = 0; j < nch; j++) if (j != i && (isInstr(s[j].role) || s[j].role == R_VIDEO || (isSpeech(r) && isSinger(s[j].role)))) { pred += t.w[j] * s[j].envP; nrm += s[j].envP * s[j].envP; }
        float e = t.envP - pred, mu = e > 0 ? .0015f : .06f; if (pow2db(sqrtf(nrm)) > -55) for (int j = 0; j < nch; j++) if (j != i) t.w[j] = clampf(t.w[j] + mu * e * s[j].envP / nrm, 0, .01f);
        t.bleed = t.envP < (isSpeech(r) ? 5.f : 3.f) * pred; }
      bool cym = r == R_OH || r == R_HAT, kit = kitT < 4 || !hasKit, loud = r != R_OFF && t.inDb > std::max(floorDb, t.noise + 9) && !t.bleed;
      if (t.drum) { hits(i, dt); if (t.gHand || t.dg) { bool open = t.gLeft > 0; if (open) kitT = 0; loud = loud && open; } }  // a drum mic counts as playing only while its gate is open
      if (cym && !kit && t.ref > -100) loud = loud && t.inDb > t.ref - 6;  // nobody is drumming: only real cymbals wake these mics up, not people talking near the kit
      if (loud) {
        float start = voice ? -34.f : -38.f;  // do not crank a mic that has only ever heard bleed
        if (t.ref < -100) t.ref = std::max(t.inDb, start);
        if (!(cym && !kit)) t.ref += t.inDb > t.ref ? 1.2f * dt * (t.inDb - t.ref) : (t.inDb > t.ref - 14 ? (isSpeech(r) && t.setT > 6 ? .008f : .05f) * dt * (t.inDb - t.ref) : 0);
        if (t.pkRef < -100) t.ref = std::max(t.ref, voice ? -42.f : -50.f); }
      followGainDown(i, dt, voice);
      cc.ref = t.ref;
      bool on = loud && t.inDb > t.ref - (isSpeech(r) ? 15 : 18); if (on) t.hold = voice ? .5f : r == R_ROOM ? 1.5f : cym && !kit ? 3.f : .35f; else t.hold -= dt; t.active = t.hold > 0;
      if (t.active) { t.idleT = 0; t.activeT += dt; if (t.activeT > .3f) t.everActive = true; } else { t.idleT += dt; if (t.idleT > 20) { t.activeT = 0; t.longT = std::min(t.longT, 6.f); } }
      if (t.active && !t.bleed) t.setT += dt;
      float wantTrim = t.ref < -100 ? 0 : clampf(-17 - t.ref, -15, 40); if (!t.locked && (automatic || t.setT < 3)) t.trimDb = t.everActive || t.ref > -100 ? slew(t.trimDb, wantTrim, 12 * dt, 24 * dt) : 0;
      if (t.idleT < (isSinger(r) ? 45 : 900) && t.everActive) cnt[kin(r)]++;
      if (t.active && t.activeT > .25f && !cc.mute && !cc.deskMute) { if (isSpeech(r)) { speech = true; } if (isSinger(r)) singing = true; if (isInstr(r)) music = true; if (r == R_VIDEO) video = true; }
      float expWant = t.active || t.gHand || t.dg ? 0 : t.drum && t.depth > 0 ? 0 : cym && t.depth > 0 && !kit && t.ref > -100 ? -std::max(t.depth, 14.f) : -t.depth; t.expDb = slew(t.expDb, expWant, (r == R_ROOM ? 60 : 900) * dt, (r == R_ROOM ? 10 : 25) * dt);  // the room fades away gently between songs, so the background noise goes with it
      t.ring.tick(dt); { int a = t.ring.active(); if (!t.active || t.bleed) t.rang = false; else if (a > t.rings) t.rang = true; t.rings = a; }  // only while this mic is in use: a tone leaking in from a song is not its ringing
    }
    upT += dt; for (int i = 0; i < nch; i++) { Strip& t = s[i]; t.off = t.trimDb + t.gAcc; t.c1.thr = t.cT1 + t.off; t.c2.thr = t.cT2 + t.off; if (t.mp) t.multi.level(t.off - (isSinger(t.role) ? 13 : 7)); }
    talk = clampf(talk + (speech ? dt : -.5f * dt), 0, 1.5f);  // a cough or a drum hit is not a sermon
    for (int i = 0; i < nch; i++) { int m = mate(i); if (m <= i) continue; Strip &a = s[i], &b = s[m];  // left and right always move together
      if (std::isnan(a.bal) || std::isnan(b.bal)) { bool known = a.ref > -100 && b.ref > -100; float top = std::max(a.ref, b.ref); a.bal = known ? top - a.ref : 0; b.bal = known ? top - b.ref : 0; }
      float ra = a.ref + a.bal, rb = b.ref + b.bal, top = std::max(ra, rb); if (top > -100) { if (a.joint > -100 && std::min(ra, rb) > -100 && std::min(ra, rb) < a.joint - 3) top = std::min(ra, rb); a.joint = top; a.ref = top - a.bal; b.ref = top - b.bal; }
      float tr = .5f * (a.trimDb - a.bal + b.trimDb - b.bal); a.trimDb = clampf(tr + a.bal, -30, 40); b.trimDb = clampf(tr + b.bal, -30, 40); float pk = std::max(a.pkRef + a.bal, b.pkRef + b.bal); if (pk > -100) { a.pkRef = pk - a.bal; b.pkRef = pk - b.bal; }
      a.locked = b.locked = a.locked || b.locked; a.fix = b.fix = a.fix || b.fix; a.lockAge = b.lockAge = std::max(a.lockAge, b.lockAge);
      a.expDb = b.expDb = std::max(a.expDb, b.expDb); a.autoDb = b.autoDb = .5f * (a.autoDb + b.autoDb); if (a.active != b.active) { a.active = b.active = true; a.hold = b.hold = std::max(a.hold, b.hold); } }
    speechHold = speech && talk > (scene == S_WORSHIP ? .7f : .3f) ? 6.f : speechHold - dt; musicHold = music ? 4.f : musicHold - dt; singHold = singing ? 3.f : singHold - dt;
    int force = c.sceneForce;
    if (force >= 0) scene = force;
    else if (automatic) {
      if (speechHold > 0) scene = musicHold > 0 || singHold > 0 ? S_ALTAR : S_PREACH;
      else if (musicHold > 0 || singHold > 0) scene = S_WORSHIP; }
    bool solo = false; for (int i = 0; i < nch; i++) solo |= !c.soloPhones && !c.lockSolo && c.ch[i].solo && s[i].role != R_OFF; 
    // keep the leader over the band
    leadShort += dt / .8f * ((float)leadP - leadShort); bandShort += dt / .8f * ((float)bandP - bandShort); leadP = bandP = 0; leadShortN += dt / .8f * ((float)leadN - leadShortN); bandShortN += dt / .8f * ((float)bandN - bandShortN); leadN = bandN = 0;
    bool under = scene == S_ALTAR || scene == S_PREACH;  // while someone speaks, look at what really comes out of the shared faders, and make up for all of it
    float over = under ? clampf((pow2db(bandShort) - pow2db(bandShortN)) - (pow2db(leadShort) - pow2db(leadShortN)), 0, 14) : 0;
    float vb = bg[B_VOX] * bg[B_VOCALS], xb = std::max(bg[B_EXTRA], .03f), voxOver = under && vb > xb ? lin2db(vb / xb) : 0;
    bool leadOn = false; for (int i = 0; i < nch; i++) if (s[i].active && (s[i].role == R_LEAD || isSpeech(s[i].role))) leadOn = true;
    float margin = scene == S_ALTAR || scene == S_PREACH ? 11.f - c.under : -3.f - BAND_UP - c.band, short_ = margin - (under ? pow2db(leadShort) - pow2db(bandShort) : pow2db(leadShortN) - pow2db(bandShortN));
    if (automatic) duck = slew(duck, leadOn && scene != S_IDLE ? -clampf(short_, 0, (scene == S_ALTAR ? 9 : 3) + over) : 0, (under ? 1.5f : .5f) * dt, (under ? 10 : 2) * dt);
    c.mDuck = duck; c.mSing = singDuck; c.mVid = vidDuck;
    { float now = bandShortN + leadShortN; if (scene == S_WORSHIP && music) songP = songP <= 0 ? now : songP + dt / 25 * (now - songP); crowdUp = slew(crowdUp, scene == S_WORSHIP && songP > 0 ? clampf((pow2db(songP) - pow2db(now) - 2) * .6f, 0, 3) : 0, 1.5f * dt, 4 * dt); }
    { // The backups never pass the leader. While a lead mic is being sung into, the other singers together stay LEAD_OVER below it, moment by moment.
      // When the leader rests they are free, so a backup can carry a line. Channels held by hand are left alone.
      float ld = 0, bv = 0; bool on = false;
      for (int i = 0; i < nch; i++) { Strip& t = s[i]; ChanCtl& cc = c.ch[i]; if (!isSinger(t.role) || cc.mute || cc.deskMute) continue; float p = db2lin(t.outDb + t.faderDb); p *= p;
        if (t.role == R_LEAD) { ld += p; on |= t.active && !t.bleed; } else if (!cc.manual) bv += p / (db2lin(bvDuck) * db2lin(bvDuck)); }
      gLead += dt / .35f * (ld - gLead); gBack += dt / .35f * (bv - gBack); leadHold = on ? 4.f : leadHold - dt;
      float need = leadHold > 0 && gBack > 1e-9f ? clampf(pow2db(gBack) + LEAD_OVER - pow2db(gLead), 0, 15) : 0;
      if (automatic) bvDuck = slew(bvDuck, -need, 1 * dt, 25 * dt); }
    { // Whoever speaks (P-Wireless, LAV 1, baptism, host) is always on top. Everything above already aims for that; this is the safety net that also
      // covers a singer held up by hand, and music from the computer that nobody muted. It looks at what really leaves the shared faders.
      float tk = 0, sg = 0, vd = 0, bv = bg[B_VOX] * bg[B_VOCALS], bx = std::max(bg[B_EXTRA], .03f); bool on = false;
      for (int i = 0; i < nch; i++) { Strip& t = s[i]; ChanCtl& cc = c.ch[i]; if (cc.mute || cc.deskMute) continue; float p = db2lin(t.outDb + t.faderDb); p *= p;
        if (isSpeech(t.role)) { if (t.active && !t.bleed) { on = true; tk += p * bx * bx; } } else if (isSinger(t.role)) sg += p * bv * bv / (db2lin(singDuck) * db2lin(singDuck)); else if (t.role == R_VIDEO) vd += p / (db2lin(vidDuck) * db2lin(vidDuck)); }
      talkHold = speechHold > 5.9f ? 3.5f : talkHold - dt; if (on && talkHold > 0) gTalk += dt / .5f * (std::max(tk, 1e-4f) - gTalk); gSing += dt / .2f * (sg - gSing); gVid += dt / .3f * (vd - gVid);
      bool hold = talkHold > 0 && automatic; float ns = hold && gSing > 1e-9f ? clampf(pow2db(gSing) + SPEECH_OVER - pow2db(gTalk), 0, 30) : 0, nv = hold && gVid > 1e-9f ? clampf(pow2db(gVid) + VIDEO_UNDER - c.under - pow2db(gTalk), 0, 45) : 0;
      singDuck = slew(singDuck, -ns, 4 * dt, 25 * dt); vidDuck = slew(vidDuck, -nv, (hold ? .5f : 4) * dt, 30 * dt); }
    for (int i = 0; i < nch; i++) {
      Strip& t = s[i]; ChanCtl& cc = c.ch[i]; int r = t.role; const RoleDef& d = ROLES[r];
      if (r == R_OFF) { t.faderDb = -120; }
      else {
        float so = 0, still = d.group >= G_DRUMS && r != R_ROOM && r != R_VIDEO ? BAND_UP + c.band : 0;  // so: scene offset. still: the part that is always there, so it belongs to the fader
        if (r != R_VIDEO) {
        if (scene == S_WORSHIP && d.group >= G_DRUMS && r != R_ROOM) so = BAND_UP + c.band;
        if (scene == S_PREACH) so = isSpeech(r) ? 0 : isSinger(r) ? -9 : r == R_ROOM ? -4 : -9 + c.under;
        if (scene == S_ALTAR) so = isSpeech(r) ? 0 : r == R_LEAD ? -13.5f + c.under : isSinger(r) ? -14 + c.under : -10 + c.under;
        }
        if (r == R_ROOM && !under) so += crowdUp;  // the room comes up when the band drops down, and steps back when it is loud
        float ta = cc.taste; if (under && !isSpeech(r)) ta = std::min(cc.tnS > 0 ? (float)cc.tasteS : ta, 0.f); so += ta * c.follow * .01f;  // the ideal mix may never lift anything over a speaker
        if (isSinger(r)) so -= voxOver;
        float tm = cc.taste * c.follow * .01f; still += tm; if (scene == S_IDLE) so = still; so -= still; if (automatic) t.sceneDb = slew(t.sceneDb, so, 2.5f * dt, 7 * dt);
        {
          if (t.active && !t.bleed) {
            t.longT += dt; if (fabsf(t.ref - t.longRef) > 2) { if (t.longSafe <= 0 || t.longT < 8) t.longT = std::min(t.longT, .5f); t.longRef = t.ref; }  // mic level still settling: do not trust the average yet
            float tau = (r == R_LEAD || isSpeech(r)) ? std::min(5.f, .4f + t.longT) : std::min(t.locked ? 18.f : 9.f, .6f + t.longT);
            if (!t.locked && !isSpeech(r) && (t.setT < 1 || fabsf(clampf(-17 - t.ref, -15, 40) - t.trimDb) > 1.5f)) { t.longP = 0; t.longT = 0; }  // the first second is still finding the mic's level: do not judge it yet
            float p = powf(10.f, t.outDb * .1f); if (t.longP == 0) t.longP = p; t.longP += dt / tau * (p - t.longP);
            float want = d.target - (cnt[kin(r)] > 1 ? 8 * log10f((float)cnt[kin(r)]) : 0) - pow2db(t.longP);
            float sp = t.longT < 6 ? 8 : 1.2f; float top = (isSpeech(r) ? r == R_LAV || r == R_SPEECH ? 17.5f : 13.5f : isSinger(r) ? 22 : 14) - MAKEUP[r], up = sp, down = sp * 1.5f;
            if (isSpeech(r)) {  // small, slow moves. A speaker who backs off the mic gets a little help, not a fader pushed until it rings
              float tot = t.trimDb + t.autoDb + lev;  // everything between the mic and the stream
              if (t.setT < 6) t.mid = tot; else { t.mid += dt / (tot > t.mid ? 120 : 8) * (tot - t.mid); up = .4f; down = 3; }
              if (up > 3) up = 3;
              if (t.setT >= 6) top = std::min(top, t.mid + SPEECH_RIDE - t.trimDb - lev);
              if (t.rang && t.setT >= 6) { t.ringCap = std::max(std::min(t.ringCap, tot - 3), t.mid - 6); t.ringT = 60; } t.rang = false;  // it just rang: step back and stay there for a minute
              if (t.ringT > 0) t.ringT -= dt; else if (t.ringCap < 90) { t.ringCap += .03f * dt; if (t.ringCap > tot + 6) t.ringCap = 99; }
              top = std::min(top, t.ringCap - t.trimDb - lev); want = std::min(want, top); }
            // Set and leave. Like a person at the desk: find the level, then keep the hands off. Only a level that stays wrong for a good while is corrected, slowly.
            // Quiet playing under a speaker is meant to be quiet, so nothing is judged there.
            if (!isSpeech(r)) {
              float err = clampf(want, -30, std::max(top, -30.f)) - t.autoDb; bool sing = isSinger(r);
              if (!t.locked) { if (!under) { t.tryT += dt; t.lockT = fabsf(err) < 1.5f ? t.lockT + dt : std::max(0.f, t.lockT - dt); } float need = t.drum ? 3.f : 10.f; if (automatic && ((t.lockT > need && t.longT > 5) || t.tryT > need * 5)) { t.locked = true; t.lockAge = 0; t.fix = false; } }
              else { bool young = t.lockAge < 90; if (!under) t.lockAge += dt; float dead = young ? 2.5f : sing ? 3.f : err > 0 ? 8.f : t.drum ? 5.f : 4.f, wait = young ? 8.f : err > 0 ? (sing ? 15.f : 45.f) : (sing ? 8.f : 15.f);
                if (under) t.offT = 0; else if (fabsf(err) > dead) t.offT += dt * (err < -9 ? 6 : 1); else t.offT = std::max(0.f, t.offT - 2 * dt);
                if (t.offT > wait) t.fix = true; if (fabsf(err) < dead * .4f) { t.fix = false; }
                float v = t.fix && !under ? (err < -9 ? 3.f : young || sing ? .6f : err > 12 ? 1.f : .3f) : 0; up = v; down = v; } }
            t.autoDb = slew(t.autoDb, clampf(want, -30, std::max(top, -30.f)), up * dt, down * dt);
            }
          }
        if (automatic) t.useDb = t.autoDb; bool hand = cc.manual; float home = t.useDb + still + cc.nudge; home = std::min(home, AUTO_TOP); t.bvG = slew(t.bvG, isSinger(r) && r != R_LEAD && !hand ? bvDuck : 0, hand ? 3 * dt : 99, 99);
        if ((t.byHand && !hand) || (automatic && !wasAuto && !hand)) t.glide = clampf(t.faderDb - t.undL - home, -40, 40); t.byHand = hand; t.glide = hand ? 0 : slew(t.glide, 0, (isSpeech(r) ? 20 : 5) * dt, (isSpeech(r) ? 20 : 5) * dt);  // back to Auto without a jump
        bool play = t.active || (t.drum && t.idleT < 4);  // a drum is being played between its hits too
        if (play && !t.bleed && (isSpeech(r) || (!under && musicHold > 0 && speechHold <= 0))) { float b = t.autoDb + (d.group >= G_DRUMS && r != R_ROOM && r != R_VIDEO ? BAND_UP + c.band : 0); if (t.baseAvg < -100) t.baseAvg = b; t.baseAvg += dt / std::min(8.f, .5f + t.heardT) * (b - t.baseAvg); t.heardT += dt; }
        if (under && !isSpeech(r) && play && !t.bleed) { float b = t.autoDb + still - tm; if (t.baseAvgS < -100) t.baseAvgS = b; t.baseAvgS += dt / std::min(8.f, .5f + t.heardS) * (b - t.baseAvgS); t.heardS += dt; }
        if (!hand || cc.moved != t.movedSeen) { t.movedSeen = cc.moved; t.handT = 0; } else if (play) t.handT += dt; cc.mHand = t.handT; cc.mBaseS = t.heardS > 3 ? t.baseAvgS : -120;
        cc.mBase = t.heardT > 3 ? t.baseAvg : -120; cc.mHeard = t.idleT < 180 ? t.heardT : 0;
        t.guard = isSinger(r) ? singDuck : r == R_VIDEO ? vidDuck : 0; t.und = (automatic ? hand ? std::min(t.sceneDb, 0.f) : t.sceneDb : 0) + t.bvG + t.guard; t.undL = t.und; float show = cc.manual ? cc.fader + 0.f : home + t.glide; t.faderDb = show + t.und; cc.mUnd = t.und; cc.mPlace = t.trimDb + home; cc.mSet = t.locked ? 1 : 0;
        if (!cc.manual) cc.fader = clampf(show, -60, 12);  // the fader stays where it is set; what a speaker or the leader takes off is shown next to it
      }
      cc.mIn = t.inPk > 0 ? lin2db(t.inPk) : -120; t.inPk *= .93f; cc.mLev = lin2db(t.levPk); cc.mThr = t.dg ? lin2db(t.kThr) : -120; cc.mMiss = t.dg && t.miss >= 8 ? 1 : 0; t.levPk *= .93f; cc.mGate = t.gHand || t.dg ? lin2db(std::max(t.gG, 1e-4f)) : t.expDb; for (int q = 0; q < 4; q++) cc.mRing[q] = t.ring.n[q].depth < -1 ? t.ring.n[q].f : 0; cc.mActive = t.active && r != R_OFF; cc.mNotch = t.ring.active();
      cc.mGain = t.faderDb; cc.mGr = t.active ? t.c1.gr + t.c2.gr : 0; bool heard = r != R_OFF && !cc.mute && !cc.deskMute && (!solo || cc.solo); cc.mOut = heard ? t.outDb + t.faderDb : -120;
    }
    wasAuto = automatic;
    for (int b = 0; b < B_COUNT; b++) { auto& u = c.bus[b]; u.m = lin2db(bpk[b]); bpk[b] *= .93f; u.gr = b == B_DRUMS2 ? drumPar.gr : b == B_BAND ? bandGlue.gr + fx[b].cp.gr : fx[b].cp.gr; int dy = u.dirty; if (dy != fx[b].seen) { fx[b].seen = dy; float v[BV_COUNT]; for (int k = 0; k < BV_COUNT; k++) v[k] = u.v[k]; fx[b].set(sr, v, b == B_DRUMS); float len = std::max(20.f, (float)u.len);
        if (b == B_VERB1) hall.time(len * .01f); if (b == B_VERB2) room.time(len * .01f); if (b == B_VERB3) gateN = (int)(sr * .0022f * len); Delay* q = b == B_SLAP ? &slap : b == B_DLY1 ? &dly1 : b == B_DLY3 ? &dly3 : nullptr; if (q) q->want = std::min(1200.f, len) * sr / 1000; } }
    // loudness of the whole stream, held through silence
    float k = (float)(kP / std::max(ctlN, 1)); kP = 0; kShort += dt / 3 * (k - kShort); float l = -.691f + pow2db(kShort); c.lufs = l;
    if (l - levDb[scene] > -45 && automatic && (speech || music || singing || video)) {
      float e = c.loud - l; bool talking = scene == S_PREACH || scene == S_ALTAR; levT[scene] += dt; float st = levT[scene] < 45 ? clampf(e, -4, 4) * .22f : fabsf(e) > 1.5f ? clampf(e, -4, 4) * .03f : 0; if (talking && st > 0) { st = std::min(st, .3f); for (int i = 0; i < nch; i++) if (isSpeech(s[i].role) && s[i].ringT > 0) st = 0; }  // the whole mix may not chase a soft speaker either
      levDb[scene] = clampf(levDb[scene] + st * dt, -8, scene == S_IDLE ? 6 : talking ? 7 : 12); }
    bool mus = scene == S_WORSHIP; dense = slew(dense, mus ? 1.1f : 0, dt, dt); spread.tick(dt, c.wide * .01f); ref.tick(dt, automatic && mus && music, mus, c.match * .01f);
    lev = slew(lev, levDb[scene], 1 * dt, 2 * dt);
    c.mL = lin2db(pkL); c.mR = lin2db(pkR); pkL *= .93f; pkR *= .93f; c.limGr = lin2db(1 - lim.gr); c.scene = scene;
  }

  float upT = 0, levT[S_COUNT] = {};  // how long each moment has been heard
  float singDuck = 0, vidDuck = 0, gTalk = .01f, gSing = 0, gVid = 0, talkHold = 0;
  float bvDuck = 0, gLead = 0, gBack = 0, leadHold = 0;
  float phS = 0, phR = 0, cmpP = 1e-6f, cmpM = 1e-6f;
  void process(const float* in, int inCh, float* out, int frames, float* ph = nullptr) {  // interleaved in, stereo out; ph = listening device
    const int B = 32;
    for (int o = 0; o < frames; o += B) {
      int n = std::min(B, frames - o); float dL[B] = {}, dR[B] = {}, bL[B] = {}, bR[B] = {}, gL[B] = {}, gR[B] = {}, iL[B] = {}, iR[B] = {}, vL[B] = {}, vR[B] = {}, xL[B] = {}, xR[B] = {}, d2L[B] = {}, d2R[B] = {}, se[SD_COUNT][B] = {};
      float g1[B_COUNT], gS[B_COUNT]; for (int b = 0; b < B_COUNT; b++) { g1[b] = bg[b]; float w = bg[b] + (busGain(b) - bg[b]) * std::min(1.f, n / (sr * .012f)); gS[b] = (w - bg[b]) / n; bg[b] = w; }
      float q2[G_COUNT]; for (int g = 0; g < G_COUNT; g++) { float w = g == G_DRUMS ? bg[B_DRUMS] * bg[B_BAND] : g == G_SPEECH ? bg[B_EXTRA] : g <= G_VOX ? bg[B_VOX] * bg[B_VOCALS] : bg[B_BAND]; q2[g] = w * w; }
      float vb = db2lin(c.verb); bool anySolo = false; for (int i = 0; i < nch; i++) anySolo |= c.ch[i].solo && c.ch[i].role != R_OFF;
      bool phSolo = anySolo && c.soloPhones, wantR = c.compare && c.soloPhones; if (c.soloPhones || c.lockSolo) anySolo = false;  // Live: the stream ignores solo whatever happens elsewhere
      const float gDec = expf(-1.f / (sr * .012f)); float qL[B] = {}, qR[B] = {}, wL[B] = {}, wR[B] = {};
      for (int i = 0; i < nch; i++) {
        Strip& t = s[i]; int r = t.role; int sc = c.ch[i].src; static const float zero[MAXCH * 32] = {}; bool has = sc >= 0 && sc < inCh; const float* p = has ? in + o * inCh + sc : zero; int st = has ? inCh : 1;
        if (r <= R_OFF) { for (int k = 0; k < n; k++) t.inPk = std::max(t.inPk, fabsf(p[k * st])); t.n += n; continue; }
        const RoleDef& d = ROLES[r]; bool voice = isSpeech(r) || isSinger(r), sp = isSpeech(r);
        float tg = db2lin(t.trimDb + t.expDb), tSt = (tg - t.trim) / n, phNow = 0, phStep = 0, fg = c.ch[i].mute || c.ch[i].deskMute || (anySolo && !c.ch[i].solo) ? 0 : db2lin(t.faderDb), fStart = t.gain;
        float target = fStart + (fg - fStart) * std::min(1.f, n / (sr * .012f)), fSt = (target - fStart) / n;
        { float a = std::min(1.f, n / (sr * .03f)); t.panL += a * (t.toL - t.panL); t.panR += a * (t.toR - t.panR); }
        float sg[SD_COUNT]; bool any = false; for (int k = 0; k < SD_COUNT; k++) { float w = c.ch[i].snd[k]; t.sg[k] += ((w <= -59.5f ? 0 : db2lin(w)) - t.sg[k]) * std::min(1.f, n / (sr * .02f)); if (t.sg[k] < 1e-5f) t.sg[k] = 0; sg[k] = t.sg[k]; any |= k > 0 && sg[k] > 0; } float p2 = t.panL * 1.414f * sg[0], p3 = t.panR * 1.414f * sg[0];
        float *L = r == R_VIDEO ? iL : d.group == G_DRUMS ? dL : d.group == G_SPEECH ? xL : d.group <= G_VOX ? vL : d.group == G_GTR || d.group == G_KEYS ? gL : bL, *R = r == R_VIDEO ? iR : d.group == G_DRUMS ? dR : d.group == G_SPEECH ? xR : d.group <= G_VOX ? vR : d.group == G_GTR || d.group == G_KEYS ? gR : bR;
        if (ph) { float pt = phSolo && c.ch[i].solo ? db2lin(t.faderDb) : 0, tr = db2lin(t.trimDb) * fg; phNow = t.phG; phStep = (pt - t.phG) * std::min(1.f, n / (sr * .012f)) / n; t.phG += phStep * n; if (wantR || phR > .001f) for (int k = 0; k < n; k++) { float x = p[k * st]; if (!(fabsf(x) < 8.f)) x = 0; wL[k] += x * tr * t.panL * 1.414f; wR[k] += x * tr * t.panR * 1.414f; } }
        for (int k = 0; k < n; k++) {
          float x = p[k * st]; if (!(fabsf(x) < 8.f)) x = 0; float key = x, p0 = x; t.inPk = std::max(t.inPk, fabsf(x)); float q = t.det.run(x); t.inP += q * q;
          x = t.hpf[1].run(t.hpf[0].run(x + 1e-18f)); if (sp && t.ringOn) x = t.ring.run(x); t.trim += tSt; x *= t.trim; if (!t.plain) x = t.low.run(t.sub.run(t.hc[1].run(t.hc[0].run(x))));
          for (auto& e : t.eq) x = e.run(x); for (auto& e : t.user) x = e.run(x);
          float pre = fabsf(p0 * t.trim), a = t.first ? pre : fabsf(x), raw = a / std::max(t.trim, 1e-6f); t.levPk = std::max(t.levPk, raw);
          if (t.drum) { key = fabsf(t.kL.run(t.kH.run(key))); t.kPk = std::max(t.kPk, key); }
          if (t.gHand || t.dg || t.gG < .9999f) { float e = t.drum ? key : raw; t.gEnv = e > t.gEnv ? e : t.gEnv * gDec; bool go = t.dg ? t.gEnv > t.kThr : !t.gHand || t.gEnv > t.gThr;
            if (go) t.gLeft = std::max(1, t.gHold); else if (t.gEnv < (t.dg ? t.kLow : t.gLow) && t.gLeft > 0) t.gLeft--;
            float g = t.gLeft > 0 ? 1 : t.gFloor; t.gG += (g > t.gG ? t.gAtt : t.gRel) * (g - t.gG); x *= t.gG; a *= t.gG; }
          t.fastEnv += (a > t.fastEnv ? .05f : .002f) * (a - t.fastEnv); x *= t.c1.gain(t.fastEnv);
          if (voice) { x *= t.c2.gain(fabsf(x)); if (t.mp) x = t.multi.run(x); float h = t.sib.run(x); t.sibEnv += t.sibK * (fabsf(h) - t.sibEnv); if (t.sibEnv > t.sThr) x += (std::max(t.sMin, t.sThr / t.sibEnv) - 1) * h; }
          x *= t.mk; t.outP += x * x; if (ph) { phNow += phStep; qL[k] += x * phNow * t.panL * 1.414f; qR[k] += x * phNow * t.panR * 1.414f; } fStart += fSt; x *= fStart; L[k] += x * t.panL * 1.414f; R[k] += x * t.panR * 1.414f; if (t.dbl) { t.dly[t.dp] = x; float e = t.dly[(t.dp - (int)(sr * .019f)) & 2047] * .75f; t.dp = (t.dp + 1) & 2047; L[k] += e * t.panR * 1.414f; R[k] += e * t.panL * 1.414f; } if (sg[0] > 0) { d2L[k] += x * p2; d2R[k] += x * p3; } if (any) for (int e = 1; e < SD_COUNT; e++) se[e][k] += x * sg[e];
          t.x = x; if (r == R_LEAD || sp) { float e = x * x / ctlLen; leadN += e; leadP += e * q2[d.group]; } else if (r != R_VIDEO) { float e = x * x / ctlLen; bandN += e; bandP += e * q2[d.group]; } }
        t.gain = target; t.n += n;
      }
      float dg = db2lin(duck), dSt = (dg - duckG) / n, lg = db2lin(lev), lSt = (lg - levG) / n, og = c.outMute ? 0.f : db2lin(std::min(0.f, (float)c.master)) * busGain(B_MASTER); for (int k = 0; k < SD_COUNT; k++) { float w = c.vsnd[k]; vs[k] += ((w <= -59.5f ? 0 : db2lin(w)) - vs[k]) * std::min(1.f, n / (sr * .02f)); }
      for (int k = 0; k < n; k++) {
        for (int b = 0; b < B_COUNT; b++) g1[b] += gS[b]; auto pk = [&](int b, float x, float y) { bpk[b] = std::max(bpk[b], std::max(fabsf(x), fabsf(y))); };
        float l = dL[k] * .75f, r = dR[k] * .75f; fx[B_DRUMS].run(l, r); l *= g1[B_DRUMS]; r *= g1[B_DRUMS]; pk(B_DRUMS, l, r);
        { float a = d2L[k], b = d2R[k], g = drumPar.gain(std::max(fabsf(a), fabsf(b))) * .8f; a *= g; b *= g; fx[B_DRUMS2].run(a, b); a *= g1[B_DRUMS2]; b *= g1[B_DRUMS2]; pk(B_DRUMS2, a, b); l = soft(l + a, .30f); r = soft(r + b, .30f); }
        duckG += dSt; spread.run(gL[k], gR[k]); bL[k] += gL[k]; bR[k] += gR[k]; l = bLow[0].run(l + bL[k]); r = bLow[1].run(r + bR[k]); fx[B_BAND].run(l, r); l *= duckG * g1[B_BAND]; r *= duckG * g1[B_BAND]; float bg = bandGlue.gain(std::max(fabsf(l), fabsf(r))); l *= bg; r *= bg; if (dense > 0) { float q = dense * fat.gain(std::max(fabsf(l), fabsf(r))); l *= 1 + q; r *= 1 + q; } ref.widen(l, r);
        pk(B_BAND, l, r); float a = vL[k], b = vR[k]; fx[B_VOX].run(a, b); a *= g1[B_VOX]; b *= g1[B_VOX]; pk(B_VOX, a, b); float mv = .7071f * (a + b);
        fx[B_VOCALS].run(a, b); a *= g1[B_VOCALS]; b *= g1[B_VOCALS]; pk(B_VOCALS, a, b); l += a; r += b;
        a = xL[k]; b = xR[k]; auto add = [&](int bus, float e, float h) { e *= vb * g1[bus]; h *= vb * g1[bus]; pk(bus, e, h); a += e; b += h; }; float e, h;
        e = h = 0; hall.run(se[SD_V1][k] + mv * vs[SD_V1], e, h); add(B_VERB1, e, h); e = h = 0; room.run(se[SD_V2][k] + mv * vs[SD_V2], e, h); add(B_VERB2, e, h);
        { float x = se[SD_V3][k] + mv * vs[SD_V3]; e = h = 0; burst.run(.25f * tanhf(4 * x), e, h); float lvl = fabsf(x); gateEnv = std::max(lvl, gateEnv * .9995f); if (lvl > .02f && lvl > gateEnv * .7f) gateHold = gateN; else if (gateHold > 0) gateHold--; gateG += ((gateHold > 0 ? 1.f : 0.f) - gateG) * (gateHold > 0 ? .01f : .0008f); add(B_VERB3, e * gateG, h * gateG); }  // a burst that stops instead of ringing on
        e = h = 0; slap.run(se[SD_SLAP][k] + mv * vs[SD_SLAP], e, h); add(B_SLAP, e, h); e = h = 0; dly1.run(se[SD_D1][k] + mv * vs[SD_D1], e, h); add(B_DLY1, e, h); e = h = 0; dly3.run(se[SD_D3][k] + mv * vs[SD_D3], e, h); add(B_DLY3, e, h);
        fx[B_EXTRA].run(a, b); a *= g1[B_EXTRA]; b *= g1[B_EXTRA]; pk(B_EXTRA, a, b); l += a + iL[k]; r += b + iR[k];  // the computer (iMac) goes straight to the output, through no shared channel
        float mg = mstGlue.gain(std::max(fabsf(l), fabsf(r))); levG += lSt; l = mAir[0].run(mLow[0].run(l * mg)) * levG; r = mAir[1].run(mLow[1].run(r * mg)) * levG;
        ref.run(l, r); float kl = kB[0].run(kA[0].run(l)), kr = kB[1].run(kA[1].run(r)); kP += kl * kl + kr * kr;
        lim.run(l, r); if (ph) {  // listening device: the finished mix, or only the soloed channels, or the mix with no processing
          phS += ((phSolo ? 1.f : 0.f) - phS) * .001f; phR += ((wantR && !phSolo ? 1.f : 0.f) - phR) * .001f; float m = std::max(0.f, 1 - phS - phR); cmpM += (l * l + r * r - cmpM) * 2e-5f; cmpP += (wL[k] * wL[k] + wR[k] * wR[k] - cmpP) * 2e-5f; float cg = std::min(8.f, sqrtf((cmpM + 1e-7f) / (cmpP + 1e-7f)));
          ph[2 * (o + k)] = soft(l * m + qL[k] * levG * phS + wL[k] * cg * phR, .7f); ph[2 * (o + k) + 1] = soft(r * m + qR[k] * levG * phS + wR[k] * cg * phR, .7f); }
        outG += (og - outG) * .002f; l *= outG; r *= outG; pk(B_MASTER, l, r); pkL = std::max(pkL, fabsf(l)); pkR = std::max(pkR, fabsf(r));
        out[2 * (o + k)] = l; out[2 * (o + k) + 1] = r; }
      ctlN += n; if (ctlN >= ctlLen) { control(); ctlN = 0; }
    }
  }
};
