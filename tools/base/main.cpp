#include <numeric>
// ChurchMix: reads every mixer channel, mixes it, sends stereo to the chosen output.
// Control page: http://127.0.0.1:8032 (this computer only).
#include "engine.h"
#include "miniaudio.h"
#include "ui.h"
#include <arpa/inet.h>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <dirent.h>
#include <fstream>
#include <map>
#include <mutex>
#include <netinet/in.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <thread>
#include <unistd.h>
using std::string;

struct Ring {  // one writer, one reader
  std::vector<float> b; size_t cap = 0; std::atomic<size_t> w{0}, r{0};
  void init(size_t n) { cap = n; b.assign(n, 0); w = r = 0; }
  size_t avail() const { return w.load(std::memory_order_acquire) - r.load(std::memory_order_acquire); }
  bool push(const float* x, size_t n) { size_t W = w; if (cap - (W - r.load(std::memory_order_acquire)) < n) return false; for (size_t i = 0; i < n; i++) b[(W + i) % cap] = x[i]; w.store(W + n, std::memory_order_release); return true; }
  float at(size_t i) const { return b[(r.load(std::memory_order_relaxed) + i) % cap]; }
  void drop(size_t n) { r.store(r.load(std::memory_order_relaxed) + n, std::memory_order_release); }
};

static Controls C; static string chName[MAXCH], inName, outName, mixerIp, status_ = "Stopped", home; static std::mutex mx;
static std::atomic<int> gainLink{0};  // how many inputs have a preamp gain we can see on the X32
static std::atomic<bool> followMutes{true};
static float gainNow[MAXCH], gainSaved[MAXCH]; static std::mutex gainMx;  // X32 preamp gains per input, dB
static std::atomic<bool> running{false}, wantRun{false}, quitting{false}; static std::atomic<long> inBeats{0}, outBeats{0}, drops{0}; static std::atomic<float> cpu{0};

// ---------- recording ----------
struct Wav {
  FILE* f = nullptr; uint32_t bytes = 0; int ch = 1, sr = 48000;
  void header() { uint8_t h[44]; auto u32 = [&](int o, uint32_t v) { for (int i = 0; i < 4; i++) h[o + i] = v >> (8 * i); }; auto u16 = [&](int o, uint16_t v) { h[o] = v; h[o + 1] = v >> 8; };
    memcpy(h, "RIFF", 4); u32(4, bytes + 36); memcpy(h + 8, "WAVEfmt ", 8); u32(16, 16); u16(20, 1); u16(22, ch); u32(24, sr); u32(28, sr * ch * 3); u16(32, ch * 3); u16(34, 24); memcpy(h + 36, "data", 4); u32(40, bytes); fseek(f, 0, SEEK_SET); fwrite(h, 1, 44, f); fseek(f, 0, SEEK_END); }
  bool open(const string& p, int c, int s) { f = fopen(p.c_str(), "wb"); ch = c; sr = s; bytes = 0; if (f) header(); return f; }
  bool write(const float* x, int n, int stride) { static thread_local std::vector<uint8_t> t; t.resize(n * 3); for (int i = 0; i < n; i++) { int v = (int)lrintf(clampf(x[i * stride], -1, 1) * 8388607.f); t[3 * i] = v; t[3 * i + 1] = v >> 8; t[3 * i + 2] = v >> 16; } bytes += n * 3; return fwrite(t.data(), 1, n * 3, f) == (size_t)n * 3; }
  void close() { if (f) { header(); fclose(f); f = nullptr; } }
};
static Ring recRing; static std::atomic<bool> recOn{false}, recFail{false}; static std::atomic<int> recCh{0}, recSr{0}; static std::atomic<float> recSecs{0}; static string recDir; static std::thread recThread; static std::mutex recMx;
static string clean(string s) { for (auto& c : s) if (!isalnum((unsigned char)c) && c != ' ' && c != '-') c = '_'; return s; }
static float freeGB(const string& p) { struct statvfs v; return statvfs(p.c_str(), &v) ? 0 : (float)((double)v.f_bavail * v.f_frsize / 1e9); }
static void saveConfig(const string& path);
static std::atomic<int> flushAsk{0}, flushDone{0}; static std::thread clipThread; static std::atomic<bool> clipBusy{false}; static string clipMsg;  // clipMsg: hold mx
// One line every half second with what every fader is really doing, so a mix made by hand can be studied afterwards.
static void movesHead(FILE* f) { if (!f) return; fprintf(f, "seconds,scene,auto,band,under,reverb,master"); for (auto& b : BUSES) fprintf(f, ",%s", b.key); for (int i = 0; i < 32; i++) fprintf(f, ",fader%d,manual%d,mute%d,out%d", i + 1, i + 1, i + 1, i + 1); fprintf(f, "\n"); }
static void movesRow(FILE* f, double t) { if (!f) return; fprintf(f, "%.1f,%d,%d,%.1f,%.1f,%.1f,%.1f", t, (int)C.scene, (int)C.autoOn, (float)C.band, (float)C.under, (float)C.verb, (float)C.master); for (int b = 0; b < B_COUNT; b++) fprintf(f, ",%.1f", C.bus[b].mute ? -60.f : (float)C.bus[b].fader);
  for (int i = 0; i < 32; i++) { auto& c = C.ch[i]; fprintf(f, ",%.1f,%d,%d,%.1f", (float)c.mGain, (int)c.manual, (int)(c.mute || c.deskMute), (float)c.mOut); } fprintf(f, "\n"); fflush(f); }
// Copy the last minute and a half of the recording into small files that are easy to upload.
static string saveClip() {
  std::lock_guard<std::mutex> l(recMx); if (clipBusy) return "Still saving the last part. Try again in a moment."; if (recDir.empty() || recSecs < 5) return "Press Record first. Then press Save this part when you like what you hear.";
  if (recOn) { int want = ++flushAsk; for (int i = 0; i < 300 && recOn && flushDone < want; i++) usleep(10000); }
  if (clipThread.joinable()) clipThread.join();
  string src = recDir, base = home + "/Music/ChurchMix Recordings/Send to Claude"; mkdir(base.c_str(), 0755); time_t t = time(0); char d[40]; strftime(d, 40, "/%Y-%m-%d %H-%M-%S", localtime(&t)); string dst = base + d; if (mkdir(dst.c_str(), 0755)) return "Could not create the folder. Wait a second and try again.";
  int sr = recSr; double end = recSecs; saveConfig(dst + "/channels.txt"); clipBusy = true;
  clipThread = std::thread([src, dst, sr, end] {
    long len = std::min<long>(90L * sr, 4500000), stop = 0; bool ok = true; int saved = 0; std::vector<string> names; string quiet;
    if (DIR* dir = opendir(src.c_str())) { while (dirent* e = readdir(dir)) { string n = e->d_name; if (n.size() > 4 && n.substr(n.size() - 4) == ".wav") names.push_back(n); } closedir(dir); } std::sort(names.begin(), names.end());
    { std::ifstream f(src + "/Mix.wav", std::ios::binary | std::ios::ate); stop = std::min<long>((long)(end * sr), ((long)f.tellg() - 44) / 6); }
    long from = std::max(0L, stop - len), n = stop - from; if (n <= 0) ok = false;
    for (auto& nm : names) { if (!ok) break; bool mix = nm == "Mix.wav"; int w = mix ? 6 : 3; std::vector<uint8_t> b((size_t)n * w); std::ifstream f(src + "/" + nm, std::ios::binary); f.seekg(44 + (std::streamoff)from * w); f.read((char*)b.data(), b.size()); long got = (long)f.gcount() / w; if (got <= 0) { ok = false; break; }
      for (int c = 0; c < (mix ? 2 : 1); c++) { std::vector<uint8_t> o(44 + got * 2); int peak = 0; for (long i = 0; i < got; i++) { const uint8_t* p = &b[i * w + c * 3]; o[44 + 2 * i] = p[1]; o[45 + 2 * i] = p[2]; peak = std::max(peak, std::abs((int)(int16_t)(p[1] | p[2] << 8))); }
        string name = mix ? (c ? "Mix R.wav" : "Mix L.wav") : nm; if (!mix && peak < 33) { quiet += nm + "\n"; continue; }  // nothing on this channel: do not make them upload it
        uint32_t by = got * 2; auto u32 = [&](int k, uint32_t v) { for (int i = 0; i < 4; i++) o[k + i] = v >> (8 * i); }; memcpy(&o[0], "RIFF", 4); u32(4, by + 36); memcpy(&o[8], "WAVEfmt ", 8); u32(16, 16); o[20] = 1; o[21] = 0; o[22] = 1; o[23] = 0; u32(24, sr); u32(28, sr * 2); o[32] = 2; o[33] = 0; o[34] = 16; o[35] = 0; memcpy(&o[36], "data", 4); u32(40, by);
        std::ofstream q(dst + "/" + name, std::ios::binary); q.write((char*)o.data(), o.size()); q.close(); ok &= q.good(); saved++; } }
    { std::ifstream f(src + "/moves.csv"); std::ofstream q(dst + "/moves.csv"); string s; if (std::getline(f, s)) q << s << "\n"; double a = (double)from / sr; while (std::getline(f, s)) { double x = atof(s.c_str()); if (x >= a && x <= end + 1) q << s << "\n"; } }
    std::ofstream(dst + "/about.txt") << std::fixed << "starts_at_seconds " << (double)from / sr << "\nlength_seconds " << (double)n / sr << "\nsilent channels left out:\n" << quiet;
    std::lock_guard<std::mutex> g(mx); size_t k = dst.rfind('/'); clipMsg = ok ? "Saved the last " + std::to_string((int)(n / sr)) + " seconds, " + std::to_string(saved) + " files. It is in Music > ChurchMix Recordings > Send to Claude > " + dst.substr(k + 1) + "." : "That part could not be saved. Check free disk space. The full recording is not affected."; clipBusy = false; });
  { std::lock_guard<std::mutex> g(mx); clipMsg = ""; } return "Saving this part...";
}
static string startRec() {
  std::lock_guard<std::mutex> l(recMx); if (recOn) return ""; if (!running) return "Press Start first."; if (recThread.joinable()) recThread.join();
  string base = home + "/Music/ChurchMix Recordings"; mkdir((home + "/Music").c_str(), 0755); mkdir(base.c_str(), 0755);
  if (freeGB(base) < 10) return "Less than 10 GB free on this Mac. Clear some space before recording.";
  time_t t = time(0); char d[40]; strftime(d, 40, "/%Y-%m-%d %H-%M-%S", localtime(&t)); recDir = base + d; mkdir(recDir.c_str(), 0755);
  int n = recCh, sr = recSr; auto files = std::make_shared<std::vector<Wav>>(n + 1);
  { std::lock_guard<std::mutex> g(mx); for (int i = 0; i < n; i++) { string who = "Input"; for (int j = 0; j < MAXCH; j++) if (C.ch[j].src == i) { who = chName[j]; break; } char a[16]; snprintf(a, 16, "%02d ", i + 1); if (!(*files)[i].open(recDir + "/" + a + clean(who) + ".wav", 1, sr)) return "Could not create the recording files."; } }
  if (!(*files)[n].open(recDir + "/Mix.wav", 2, sr)) return "Could not create the recording files.";
  saveConfig(recDir + "/channels.txt"); recRing.drop(recRing.avail()); recFail = false; recSecs = 0; recOn = true;
  recThread = std::thread([files, n, sr] {
    const int fr = 2048, w = n + 2; std::vector<float> b(fr * w); double frames = 0, nextRow = 0; int tick = 0; FILE* mv = fopen((recDir + "/moves.csv").c_str(), "w"); movesHead(mv);
    while (true) { int ask = flushAsk; if (ask != flushDone) { for (auto& f : *files) { f.header(); fflush(f.f); } flushDone = ask; } bool on = recOn; size_t have = recRing.avail() / w; int k = (int)std::min<size_t>(have, fr);
      if (k == 0 || (k < fr && on)) { if (!on) break; usleep(10000); continue; }
      for (int i = 0; i < k * w; i++) b[i] = recRing.at(i); recRing.drop(k * w); bool ok = true;
      for (int i = 0; i < n; i++) ok &= (*files)[i].write(&b[i], k, w);
      std::vector<float> m(k * 2); for (int i = 0; i < k; i++) { m[2 * i] = b[i * w + n]; m[2 * i + 1] = b[i * w + n + 1]; } ok &= (*files)[n].write(m.data(), k * 2, 1);
      frames += k; recSecs = (float)(frames / sr); if (frames / sr >= nextRow) { movesRow(mv, frames / sr); nextRow += .5; }
      if (++tick % 200 == 0) { for (auto& f : *files) f.header(); if (freeGB(recDir) < 4) ok = false; }  // files stay readable after a crash
      if (!ok || (*files)[n].bytes > 4100000000u) { recFail = !ok; recOn = false; break; } }
    for (auto& f : *files) f.close(); if (mv) fclose(mv); saveConfig(recDir + "/channels at the end.txt"); });
  return "";
}
static void stopRec() { std::lock_guard<std::mutex> l(recMx); recOn = false; if (recThread.joinable()) recThread.join(); }

// ---------- audio ----------
static ma_context ctx; static ma_device devIn, devOut; static bool haveIn = false, haveOut = false; static std::unique_ptr<Engine> eng; static Ring mixRing; static std::mutex audioMx;
static ma_device devPh; static bool havePh = false; static std::atomic<bool> phOn{false}; static std::atomic<long> phBeats{0}; static Ring phRing; static string phName, phOpen, phMsg;  // listening device. names: hold mx
static std::atomic<bool> practice{false}, playRun{false}; static std::atomic<float> playPos{0}, playLen{0}, playSeek{-1}; static std::thread playThread; static string playDir, liveCfg;  // practising with a recording
struct Resamp {  // absorbs the clock difference between the mixer and the output device
  static const int T = 24, P = 256; float h[P + 1][T]; double frac = 0, base = 1, fill = 0; bool primed = false; size_t target = 2048; float fade = 0; bool count = true;
  void init(double in, double out) { base = in / out; frac = 0; primed = false; fade = 0; double fc = std::min(1.0, out / in) * .97;
    for (int p = 0; p <= P; p++) { double s = 0; for (int i = 0; i < T; i++) { double x = i - (T / 2 - 1) - (double)p / P, v = fabs(x) < 1e-9 ? 1 : sin(M_PI * x * fc) / (M_PI * x * fc), u = x / (T / 2); double w = fabs(u) >= 1 ? 0 : .42 + .5 * cos(M_PI * u) + .08 * cos(2 * M_PI * u); h[p][i] = v * w; s += v * w; } for (auto& v : h[p]) v /= s; } }
  void pull(Ring& r, float* out, int ch, int n) {
    size_t av = r.avail() / 2; if (!primed) { if (av < target + n * base) { memset(out, 0, sizeof(float) * n * ch); return; } size_t extra = av - (size_t)(target + n * base); r.drop(extra * 2); av -= extra; primed = true; fill = target; }
    fill += .02 * ((double)av - n * base - fill); double step = base * (1 + clampf((float)((fill - target) / target) * .002f, -.003f, .003f));
    for (int i = 0; i < n; i++) { float* o = out + i * ch; for (int c = 0; c < ch; c++) o[c] = 0;
      if (r.avail() / 2 < T + 2) { if (primed && count) drops++; primed = false; fade = 0; continue; } if (!primed) continue;
      double ph = frac * P; int p = (int)ph; float a = ph - p, L = 0, R = 0; for (int k = 0; k < T; k++) { float c = h[p][k] + a * (h[p + 1][k] - h[p][k]); L += c * r.at(2 * k); R += c * r.at(2 * k + 1); }
      fade = std::min(1.f, fade + .0005f); L *= fade; R *= fade; if (ch == 1) o[0] = .5f * (L + R); else { o[0] = L; o[1] = R; }
      frac += step; int adv = (int)frac; frac -= adv; r.drop(adv * 2); }
  }
} static rs, rsPh;

static std::vector<float> fake; static int fakeCh = 0;  // test signal in place of a mixer, CHURCHMIX_FAKE only
static void feed(const float* x, int ch, ma_uint32 n, float rate) {
  auto t0 = std::chrono::steady_clock::now(); static thread_local float out[2 * 1024]; static thread_local std::vector<float> rec((MAXCH + 2) * 1024); static thread_local float ph[2 * 1024]; int nc = recCh; bool listen = phOn; if (fakeCh) { static size_t fp = 0; static std::vector<float> fb; fb.resize((size_t)n * fakeCh); for (size_t i = 0; i < fb.size(); i++) fb[i] = fake[(fp + i) % fake.size()]; fp = (fp + fb.size()) % fake.size(); x = fb.data(); ch = fakeCh; }
  for (ma_uint32 o = 0; o < n; o += 1024) { int k = std::min<ma_uint32>(1024, n - o); eng->process(x + (size_t)o * ch, ch, out, k, listen ? ph : nullptr); if (listen) phRing.push(ph, k * 2);
    if (practice && C.soloPhones) { static const float hush[2 * 1024] = {}; mixRing.push(hush, k * 2); } else mixRing.push(out, k * 2);  // practice stays off the stream output when there is somewhere else to listen
    if (recOn) { int w = nc + 2; for (int i = 0; i < k; i++) { memcpy(&rec[i * w], x + (size_t)(o + i) * ch, nc * sizeof(float)); rec[i * w + nc] = out[2 * i]; rec[i * w + nc + 1] = out[2 * i + 1]; } if (!recRing.push(rec.data(), k * w)) recFail = true; } }
  inBeats++; float use = std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count() * rate / std::max<ma_uint32>(n, 1); cpu = cpu + .05f * (use - cpu);
}
static void onIn(ma_device* d, void*, const void* in, ma_uint32 n) { feed((const float*)in, d->capture.channels, n, (float)d->sampleRate); }
static void onPh(ma_device* d, void* out, const void*, ma_uint32 n) { rsPh.pull(phRing, (float*)out, d->playback.channels, n); phBeats++; }
static void onOut(ma_device* d, void* out, const void*, ma_uint32 n) { rs.pull(mixRing, (float*)out, d->playback.channels, n);
  static float g = 1; float want = C.silent ? 0 : 1, pk = 0, *o = (float*)out; for (ma_uint32 i = 0; i < n; i++) { g += (want - g) * .002f; if (want < .5f && g < 1e-4f) g = 0; for (ma_uint32 c = 0; c < d->playback.channels; c++) { *o *= g; pk = std::max(pk, fabsf(*o++)); } }  // while Logic makes the sound, nothing at all goes to the stream from here
  C.sent = std::max(pk, C.sent * .97f); outBeats++; }

struct Dev { string name; ma_device_id id; int ch; };
static void listDevs(std::vector<Dev>& in, std::vector<Dev>& out) {
  ma_device_info *p, *c; ma_uint32 np, nc; if (ma_context_get_devices(&ctx, &p, &np, &c, &nc) != MA_SUCCESS) return;
  auto add = [](ma_device_type t, ma_device_info* a, ma_uint32 n, std::vector<Dev>& v) { for (ma_uint32 i = 0; i < n; i++) { ma_device_info x = a[i]; int ch = 0; if (ma_context_get_device_info(&ctx, t, &a[i].id, &x) == MA_SUCCESS) for (ma_uint32 k = 0; k < x.nativeDataFormatCount; k++) ch = std::max(ch, (int)x.nativeDataFormats[k].channels); v.push_back({a[i].name, a[i].id, ch}); } };
  add(ma_device_type_capture, c, nc, in); add(ma_device_type_playback, p, np, out); if (fakeCh && !out.empty()) { out.push_back(out[0]); out.back().name = "TEST Headphones"; }
}
static void closePhones() { phOn = false; if (havePh) ma_device_uninit(&devPh); havePh = false; std::lock_guard<std::mutex> g(mx); phOpen = ""; }
static bool samePlace(string a) { for (auto& c : a) c = tolower(c); return a.find("multi-output") != string::npos || a.find("aggregate") != string::npos; }
// Opens the listening device on its own. Whatever happens here, the stream keeps running.
static void openPhones() {
  string want, main; { std::lock_guard<std::mutex> g(mx); want = phName; main = outName; } closePhones(); usleep(30000); if (want.empty() || want == main || samePlace(want)) return; std::vector<Dev> in, out; listDevs(in, out); auto say = [](const string& s) { std::lock_guard<std::mutex> g(mx); phMsg = s; };
  for (auto& d : out) if (d.name == want) { ma_device_config b = ma_device_config_init(ma_device_type_playback); b.playback.pDeviceID = &d.id; b.playback.format = ma_format_f32; b.playback.channels = 2; b.sampleRate = 0; b.dataCallback = onPh; b.periodSizeInFrames = 512;
    if (ma_device_init(&ctx, &b, &devPh) != MA_SUCCESS) return say("The Mac would not open the listening device. The stream is not affected."); havePh = true; phRing.init(65536); rsPh.count = false; rsPh.init(recSr, devPh.sampleRate); phOn = true; if (ma_device_start(&devPh) != MA_SUCCESS) { closePhones(); return say("The Mac would not start the listening device. The stream is not affected."); } std::lock_guard<std::mutex> g(mx); phOpen = want; phMsg = ""; return; }
  say("Can't find your listening device. Are the headphones plugged into the Mac mini? The stream is not affected.");
}
static void closeAudio() { running = false; playRun = false; if (playThread.joinable()) playThread.join(); closePhones(); if (haveIn) ma_device_uninit(&devIn); if (haveOut) ma_device_uninit(&devOut); haveIn = haveOut = false; }
static string openAudio() {
  std::lock_guard<std::mutex> l(audioMx); stopRec(); closeAudio(); std::vector<Dev> in, out; listDevs(in, out); string wi, wo; { std::lock_guard<std::mutex> g(mx); wi = inName; wo = outName; } Dev *di = 0, *dn = 0;
  for (auto& d : in) if (d.name == wi) di = &d; for (auto& d : out) if (d.name == wo) dn = &d;
  bool prac = practice; if (!prac && !di) return wi.empty() ? "Choose the input (your X32)." : "Can't find the input \"" + wi + "\". Is it plugged in and turned on?";
  if (!dn) return wo.empty() ? "Choose the output." : "Can't find the output \"" + wo + "\". Is it plugged in and turned on?";
  ma_device_config a = ma_device_config_init(ma_device_type_capture); if (di) { a.capture.pDeviceID = &di->id; a.capture.channels = di->ch > MAXCH ? 0 : di->ch; } a.capture.format = ma_format_f32; a.sampleRate = 0; a.dataCallback = onIn; a.periodSizeInFrames = 256;
  std::vector<string> tape; int tapeSr = 48000;
  if (prac) { tape.assign(MAXCH, ""); string dir; { std::lock_guard<std::mutex> g(mx); dir = playDir; } if (DIR* q = opendir(dir.c_str())) { while (dirent* e = readdir(q)) { string n = e->d_name; int k = atoi(n.c_str()) - 1; if (n.size() > 6 && n.substr(n.size() - 4) == ".wav" && isdigit((unsigned char)n[0]) && k >= 0 && k < MAXCH) tape[k] = dir + "/" + n; } closedir(q); } while (!tape.empty() && tape.back().empty()) tape.pop_back(); if (tape.empty()) return "That recording has no channels in it.";
    for (auto& f : tape) if (!f.empty()) { ma_decoder d; if (ma_decoder_init_file(f.c_str(), nullptr, &d) == MA_SUCCESS) { tapeSr = d.outputSampleRate; ma_decoder_uninit(&d); break; } } }
  else { if (ma_device_init(&ctx, &a, &devIn) != MA_SUCCESS) return "The Mac would not open the input."; haveIn = true; }
  ma_device_config b = ma_device_config_init(ma_device_type_playback); b.playback.pDeviceID = &dn->id; b.playback.format = ma_format_f32; b.playback.channels = 2; b.sampleRate = 0; b.dataCallback = onOut; b.periodSizeInFrames = 256;
  if (ma_device_init(&ctx, &b, &devOut) != MA_SUCCESS) { closeAudio(); return "The Mac would not open the output."; } haveOut = true;
  int nc = prac ? (int)tape.size() : std::min<int>(MAXCH, fakeCh ? fakeCh : devIn.capture.channels), sr = prac ? tapeSr : devIn.sampleRate; eng.reset(new Engine(C)); eng->init((float)sr, nc); recCh = nc; recSr = sr; recRing.init((size_t)(nc + 2) * sr * 4); mixRing.init(65536); rs.init(sr, devOut.sampleRate);
  if (prac) { playRun = true; playThread = std::thread([tape, sr] { size_t n = tape.size(); std::vector<ma_decoder> d(n); std::vector<bool> ok(n); ma_decoder_config dc = ma_decoder_config_init(ma_format_f32, 1, sr); ma_uint64 len = 0; for (size_t i = 0; i < n; i++) if (!tape[i].empty() && (ok[i] = ma_decoder_init_file(tape[i].c_str(), &dc, &d[i]) == MA_SUCCESS)) { ma_uint64 q = 0; ma_decoder_get_length_in_pcm_frames(&d[i], &q); len = std::max(len, q); }
      const int F = 256; std::vector<float> x(F * n), t(F); double at = 0; ma_uint64 pos = 0; playLen = (float)len / sr; auto t0 = std::chrono::steady_clock::now();
      while (playRun && len) { float want = playSeek.exchange(-1); if (want >= 0 || pos >= len) { pos = want >= 0 ? std::min<ma_uint64>(len - 1, (ma_uint64)((double)want * sr)) : 0; for (size_t i = 0; i < n; i++) if (ok[i]) ma_decoder_seek_to_pcm_frame(&d[i], pos); }
        std::fill(x.begin(), x.end(), 0.f); for (size_t i = 0; i < n; i++) if (ok[i]) { ma_uint64 g = 0; ma_decoder_read_pcm_frames(&d[i], t.data(), F, &g); for (ma_uint64 j = 0; j < g; j++) x[j * n + i] = t[j]; }
        feed(x.data(), (int)n, F, (float)sr); pos += F; playPos = (float)pos / sr; at += (double)F / sr; double late = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() - at; if (late < 0) usleep((useconds_t)(-late * 1e6)); else if (late > .5) { t0 = std::chrono::steady_clock::now(); at = 0; } }
      for (size_t i = 0; i < n; i++) if (ok[i]) ma_decoder_uninit(&d[i]); }); if (ma_device_start(&devOut) != MA_SUCCESS) { closeAudio(); return "The Mac would not start the audio."; } }
  else if (ma_device_start(&devIn) != MA_SUCCESS || ma_device_start(&devOut) != MA_SUCCESS) { closeAudio(); return "The Mac would not start the audio."; }
  running = true; return "";
}
static void setStatus(const string& s) { std::lock_guard<std::mutex> g(mx); status_ = s; }
static void watchdog() {  // reopens the audio if a cable is bumped or a device restarts
  long li = -1, lo = -1, lp = -1; int phStuck = 0, stuck = 0, tick = 0; bool first = true;
  while (!quitting) { usleep(500000); if (++tick % 20 == 0) saveConfig("");
    if (!wantRun) { if (running) { stopRec(); std::lock_guard<std::mutex> l(audioMx); closeAudio(); } first = true; stuck = 0; continue; }
    long a = inBeats, b = outBeats; bool dead = !running || a == li || b == lo; li = a; lo = b; stuck = dead ? stuck + 1 : 0;
    if (first || stuck >= 4) { string e = openAudio(); setStatus(e.empty() ? "Running" : e); first = false; stuck = 0; if (!e.empty()) usleep(1000000); }
    if (running) { string want, open; { std::lock_guard<std::mutex> g(mx); want = phName; open = phOpen; } long p = phBeats; if (want != open || (!want.empty() && p == lp)) phStuck++; else phStuck = 0; lp = p; if (want.empty() ? !open.empty() : phStuck && (open.empty() ? phStuck % 6 == 1 : phStuck >= 4 || want != open)) { std::lock_guard<std::mutex> l(audioMx); openPhones(); } } }
}

// ---------- settings ----------
static string cfgPath; static std::mutex cfgMx; static const char* TW[T_COUNT] = {"lowcut", "low", "mud", "pres", "air", "comp"}; static const char *SW[SD_COUNT] = {"s_drums2", "s_verb1", "s_verb2", "s_verb3", "s_slap", "s_delay1", "s_delay3"}, *BW[BV_COUNT] = {"b_low", "b_mud", "b_pres", "b_air", "b_comp", "b_exc"}; static bool newLayout = false;
static bool command(const string& line);
static bool isLook(const string& k); static string slurp(const string& p);
static std::atomic<bool> learnOn{true}; static std::atomic<bool> liveMode{false};  // Rehearsal / Live switch
static string sched = "0 10:30"; static std::atomic<long long> fired{0}, firedShow{0}; static long long clockShift = 0;  // times that turn Live on: "day hh:mm,..." day 0 = Sunday, 7 = every day. sched: hold mx
static std::atomic<long long> nextLive{0};
static long long nowSecs() { return (long long)time(nullptr) + clockShift; }
static string cleanSched(const string& v) { string o; std::istringstream f(v); string e; int n = 0; while (n < 20 && std::getline(f, e, ',')) { int d, h, m; if (sscanf(e.c_str(), "%d %d:%d", &d, &h, &m) != 3 || d < 0 || d > 7 || h < 0 || h > 23 || m < 0 || m > 59) continue; char b[24]; snprintf(b, sizeof b, "%d %02d:%02d", d, h, m); if (("," + o + ",").find(string(",") + b + ",") != string::npos) continue; o += (o.empty() ? "" : ",") + string(b); n++; } return o; }
// The latest scheduled time that has passed (dir -1) or the next one coming (dir 1). 0 = none.
static long long schedTime(int dir) {
  string all; { std::lock_guard<std::mutex> g(mx); all = sched; } long long now = nowSecs(), best = 0; std::istringstream f(all); string e;
  while (std::getline(f, e, ',')) { int d, h, m; if (sscanf(e.c_str(), "%d %d:%d", &d, &h, &m) != 3) continue; for (int k = 0; k <= 7; k++) { time_t t = (time_t)now; tm l; localtime_r(&t, &l); l.tm_mday += k * dir; l.tm_hour = h; l.tm_min = m; l.tm_sec = 0; l.tm_isdst = -1; time_t w = mktime(&l); if (d != 7 && l.tm_wday != d) continue; if (dir < 0 ? (w <= now && w > best) : (w > now && (!best || w < best))) best = w; } }
  return best;
}
static string logicText();
static void saveConfig(const string& path) {
  if (path.empty() && practice) return;  // practising never touches the live settings
  std::ostringstream o; { std::lock_guard<std::mutex> g(mx); o << "in 0 " << inName << "\nout 0 " << outName << "\nphones 0 " << phName << "\nlive 0 " << (int)liveMode << "\nsched 0 " << sched << "\nfired 0 " << fired << "\n"; for (int i = 0; i < MAXCH; i++) o << "name " << i << " " << chName[i] << "\n"; }
  for (int i = 0; i < MAXCH; i++) { auto& c = C.ch[i]; o << "role " << i << " " << c.role << "\nnudge " << i << " " << c.nudge << "\ntaste " << i << " " << c.taste << "\ntastes " << i << " " << c.tasteS << "\ntn " << i << " " << c.tn << "\ntns " << i << " " << c.tnS << "\nmute " << i << " " << (int)c.mute << "\n"; if (c.src != i) o << "src " << i << " " << c.src << "\n"; if (c.ref > -100) o << "ref " << i << " " << c.ref << "\n"; if (!std::isnan(gainSaved[i])) o << "gain " << i << " " << gainSaved[i] << "\n"; if (!c.panAuto) o << "pan " << i << " " << c.pan << "\n"; for (int t = 0; t < T_COUNT; t++) if (c.tw[t] != 0) o << TW[t] << " " << i << " " << c.tw[t] << "\n"; for (int k = 0; k < SD_COUNT; k++) o << SW[k] << " " << i << " " << c.snd[k] << "\n"; for (int q = 0; q < X_COUNT; q++) if (c.fx[q] > FX_AUTO) o << FXS[q].key << " " << i << " " << c.fx[q] << "\n"; if (c.manual) { o << "fader " << i << " " << c.fader << "\n"; if (c.frozen) o << "frozen " << i << " 1\n"; } }
  for (int b = 0; b < B_COUNT; b++) { auto& u = C.bus[b]; o << "b_fader " << b << " " << u.fader << "\nb_mute " << b << " " << (int)u.mute << "\nb_len " << b << " " << u.len << "\n"; for (int k = 0; k < BV_COUNT; k++) o << BW[k] << " " << b << " " << u.v[k] << "\n"; } for (int k = 0; k < SD_COUNT; k++) o << "vsend " << k << " " << C.vsnd[k] << "\n"; o << "scale 0 2\nkit 0 2\nautomix 0 " << (int)C.autoOn << "\nlayout 0 2\nlearn 0 " << (int)learnOn << "\nfollow 0 " << C.follow << "\nverb 0 " << C.verb << "\nunder 0 " << C.under << "\nband 0 " << C.band << "\nloud 0 " << C.loud << "\nwide 0 " << C.wide << "\nmatch 0 " << C.match << "\nmaster 0 " << C.master << "\nip 0 " << mixerIp << "\ndeskmutes 0 " << (int)followMutes << "\n"; if (path.empty()) o << logicText();
  std::lock_guard<std::mutex> l(cfgMx); string p = path.empty() ? cfgPath : path; if (p.empty()) return; { std::ofstream f(p + ".tmp"); f << o.str(); if (!f.good()) return; } rename((p + ".tmp").c_str(), p.c_str());
}
// This church's board, X32 channel 1 to 32. Used the first time ChurchMix opens and by the "Load our Logic layout" button.
// Copied from two photos of the church's Logic mixer (21 December): names, inputs, pans, and which sends are switched on.
// Slot = X32 channel, except iMac R: the template uses input 17 twice, so it sits in the slot of X32 channel 28 (a talkback).
static const struct { const char* name; int role, src; float pan; float snd[SD_COUNT]; } BOARD[32] = {
  {"Keys 1L", 14, 0, -1, {-60, -14, -60, -60, -60, -60, -60}},
  {"Keys 1R", 14, 1, 1, {-60, -60, -60, -60, -60, -60, -60}},
  {"EG 1L", 12, 2, -1, {-60, -60, -60, -60, -60, -60, -60}},
  {"EG 1R", 12, 3, 1, {-60, -60, -60, -60, -60, -60, -60}},
  {"AG 1", 13, 4, -0.31f, {-60, -14, -60, -60, -60, -60, -60}},
  {"Bass DI", 11, 5, 0, {-60, -60, -60, -60, -60, -60, -60}},
  {"Pads L", 15, 6, 0, {-60, -60, -60, -60, -60, -60, -60}},
  {"Pads R", 15, 7, 0, {-60, -60, -60, -60, -60, -60, -60}},
  {"Kick In", 7, 8, 0, {-60, -60, -60, -60, -60, -60, -60}},
  {"Snare Up G", 8, 9, 0, {0, -60, -9, -60, -60, -60, -60}},
  {"Rack", 9, 10, 0, {0, -60, -11, -60, -60, -60, -60}},
  {"Rack 2", 9, 11, -0.02f, {0, -60, -60, -8, -60, -60, -60}},
  {"Floor", R_FLOOR, 12, 0, {0, -60, -11, -60, -60, -60, -60}},
  {"Hi Hat", R_HAT, 13, 0, {-60, -60, -60, -60, -60, -60, -60}},
  {"OH L", 10, 14, -1, {-60, -60, -60, -60, -60, -60, -60}},
  {"OH R", 10, 15, 1, {-60, -60, -60, -60, -60, -60, -60}},
  {"iMac L", 19, 16, -1, {-60, -60, -60, -60, -60, -60, -60}},
  {"Mic 1", 1, 17, 0, {-60, -60, -60, -60, -60, -60, -60}},
  {"Mic 2", 2, 18, 0, {-60, -60, -60, -60, -60, -60, -60}},
  {"Mic 3", 2, 19, 0, {-60, -60, -60, -60, -60, -60, -60}},
  {"Mic 4", 2, 20, 0, {-60, -60, -60, -60, -60, -60, -60}},
  {"Mic 5", 2, 21, 0, {-60, -60, -60, -60, -60, -60, -60}},
  {"Choir Mic L", 3, 22, 0, {-60, -60, -60, -60, -60, -60, -60}},
  {"Choir Mic R", 3, 23, 0, {-60, -60, -60, -60, -60, -60, -60}},
  {"Baptismal MIC", 6, 24, .03f, {-60, -60, -60, -60, -60, -60, -60}},
  {"P-Wireless", 4, 25, 0, {-60, -60, -60, -60, -60, -60, -60}},
  {"LAV 1", R_LAV, 26, 0, {-60, -60, -60, -60, -60, -60, -60}},
  {"iMac R", 19, 16, 1, {-60, -60, -60, -60, -60, -60, -60}},
  {"Talkback 2", 0, 28, 0, {-60, -60, -60, -60, -60, -60, -60}},
  {"Click", 0, 29, 0, {-60, -60, -60, -60, -60, -60, -60}},
  {"Crowd 1L", 17, 30, -1, {-60, -60, -60, -60, -60, -60, -60}},
  {"Crowd 1R", 17, 31, 1, {-60, -60, -60, -60, -60, -60, -60}}};
static const int TWIN = 27, TWIN_OF = 16;
// Left to right, as in the photos. Numbers are slots, letters are shared channels.
static const char* LAYOUT = "8 9 10 11 12 13 14 15 drums drums2 5 2 3 4 0 1 6 7 16 27 22 23 17 18 19 20 21 vox 25 26 24 30 31 verb1 verb2 verb3 slap delay1 delay3 band vocals extra master 28 29";
static void pairUp();
static void resetLook(bool roles) { for (auto& c : C.ch) { c.manual = false; c.nudge = 0; c.taste = c.tasteS = 0; c.tn = c.tnS = 0; c.panAuto = true; for (auto& t : c.tw) t = 0; for (auto& x : c.fx) x = FX_AUTO; if (roles) for (int k = 0; k < SD_COUNT; k++) c.snd[k] = sendFor(c.role, k); c.dirty++; } C.follow = 100; C.busHome(); }
// Two channels of the template differ from the rest of their kind. EG 1R has its own EQ. Rack 2 has no gate, its own EQ, and its fader is all the way down.
static void boardExtras() {
  auto q = [](float a, float g) { return a * (1 + .3f * fabsf(g)); };
  for (int i = 0; i < MAXCH; i++) { auto& c = C.ch[i]; auto put = [&](std::initializer_list<std::pair<int, float>> l) { for (auto& x : l) c.fx[x.first] = x.second; c.dirty++; };
    if (chName[i] == "EG 1R" && c.role == R_EGTR) put({{X_G1, 0}, {X_F2, 890}, {X_G2, -5.5f}, {X_Q2, q(.33f, 5.5f)}, {X_F3, 2160}, {X_G3, -4}, {X_Q3, q(.67f, 4)}});
    if (chName[i] == "Rack 2" && c.role == R_TOM) { put({{X_F1, 540}, {X_G1, -12.5f}, {X_Q1, q(.14f, 12.5f)}, {X_F3, 4400}, {X_G3, -5.5f}, {X_Q3, q(.35f, 5.5f)}, {X_ATT, 2.5f}, {X_GT, 0}}); c.tw[T_LOWCUT] = 120; c.manual = true; c.fader = -60; } } }
static void loadBoard() { std::lock_guard<std::mutex> l(mx); resetLook(false); for (int i = 0; i < 32; i++) { auto& b = BOARD[i]; auto& c = C.ch[i]; chName[i] = b.name; c.role = b.role; c.mute = false; c.solo = false; c.pan = b.pan; c.panAuto = false; for (int k = 0; k < SD_COUNT; k++) c.snd[k] = b.snd[k]; if (c.src != b.src) { c.src = b.src; c.ref = -120; } c.dirty++; } boardExtras(); pairUp(); }
// Before 0.16 a fader had no fixed makeup gain under it. Settings from then are moved to the new scale, so they sound the same.
static void loadText(const string& t, bool lookOnly) {
  bool now = t.find("scale 0 2") != string::npos; std::istringstream f(t); string l; bool mine[MAXCH] = {};
  while (std::getline(f, l)) { string k = l.substr(0, l.find(' ')); if (lookOnly && !isLook(k)) continue; command(l); int i = -1; if (k == "fader" && sscanf(l.c_str(), "fader %d", &i) == 1 && i >= 0 && i < MAXCH) mine[i] = true; }
  if (!lookOnly && t.find("kit 0 1") == string::npos) for (int i = 0; i < MAXCH; i++) {  // before 0.22 the hi-hat was set as cymbals and the floor tom as a plain tom
    string n = chName[i]; for (auto& c : n) c = tolower(c); int r = C.ch[i].role; r = r == R_OH && n.find("hat") != string::npos ? R_HAT : r == R_TOM && n.find("floor") != string::npos ? R_FLOOR : r; if (r != C.ch[i].role) { C.ch[i].role = r; C.ch[i].dirty++; } }
  if (t.find("kit 0 2") == string::npos && t.size() > 40) {  // before 0.22 thresholds were not on Logic's scale. All channels go to the settings of the church's current template
    for (int i = 0; i < MAXCH; i++) { auto& c = C.ch[i]; for (int k : {X_THR, X_GTHR, X_GRED, X_GATT, X_GHOLD, X_GREL}) c.fx[k] = FX_AUTO; if (!lookOnly && c.role == R_PASTOR && chName[i].compare(0, 3, "LAV") == 0) c.role = R_LAV; c.dirty++; }
    auto was = [](int b, float o, float n) { if (fabsf(C.bus[b].len - o) < .5f) { C.bus[b].len = n; C.bus[b].dirty++; } }; was(B_SLAP, 110, 129); was(B_DLY1, 455, 422); was(B_DLY3, 341, 316); boardExtras(); }
  static const float WAS[] = {0, 11.5f, 6, 6, 9, 9, 9, 2, 14, 0, 0, 14, 8, 6, 8, 5, 6, 0, 4, 0, 0, 0, 9};  // the fixed gain of 0.16 to 0.21, by type
  static_assert(sizeof WAS / sizeof *WAS == R_COUNT, "one per type");
  if (!now) for (int i = 0; i < MAXCH; i++) if (mine[i]) C.ch[i].fader = clampf(C.ch[i].fader - WAS[C.ch[i].role], -60, 12); }
static void loadConfig(const string& p) { loadText(slurp(p), false); }
static void pairUp() {  // call with mx held
  auto split = [](string n, char& side) { side = 0; while (!n.empty() && n.back() == ' ') n.pop_back(); string l = n; for (auto& c : l) c = tolower(c); auto ends = [&](const char* e) { size_t k = strlen(e); return l.size() > k && l.compare(l.size() - k, k, e) == 0; };
    size_t cut = 0; if (ends("left")) { side = 'l'; cut = 4; } else if (ends("right")) { side = 'r'; cut = 5; } else if (ends("l") || ends("r")) { char p = n[n.size() - 2]; if (p == ' ' || p == '-' || p == '_' || isdigit((unsigned char)p) || (islower(p) && isupper(n.back()))) { side = l.back(); cut = 1; } }
    l.resize(l.size() - cut); while (!l.empty() && (l.back() == ' ' || l.back() == '-' || l.back() == '_')) l.pop_back(); return l; };
  int p[MAXCH]; for (int& x : p) x = -1; for (int i = 0; i < MAXCH; i++) { char a, b; string n = split(chName[i], a); if (a != 'l') continue; for (int j = 0; j < MAXCH; j++) if (p[j] < 0 && split(chName[j], b) == n && b == 'r') { p[i] = j; p[j] = i; break; } }
  for (int i = 0; i < MAXCH; i++) if (C.ch[i].pair != p[i]) { C.ch[i].pair = p[i]; C.ch[i].dirty++; } }
// Left and right are one instrument: what a person does to one side happens to the other. Pan, sends, names, inputs and types stay separate.
static void linked(const string& line) {
  std::istringstream s(line); string k, v; int i = -1; s >> k >> i; std::getline(s, v); if (i < 0 || i >= MAXCH) return; int m = C.ch[i].pair;
  if (m < 0 || m >= MAXCH || C.ch[m].pair != i || C.ch[i].role == R_OFF || C.ch[m].role == R_OFF) return;
  bool yes = k == "fader" || k == "auto" || k == "mute" || k == "solo" || k == "nudge" || k == "release" || k == "reset"; for (auto q : TW) yes |= k == q; for (auto& q : FXS) yes |= k == q.key; yes |= k == "fxauto"; if (!yes) return;
  command((k == "auto" ? "release" : k) + " " + std::to_string(m) + v); }  // release: giving a fader back already teaches Auto about both sides
static void lockSolos() { C.lockSolo = liveMode && !practice; if (C.lockSolo && !C.soloPhones) for (auto& c : C.ch) c.solo = false; }
// Learning by example: when someone gives a fader back, Auto compares where they had it with where it would have put it, and keeps
// the difference. The first correction counts fully, later ones 60%, so it settles on what they keep asking for.
static string learnMsg; static std::atomic<int> learnN{0};  // learnMsg: hold mx
static string learnFrom(int i) {
  auto& c = C.ch[i]; int r = c.role; if (!learnOn || liveMode || !running || !c.manual || c.frozen || r == R_OFF || r == R_ROOM || r == R_VIDEO || c.mute || c.deskMute) return "";
  bool sp = isSpeech(r), talk = !sp && (c.handScene == S_ALTAR || c.handScene == S_PREACH); float base = talk ? c.mBaseS : c.mBase, f = c.fader; if (c.mHand < 3 || base < -100 || f < -45) return "";  // not heard long enough, or pulled out on purpose
  float raw = clampf(f - base, sp ? -2 : -12, sp ? 3 : talk ? 0 : 6); std::atomic<float>& t = talk ? c.tasteS : c.taste; std::atomic<int>& n = talk ? c.tnS : c.tn; float was = t + (talk ? 0.f : (float)c.nudge); float now = was + (n > 0 || was != 0 ? .6f : 1.f) * (raw - was);
  int m = c.pair; for (int j : {i, m}) if (j >= 0 && j < MAXCH && (j == i || C.ch[j].role == r)) { auto& q = C.ch[j]; (talk ? q.tasteS : q.taste) = now; (talk ? q.tnS : q.tn)++; if (!talk) q.nudge = 0; }  // both sides of a stereo pair
  char b[120]; std::lock_guard<std::mutex> g(mx); snprintf(b, sizeof b, "%s %.1f dB %s%s", chName[i].c_str(), fabsf(now), now < 0 ? "softer" : "louder", talk ? " while someone speaks" : ""); return b; }
static void sayLearned(const string& s) { if (s.empty()) return; std::lock_guard<std::mutex> g(mx); learnMsg = "Auto learned: " + s + " than it would choose itself."; learnN++; }
static string js(const string& s);
#include "logic.h"
static string logicText() { return LG.text(); }
static bool command(const string& line) {
  std::istringstream s(line); string k, v; int i = 0; s >> k >> i; std::getline(s, v); if (!v.empty() && v[0] == ' ') v.erase(0, 1); for (auto& c : v) if ((unsigned char)c < 32) c = ' ';
  float x = (float)atof(v.c_str()); if (!std::isfinite(x)) return false; bool ci = i >= 0 && i < MAXCH;
  if (liveMode && k == "relearn") return false;
  if (k == "lgon") { LG.on = x > 0; return true; } if (k == "lgever") { LG.everLinked = x > 0; return true; } if (k == "lgmap2") { std::lock_guard<std::mutex> g(LG.mx2); LG.map[v] = i; return true; } if (k == "lgref2") { std::lock_guard<std::mutex> g(LG.mx2); LG.refs[i] = x; return true; }
  if (k == "in" || k == "out") { std::lock_guard<std::mutex> g(mx); if (liveMode && !(k == "in" ? inName : outName).empty()) return false; (k == "in" ? inName : outName) = v; if (k == "out" && !phName.empty() && v == phName) { phName = ""; phMsg = ""; C.soloPhones = false; C.compare = false; for (auto& c : C.ch) c.solo = false; } }
  else if (k == "phones") { std::lock_guard<std::mutex> g(mx); if (!v.empty() && (v == outName || samePlace(v))) { phMsg = "That output feeds the stream, so it cannot be the listening device. Pick another one."; return false; } if (v != phName) for (auto& c : C.ch) c.solo = false; phName = v; phMsg = ""; C.compare = false; C.soloPhones = !v.empty(); }
  else if (k == "compare") C.compare = x > 0 && C.soloPhones; else if (k == "seek") playSeek = std::max(0.f, x);
  else if (k == "name" && ci) { std::lock_guard<std::mutex> g(mx); chName[i] = v.substr(0, 40); pairUp(); }
  else if (k == "lead" && ci) {  // this singer leads now, everyone else who sings backs up. Allowed during a service: leaders change
    auto& n = C.ch[i]; int r0 = n.role; if (!isSinger(r0)) return false; auto swp = [](auto& a, auto& b) { auto t = a.load(); a = b.load(); b = t; };
    for (int j = 0; j < MAXCH; j++) if (j != i && C.ch[j].role == R_LEAD) { auto& o = C.ch[j]; if (r0 != R_LEAD) { swp(n.taste, o.taste); swp(n.tasteS, o.tasteS); swp(n.tn, o.tn); swp(n.tnS, o.tnS); r0 = R_LEAD; } o.role = R_BGV; }  // what Auto learned belongs to the place in the mix, not to the mic
    n.role = R_LEAD; }
  else if (k == "role" && ci) { int r = (int)clampf(x, 0, R_COUNT - 1); if (r != C.ch[i].role) { C.ch[i].role = r; C.ch[i].taste = C.ch[i].tasteS = 0; C.ch[i].tn = C.ch[i].tnS = 0; for (int q = 0; q < SD_COUNT; q++) C.ch[i].snd[q] = sendFor(r, q); } }
  else if (k == "taste" && ci) C.ch[i].taste = clampf(x, -12, 6); else if (k == "follow") C.follow = clampf(x, 0, 100); else if (k == "layout") newLayout = x >= 2;
  else if (k == "vsend" && i >= 0 && i < SD_COUNT && i != SD_D2) C.vsnd[i] = clampf(x, -60, 6);
  else if (k == "b_reset" && i >= 0 && i < B_COUNT) { auto& u = C.bus[i]; for (int q = 0; q < BV_COUNT; q++) u.v[q] = q == BV_EXC ? BUSES[i].exc : q == BV_COMP ? BUSES[i].comp : 0; u.len = BUSES[i].len; u.dirty++; if (i == B_VOX) for (int q = 0; q < SD_COUNT; q++) C.vsnd[q] = VOX_SENDS[q]; }
  else if (k.compare(0, 2, "b_") == 0 && i >= 0 && i < B_COUNT) { auto& u = C.bus[i]; if (k == "b_fader") u.fader = clampf(x, -60, i == B_MASTER ? 0 : 12); else if (k == "b_home") u.fader = BUSES[i].home; else if (k == "b_mute") u.mute = x > 0; else if (k == "b_len") { if (BUSES[i].len > 0) u.len = i >= B_SLAP && i <= B_DLY3 ? clampf(x, 40, 1000) : clampf(x, 30, 200); u.dirty++; } else { for (int q = 0; q < BV_COUNT; q++) if (k == BW[q]) { u.v[q] = q < BV_COMP ? clampf(x, -12, 12) : clampf(x, 0, 10); u.dirty++; return true; } return false; } }
  else if (k == "gain" && ci) gainSaved[i] = x;
  else if (k == "nudge" && ci) C.ch[i].nudge = clampf(x, -12, 12);
  else if (k == "ref" && ci) C.ch[i].ref = clampf(x, -120, 0);
  else if (k == "mute" && ci) C.ch[i].mute = x > 0;
  else if (k == "fader" && ci) { C.ch[i].fader = clampf(x, -60, 12); C.ch[i].manual = true; C.ch[i].frozen = false; C.ch[i].moved++; C.ch[i].handScene = (int)C.scene; }
  else if ((k == "auto" || k == "release") && ci && !C.autoOn) return false;  // Auto mix is off: every fader is by hand
  else if (k == "frozen" && ci) C.ch[i].frozen = x > 0 && C.ch[i].manual;
  else if (k == "auto" && ci) { string l = learnFrom(i); C.ch[i].manual = false; sayLearned(l); } else if (k == "release" && ci) C.ch[i].manual = false;
  else if (k == "autoall") { string l; int n = 0; for (int j = 0; j < MAXCH; j++) { string q = learnFrom(j); if (!q.empty()) { n++; if (n < 4) l += (l.empty() ? "" : ", ") + q; } } for (auto& c : C.ch) { c.manual = false; c.frozen = false; } C.autoOn = true; if (n > 3) l += " and " + std::to_string(n - 3) + " more"; sayLearned(l); }
  else if (k == "learn") learnOn = x > 0; else if (k == "tastes" && ci) C.ch[i].tasteS = clampf(x, -12, 0); else if (k == "tn" && ci) C.ch[i].tn = (int)clampf(x, 0, 9999); else if (k == "tns" && ci) C.ch[i].tnS = (int)clampf(x, 0, 9999);
  else if (k == "forget" && ci) { int m = C.ch[i].pair; for (int j : {i, m}) if (j >= 0 && j < MAXCH) { auto& q = C.ch[j]; q.taste = q.tasteS = 0; q.tn = q.tnS = 0; } }
  else if (k == "src" && ci) { C.ch[i].src = (int)clampf(x, -1, MAXCH - 1); C.ch[i].ref = -120; C.ch[i].dirty++; }
  else if (k == "solo" && ci) { if (x > 0 && C.lockSolo && !C.soloPhones) return false; C.ch[i].solo = x > 0; }
  else if (k == "live") { liveMode = x > 0; firedShow = 0; lockSolos(); }
  else if (k == "sched") { { std::lock_guard<std::mutex> g(mx); sched = cleanSched(v); } fired = nowSecs(); }  // a new time counts from its next turn, not one already past
  else if (k == "fired") fired = atoll(v.c_str()); else if (k == "nosolo") { for (auto& c : C.ch) c.solo = false; }
  else if (k == "pan" && ci) { C.ch[i].pan = clampf(x, -1, 1); C.ch[i].panAuto = false; C.ch[i].dirty++; } else if (k == "panauto" && ci) { C.ch[i].panAuto = true; C.ch[i].dirty++; }
  else if (k.compare(0, 2, "x_") == 0 && ci) { for (int q = 0; q < X_COUNT; q++) if (k == FXS[q].key) { C.ch[i].fx[q] = x <= FX_AUTO ? FX_AUTO : clampf(x, FXS[q].lo, FXS[q].hi); C.ch[i].dirty++; return true; } return false; }
  else if (k == "fxauto" && ci) {  // one plug-in back to automatic: 0 EQ, 1 comp, 2 gate, 3 de-esser, 4 ring stop
    static const int at[] = {X_EQ, X_CP, X_GT, X_DS, X_RS, X_COUNT}; int w = (int)clampf(x, 0, 4); for (int q = at[w]; q < at[w + 1]; q++) C.ch[i].fx[q] = FX_AUTO; if (w == 0) C.ch[i].tw[T_LOWCUT] = C.ch[i].tw[T_LOW] = 0; if (w == 1) C.ch[i].tw[T_COMP] = 0; C.ch[i].dirty++; }
  else if (k == "reset" && ci) { for (auto& t : C.ch[i].tw) t = 0; for (auto& q : C.ch[i].fx) q = FX_AUTO; C.ch[i].panAuto = true; C.ch[i].nudge = 0; C.ch[i].dirty++; for (int q = 0; q < SD_COUNT; q++) C.ch[i].snd[q] = sendFor(C.ch[i].role, q); for (auto& b : BOARD) if (chName[i] == b.name && C.ch[i].role == b.role) { C.ch[i].pan = b.pan; C.ch[i].panAuto = false; for (int q = 0; q < SD_COUNT; q++) C.ch[i].snd[q] = b.snd[q]; } }
  else if (k == "deskmutes") followMutes = x > 0;
  else if (k == "master") C.master = clampf(x, -60, 0); else if (k == "ip") { std::lock_guard<std::mutex> g(mx); mixerIp = v; }
  else if (k == "verb") C.verb = clampf(x, -20, 10); else if (k == "under") C.under = clampf(x, -12, 9); else if (k == "band") C.band = clampf(x, -6, 6); else if (k == "loud") C.loud = clampf(x, -24, -12); else if (k == "wide") C.wide = clampf(x, 0, 100); else if (k == "match") C.match = clampf(x, 0, 100);
  else if (k == "scene") C.sceneForce = (int)clampf(x, -1, S_COUNT - 1); else if (k == "automix") { if (x > 0 && !C.autoOn) for (auto& c : C.ch) if (c.frozen) { c.frozen = false; c.manual = false; } C.autoOn = x > 0; if (x <= 0) for (auto& c : C.ch) if (!c.manual) { c.frozen = true; c.manual = true; } }  // one press: the whole desk is by hand
  else if (k == "outmute") C.outMute = x > 0;
  else if (k == "relearn") C.relearn++; else { if (ci) for (int t = 0; t < T_COUNT; t++) if (k == TW[t]) { C.ch[i].tw[t] = t == T_LOWCUT ? (x < 20 ? 0 : clampf(x, 20, 500)) : clampf(x, -12, 12); if (t == T_COMP) C.ch[i].fx[X_THR] = FX_AUTO; C.ch[i].dirty++; return true; } if (ci) for (int q = 0; q < SD_COUNT; q++) if (k == SW[q]) { C.ch[i].snd[q] = clampf(x, -60, 6); return true; } return false; }
  return true;
}
static void applyMix(const string& text) {  // everything except the devices and the X32 address
  resetLook(true); for (auto& c : C.ch) { c.mute = false; c.solo = false; c.ref = -120; } C.sceneForce = -1; C.autoOn = true; C.outMute = false; for (int i = 0; i < MAXCH; i++) if (C.ch[i].src != i) { C.ch[i].src = i; }
  std::istringstream f(text); string l; while (std::getline(f, l)) { string k = l.substr(0, l.find(' ')); if (k != "in" && k != "out" && k != "phones" && k != "layout" && k != "sched" && k != "fired" && k != "live" && k != "ip" && k != "deskmutes") command(l); } }
static string slurp(const string& p) { std::ifstream f(p); std::stringstream s; s << f.rdbuf(); return s.str(); }
static string js(const string& s) { string o = "\""; for (unsigned char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += c; } else if (c < 32) o += ' '; else o += c; } return o + "\""; }
// ---- ideal mix: what the person liked, kept as an offset on top of Auto
static bool isLook(const string& k) { static const char* K[] = {"nudge", "taste", "tastes", "tn", "tns", "pan", "fader", "follow", "vsend", "verb", "under", "band", "loud", "match", "wide", "automix", "frozen", "scale", "kit"}; for (auto q : K) if (k == q) return true; for (auto q : TW) if (k == q) return true; return k.compare(0, 2, "s_") == 0 || k.compare(0, 2, "x_") == 0 || k.compare(0, 2, "b_") == 0; }
static string lookText() { string p = cfgPath + ".look"; saveConfig(p); string t = slurp(p), o, l; unlink(p.c_str()); std::istringstream f(t); while (std::getline(f, l)) if (isLook(l.substr(0, l.find(' ')))) o += l + "\n"; return o + "automix 0 " + (C.autoOn ? "1" : "0") + "\n"; }
static void applyLook(const string& t) { resetLook(true); loadText(t, true); }
static string besideCfg(const char* n) { return cfgPath.substr(0, cfgPath.rfind('/') + 1) + n; }
static bool spit(const string& p, const string& t) { std::ofstream f(p); f << t; return f.good(); }
static string ideal(const string& what) {
  static std::mutex im; std::lock_guard<std::mutex> g(im); if (liveMode) return "The ideal mix is locked while ChurchMix is set to Live."; string best = besideCfg("ideal mix.txt"), old = besideCfg("before ideal mix.txt");
  if (what == "load") { string t = slurp(best); if (t.empty()) return "No ideal mix has been saved yet."; spit(old, lookText()); applyLook(t); saveConfig(""); return "Your ideal mix is back."; }
  if (what == "undo") { string t = slurp(old); if (t.empty()) return "Nothing to undo."; applyLook(t); unlink(old.c_str()); saveConfig(""); return "Back to how it was before."; }
  if (what == "forget") { spit(old, lookText()); for (auto& c : C.ch) { c.taste = c.tasteS = 0; c.tn = c.tnS = 0; } unlink(best.c_str()); saveConfig(""); return "Auto has forgotten everything it learned. Tone, reverb and shared faders stay where they are."; }
  if (what != "save") return "Unknown."; if (!running) return "Press Start first, and mix while the band plays.";
  float raw[MAXCH], sum = 0, wsum = 0; bool use[MAXCH] = {}; int n = 0;
  for (int i = 0; i < MAXCH; i++) { auto& c = C.ch[i]; int r = c.role; raw[i] = c.manual && !c.frozen ? c.fader - c.mBase : c.nudge + c.taste; use[i] = r != R_OFF && r != R_ROOM && r != R_VIDEO && c.mHeard > 8 && c.mBase > -100 && !c.mute && !c.deskMute; if (use[i] && !isSpeech(r)) { float w = powf(10.f, .1f * ROLES[r].target); sum += w * raw[i]; wsum += w; n++; } }
  if (n < 3) return "Not enough music heard yet. Let the band play for about 15 seconds, then press it again.";
  spit(old, lookText()); float mid = sum / wsum, v[MAXCH];  // only the balance matters: overall loudness is Auto's job
  for (int i = 0; i < MAXCH; i++) v[i] = !use[i] ? (float)C.ch[i].taste : isSpeech(C.ch[i].role) ? clampf(raw[i], -2, 3) : clampf(raw[i] - mid, -12, 6);
  for (int i = 0; i < MAXCH; i++) { int m = C.ch[i].pair; if (use[i] && m >= 0 && m < MAXCH && use[m]) C.ch[i].taste = .5f * (v[i] + v[m]); else C.ch[i].taste = v[i]; }
  for (int i = 0; i < MAXCH; i++) if (use[i]) { C.ch[i].nudge = 0; C.ch[i].tn++; }
  if (!C.autoOn) {  // mixing by hand: learn it, but leave every fader where it is until Auto mix is pressed
    for (auto& c : C.ch) c.frozen = true; std::istringstream f(lookText()); string l, o; while (std::getline(f, l)) { string k = l.substr(0, l.find(' ')); if (k != "fader" && k != "frozen" && k != "automix") o += l + "\n"; } spit(best, o + "automix 0 1\n"); saveConfig("");
    return "Saved as your ideal mix from " + std::to_string(n) + " channels. Your faders stay where they are. Press Auto mix when you want Auto to take over and follow it."; }
  for (auto& c : C.ch) { c.manual = false; c.frozen = false; } spit(best, lookText()); saveConfig("");
  return "Saved as your ideal mix from " + std::to_string(n) + " channels. Auto now follows it. If it got worse, press Undo in Whole mix."; }
// ---- named mixes: ideal mixes kept under their own names, one small file each in the folder "mixes"
static std::mutex mixMx; static string mixNow;  // the one in use
static string mixDir() { return besideCfg("mixes"); }
static string mixClean(const string& s) { string o; for (unsigned char c : s) if (c >= 32 && c != 127 && !strchr("/\\:*?\"<>|", c)) o += c; while (!o.empty() && (o[0] == ' ' || o[0] == '.')) o.erase(0, 1); if (o.size() > 48) { o.resize(48); while (!o.empty() && (o.back() & 0xC0) == 0x80) o.pop_back(); if (!o.empty() && (unsigned char)o.back() >= 0xC0) o.pop_back(); } while (!o.empty() && o.back() == ' ') o.pop_back(); return o; }
static std::vector<std::pair<long, string>> mixList() { std::vector<std::pair<long, string>> v; if (DIR* d = opendir(mixDir().c_str())) { while (dirent* e = readdir(d)) { string n = e->d_name; struct stat st; if (n[0] != '.' && n.size() > 4 && n.substr(n.size() - 4) == ".txt" && !stat((mixDir() + "/" + n).c_str(), &st)) v.push_back({(long)st.st_mtime, n.substr(0, n.size() - 4)}); } closedir(d); } std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return strcasecmp(a.second.c_str(), b.second.c_str()) < 0; }); return v; }
static void mixUse(const string& n) { mixNow = n; if (n.empty()) unlink(besideCfg("mix in use.txt").c_str()); else spit(besideCfg("mix in use.txt"), n); }
static bool mixPut(const string& f, const string& t) { return !t.empty() && spit(f + ".new", t) && rename((f + ".new").c_str(), f.c_str()) == 0; }  // never leaves half a mix behind
static void mixInit() { if (mkdir(mixDir().c_str(), 0755) == 0) { string t = slurp(besideCfg("ideal mix.txt")); if (!t.empty() && mixPut(mixDir() + "/My ideal mix.txt", t)) mixUse("My ideal mix"); } mixNow = slurp(besideCfg("mix in use.txt")); }
static string mixesJson() { std::lock_guard<std::mutex> g(mixMx); string o = "["; for (auto& m : mixList()) o += (o.size() > 1 ? ",{\"n\":" : "{\"n\":") + js(m.second) + ",\"t\":" + std::to_string(m.first) + "}"; return o + "]"; }
static string mixes(const string& what) {
  std::lock_guard<std::mutex> g(mixMx); if (liveMode) return "Saved mixes are locked while ChurchMix is set to Live."; size_t sp = what.find(' '); string k = what.substr(0, sp), n = sp == string::npos ? "" : mixClean(what.substr(sp + 1)), had;
  if (k == "undo" || k == "forget" || k == "load") { string r = ideal(k); if (k != "load") mixUse(""); return r; }
  if (n.empty()) return "Type a name first."; for (auto& m : mixList()) if (!strcasecmp(m.second.c_str(), n.c_str())) had = m.second; if (!had.empty()) n = had; string f = mixDir() + "/" + n + ".txt", best = besideCfg("ideal mix.txt");
  if (k == "use") { string t = slurp(f); if (had.empty() || t.empty()) return "That mix could not be found."; spit(besideCfg("before ideal mix.txt"), lookText()); spit(best, t); applyLook(t); saveConfig(""); mixUse(n); return "Now using \"" + n + "\". Auto works from there."; }
  if (k == "delete") { if (had.empty() || unlink(f.c_str())) return "That mix could not be found."; if (mixNow == n) mixUse(""); return "Deleted \"" + n + "\". What you hear has not changed."; }
  if (k != "save") return "Unknown.";
  string r = ideal("save"), t; bool learned = r.compare(0, 5, "Saved") == 0;
  if (learned) t = slurp(best);
  else {  // nobody is playing now: what Auto already knows can still be kept, but faders moved by hand could not be learned
    for (auto& c : C.ch) if (c.manual && !c.frozen && c.role != R_OFF && c.role != R_ROOM && c.role != R_VIDEO) return "Not saved. Auto can only learn the yellow faders while the band plays. Let them play about 15 seconds, then save again.";
    std::istringstream l(lookText()); string s; while (std::getline(l, s)) { string q = s.substr(0, s.find(' ')); if (q != "fader" && q != "frozen" && q != "automix") t += s + "\n"; } t += "automix 0 1\n"; spit(best, t); }
  if (!mixPut(f, t)) return "Could not save the mix. Check free disk space."; mixUse(n);
  return "Saved \"" + n + "\"." + (!C.autoOn ? " Your faders stay where they are until you press Auto mix." : learned ? " Auto now follows it." : ""); }
static std::mutex pracMx;
static string startPractice(const string& name) {
  if (liveMode) return "ChurchMix is set to Live. Switch to Rehearsal to practice.";
  std::lock_guard<std::mutex> l(pracMx); if (practice || wantRun || running) return "Press Stop first. Practice only works while the live mix is stopped."; if (name.empty() || name[0] == '.' || name.find('/') != string::npos) return "Choose a recording.";
  string dir = home + "/Music/ChurchMix Recordings/" + name, mix = slurp(dir + "/channels.txt"); if (mix.empty()) return "That recording has no settings file, so it can't be opened.";
  saveConfig(""); { std::lock_guard<std::mutex> g(cfgMx); liveCfg = slurp(cfgPath); } if (liveCfg.empty()) return "The live settings could not be saved, so practice was not started."; { std::lock_guard<std::mutex> g(mx); playDir = dir; } practice = true; lockSolos(); applyMix(mix); playSeek = -1; playPos = 0; setStatus("Starting"); wantRun = true; return ""; }
static string endPractice(bool keep) {
  std::lock_guard<std::mutex> l(pracMx); if (!practice) return ""; wantRun = false; for (int i = 0; i < 100; i++) { usleep(50000); if (!running) { std::lock_guard<std::mutex> a(audioMx); if (!haveOut) break; } } setStatus("Stopped");
  if (!keep) applyMix(liveCfg); else { std::istringstream f(liveCfg); string s; for (auto& c : C.ch) { c.ref = -120; c.solo = false; } while (std::getline(f, s)) { string k = s.substr(0, s.find(' ')); if (k == "name" || k == "role" || k == "src" || k == "ref" || k == "gain" || k == "mute") command(s); } }
  practice = false; lockSolos(); saveConfig(""); return keep ? "Your practice mix is now the live mix." : "Practice ended. Your live settings are back exactly as they were."; }
static string tapes() { std::vector<string> v; string base = home + "/Music/ChurchMix Recordings"; if (DIR* d = opendir(base.c_str())) { while (dirent* e = readdir(d)) { string n = e->d_name; if (n[0] != '.' && access((base + "/" + n + "/Mix.wav").c_str(), F_OK) == 0 && access((base + "/" + n + "/channels.txt").c_str(), F_OK) == 0) v.push_back(n); } closedir(d); } std::sort(v.rbegin(), v.rend()); return std::accumulate(v.begin(), v.end(), string(), [](const string& a, const string& b) { return a + (a.empty() ? "" : "\n") + b; }); }
static string stateJson() {
  std::ostringstream o; o.precision(4); std::lock_guard<std::mutex> g(mx);
  o << "{\"status\":" << js(status_) << ",\"running\":" << (running ? 1 : 0) << ",\"want\":" << (wantRun ? 1 : 0) << ",\"in\":" << js(inName) << ",\"out\":" << js(outName) << ",\"ph\":" << js(phName) << ",\"phok\":" << (int)(!phOpen.empty() && phOpen == phName) << ",\"phmsg\":" << js(phMsg) << ",\"cmp\":" << (int)C.compare << ",\"live\":" << (int)liveMode << ",\"sched\":" << js(sched) << ",\"next\":" << nextLive << ",\"auto_at\":" << firedShow << ",\"lock\":" << (int)(C.lockSolo && !C.soloPhones) << ",\"prac\":" << (int)practice << ",\"pos\":" << (int)playPos << ",\"len\":" << (int)playLen << ",\"nch\":" << recCh << ",\"sr\":" << recSr << ",\"cpu\":" << cpu << ",\"drops\":" << drops
    << ",\"rec\":" << (recOn ? 1 : 0) << ",\"recFail\":" << (recFail ? 1 : 0) << ",\"recSecs\":" << (int)recSecs << ",\"clip\":" << js(clipMsg) << ",\"auto\":" << (C.autoOn ? 1 : 0) << ",\"outmute\":" << (C.outMute ? 1 : 0) << ",\"scene\":" << C.scene << ",\"force\":" << C.sceneForce
    << ",\"L\":" << C.mL << ",\"R\":" << C.mR << ",\"lufs\":" << C.lufs << ",\"lim\":" << C.limGr << ",\"verb\":" << C.verb << ",\"under\":" << C.under << ",\"band\":" << C.band << ",\"loud\":" << C.loud << ",\"wide\":" << C.wide << ",\"match\":" << C.match << ",\"fm\":" << (int)followMutes << ",\"glink\":" << gainLink << ",\"master\":" << C.master << ",\"ip\":" << js(mixerIp) << ",\"follow\":" << C.follow << ",\"learn\":" << (int)learnOn << ",\"ln\":" << learnN << ",\"lmsg\":" << js(learnMsg)<< ",\"ideal\":" << (access(besideCfg("ideal mix.txt").c_str(), F_OK) == 0) << ",\"mix\":" << js(mixNow) << ",\"undo\":" << (access(besideCfg("before ideal mix.txt").c_str(), F_OK) == 0) << ",\"bus\":[";
  for (int b = 0; b < B_COUNT; b++) { auto& u = C.bus[b]; o << (b ? "," : "") << "{\"f\":" << u.fader << ",\"m\":" << (int)u.mute << ",\"o\":" << u.m << ",\"gr\":" << u.gr << ",\"len\":" << u.len << ",\"v\":["; for (int k = 0; k < BV_COUNT; k++) o << (k ? "," : "") << u.v[k]; o << "]}"; } o << "],\"vs\":["; for (int k = 0; k < SD_COUNT; k++) o << (k ? "," : "") << C.vsnd[k]; o << "],\"ch\":[";
  for (int i = 0; i < MAXCH; i++) { auto& c = C.ch[i]; o << (i ? "," : "") << "{\"n\":" << js(chName[i]) << ",\"r\":" << c.role << ",\"m\":" << (int)c.mute << ",\"man\":" << (int)c.manual << ",\"f\":" << c.fader << ",\"nu\":" << c.nudge << ",\"ta\":" << c.taste << ",\"ts\":" << c.tasteS << ",\"tn\":" << c.tn + c.tnS << ",\"sn\":[" << c.snd[0] << "," << c.snd[1] << "," << c.snd[2] << "," << c.snd[3] << "," << c.snd[4] << "," << c.snd[5] << "," << c.snd[6] << "]" << ",\"i\":" << c.mIn << ",\"o\":" << c.mOut << ",\"a\":" << (int)c.mActive << ",\"k\":" << c.mNotch << ",\"s\":" << c.src << ",\"dm\":" << (int)c.deskMute << ",\"pr\":" << c.pair << ",\"so\":" << (int)c.solo << ",\"p\":" << (running || c.panAuto ? (float)c.mPan : (float)c.pan) << ",\"pa\":" << (int)c.panAuto << ",\"gr\":" << c.mGr << ",\"t\":["; for (int t = 0; t < T_COUNT; t++) o << (t ? "," : "") << c.tw[t]; o << "],\"lv\":" << c.mLev << ",\"th\":" << c.mThr << ",\"ud\":" << c.mUnd << ",\"st\":" << c.mSet << ",\"ms\":" << c.mMiss << ",\"gg\":" << c.mGate << ",\"rf\":[" << c.mRing[0] << "," << c.mRing[1] << "," << c.mRing[2] << "," << c.mRing[3] << "],\"x\":{"; bool any = false; for (int q = 0; q < X_COUNT; q++) if (c.fx[q] > FX_AUTO) { o << (any ? "," : "") << "\"" << (FXS[q].key + 2) << "\":" << c.fx[q]; any = true; } o << "}}"; }
  o << "],\"lg\":{" << LG.json() << "}}"; return o.str();
}
static string devJson() { static std::mutex dm; std::lock_guard<std::mutex> l(dm); std::vector<Dev> a, b; listDevs(a, b); std::ostringstream o; auto put = [&](std::vector<Dev>& v) { for (size_t i = 0; i < v.size(); i++) o << (i ? "," : "") << "{\"n\":" << js(v[i].name) << ",\"c\":" << v[i].ch << "}"; }; o << "{\"in\":["; put(a); o << "],\"out\":["; put(b); o << "],\"roles\":["; for (int i = 0; i < R_COUNT; i++) o << (i ? "," : "") << js(ROLES[i].name); o << "],\"layout\":" << js(LAYOUT) << ",\"bus\":["; for (int b = 0; b < B_COUNT; b++) o << (b ? "," : "") << "{\"k\":" << js(BUSES[b].key) << ",\"n\":" << js(BUSES[b].name) << ",\"i\":" << js(BUSES[b].in) << ",\"h\":" << BUSES[b].home << "}"; o << "],\"on\":["; for (int k = 0; k < SD_COUNT; k++) o << (k ? "," : "") << SEND_ON[k]; o << "],\"eq\":["; for (int i = 0; i < R_COUNT; i++) { auto& d = ROLES[i]; o << (i ? ",[" : "[") << d.group << "," << d.hpf; for (float v : {d.f1, d.g1, d.q1, d.f2, d.g2, d.q2, d.f3, d.g3, d.q3, d.shF, d.shG, d.cThr, d.cRat, d.cAtt, d.cRel, d.expDepth}) o << "," << v; auto h = shapeOf(i); auto g = gateOf(i); o << "," << h.lo2 << "," << h.hc << "," << h.hc2 << "," << h.sub << "," << (g.hi > 0) << "," << g.hold << "," << g.rel << "]"; } o << "]}"; return o.str(); }

// While Logic makes the sound, faders and mutes on the screen are Logic's faders and mutes.
static bool logicCmd(const string& line) {
  std::istringstream s(line); string k; int i = -1; float x = 0; s >> k >> i >> x; if (!std::isfinite(x)) return true;
  if (k == "lgmode") { LG.on = i > 0; if (LG.on) for (auto& c : C.ch) if (!C.soloPhones) c.solo = false; saveConfig(""); return true; }
  if (k == "lgkeep") { LG.keep(); saveConfig(""); return true; } if (k == "lgsure") { LG.sureAll(); saveConfig(""); return true; } if (k == "lgscan") { LG.rescan = 1; return true; } if (k == "lgpick") { LG.pick(i, (int)x); saveConfig(""); return true; }
  if (k == "autoall" && LG.linked && LG.on) { std::lock_guard<std::mutex> l(LG.mx2); for (auto& t : LG.it) t.yours = false; return false; }
  if (!LG.take(k, i, x)) return false; if (k != "solo" && k != "outmute" && k != "master" && k.compare(0, 2, "b_") && i >= 0 && i < MAXCH) { int m = C.ch[i].pair; if (m >= 0 && m < MAXCH && C.ch[m].pair == i) LG.take(k, m, x); } return true; }

static int PORT = 8032;
static bool x32Addr(sockaddr_in& a) { std::lock_guard<std::mutex> g(mx); a = sockaddr_in{}; a.sin_family = AF_INET; a.sin_port = htons(10023); return inet_pton(AF_INET, mixerIp.c_str(), &a.sin_addr) == 1; }
// Watch the X32's preamp gain knobs, so a gain change is cancelled exactly instead of being guessed from the sound.
// Questions only: this never changes anything on the mixer.
struct Desk {  // where every X32 channel and every USB channel gets its sound from; -1 = not heard back yet
  int card[4], in[4], uin[32], uout[48], src[32], on[32];
  void clear() { for (int* p = card; p < card + sizeof(Desk) / sizeof(int); p++) *p = -1; }
  static int bank(int r, int k) { return r < 0 ? -1 : r <= 3 ? r * 8 + k : r <= 9 ? 32 + (r - 4) * 8 + k : r <= 15 ? 80 + (r - 10) * 8 + k : -2; }
  static int user(int v) { return v < 0 ? -1 : v >= 1 && v <= 128 ? v - 1 : -2; }  // -2 = no preamp behind it
  int usbPreamp(int i) const { int r = card[i / 8], k = i % 8; return r >= 26 && r <= 31 ? user(uout[(r - 26) * 8 + k]) : r >= 32 && r <= 35 ? user(uin[(r - 32) * 8 + k]) : bank(r, k); }
  int chanPreamp(int c) const { int v = src[c]; if (v < 0) return -1; if (v < 1 || v > 32) return -2; int r = in[(v - 1) / 8], k = (v - 1) % 8; return r >= 20 && r <= 23 ? user(uin[(r - 20) * 8 + k]) : bank(r, k); }
};
static Desk desk;
static void gainWatch() {
  desk.clear(); int s = socket(AF_INET, SOCK_DGRAM, 0); timeval tv{0, 20000}; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); int big = 1 << 18; setsockopt(s, SOL_SOCKET, SO_RCVBUF, &big, sizeof big); string last; int tick = 0, silent = 0, sent = 0; sockaddr_in a{};
  auto ask = [&](const char* f, int n = 0) { char q[64] = {}; snprintf(q, 60, f, n); sendto(s, q, (strlen(q) / 4 + 1) * 4, 0, (sockaddr*)&a, sizeof a); if (++sent % 8 == 0) usleep(1000); };
  static const char* B[4] = {"1-8", "9-16", "17-24", "25-32"};
  while (!quitting) {
    if (practice) { for (auto& c : C.ch) c.deskMute = false; tick = 0; usleep(200000); continue; }  // a recording has nothing to do with where the knobs are now
    string ip; { std::lock_guard<std::mutex> g(mx); ip = mixerIp; } if (ip != last) { last = ip; tick = 0; silent = 0; gainLink = 0; std::lock_guard<std::mutex> g(gainMx); desk.clear(); for (float& g : gainNow) g = NAN; }
    if (!x32Addr(a)) { gainLink = 0; for (auto& c : C.ch) c.deskMute = false; usleep(300000); continue; }
    if (silent > 20) { usleep(2000000); tick = 0; }  // mixer is off: ask gently
    if (tick++ % 20 == 0) { for (auto b : B) { ask((string("/config/routing/CARD/") + b).c_str()); ask((string("/config/routing/IN/") + b).c_str()); } for (int i = 1; i <= 32; i++) { ask("/config/userrout/in/%02d", i); ask("/ch/%02d/config/source", i); } for (int i = 1; i <= 48; i++) ask("/config/userrout/out/%02d", i); }
    for (int i = 1; i <= 32; i++) ask("/ch/%02d/mix/on", i);
    if (running) { bool done[128] = {}; for (int i = 0; i < MAXCH; i++) { int h = desk.usbPreamp(i); if (h >= 0 && !done[h]) { done[h] = true; ask("/headamp/%03d/gain", h); } } }
    char b[256]; ssize_t k; int seen = 0; auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(110);
    while (std::chrono::steady_clock::now() < end) { sockaddr_in from{}; socklen_t fl = sizeof from; k = recvfrom(s, b, 255, 0, (sockaddr*)&from, &fl); if (k <= 0 || from.sin_addr.s_addr != a.sin_addr.s_addr) continue; b[k] = 0; seen++; size_t p = (strlen(b) / 4 + 1) * 4; if (p + 8 > (size_t)k) continue; uint32_t v; memcpy(&v, b + p + 4, 4); v = ntohl(v); int n = 0; char t[8] = {};
      std::lock_guard<std::mutex> g(gainMx);
      if (!strncmp(b + p, ",i", 2)) { int x = (int)v;
        for (int r = 0; r < 4; r++) { if (b == string("/config/routing/CARD/") + B[r]) desk.card[r] = x; if (b == string("/config/routing/IN/") + B[r]) desk.in[r] = x; }
        if (sscanf(b, "/config/userrout/in/%d", &n) == 1 && n >= 1 && n <= 32) desk.uin[n - 1] = x; else if (sscanf(b, "/config/userrout/out/%d", &n) == 1 && n >= 1 && n <= 48) desk.uout[n - 1] = x;
        else if (sscanf(b, "/ch/%d/%6[a-z]", &n, t) == 2 && n >= 1 && n <= 32) { if (strstr(b, "/config/source")) desk.src[n - 1] = x; else if (strstr(b, "/mix/on")) desk.on[n - 1] = x; } }
      else if (running && sscanf(b, "/headamp/%d/gain", &n) == 1 && !strncmp(b + p, ",f", 2)) { float f; memcpy(&f, &v, 4); if (!(f >= 0 && f <= 1)) continue; float db = f * 72 - 12;
        for (int i = 0; i < MAXCH; i++) if (desk.usbPreamp(i) == n) { float before = std::isnan(gainNow[i]) ? gainSaved[i] : gainNow[i]; gainNow[i] = db;  // saved gain: someone changed it since last time
          if (!std::isnan(before) && fabsf(db - before) > .2f) for (auto& c : C.ch) if (c.src == i) { float o = c.gainStep; while (!c.gainStep.compare_exchange_weak(o, o + db - before)) {} } gainSaved[i] = db; } } }
    silent = seen ? 0 : silent + 1; int n = 0; std::lock_guard<std::mutex> g(gainMx); for (float g : gainNow) n += !std::isnan(g); gainLink = silent > 10 ? 0 : n;
    for (auto& c : C.ch) { int h = c.src >= 0 ? desk.usbPreamp(c.src) : -1; bool any = false, open = false; for (int j = 0; j < 32; j++) if (h >= 0 && desk.chanPreamp(j) == h && desk.on[j] >= 0) { any = true; open |= desk.on[j] == 1; } c.deskMute = followMutes && silent <= 10 && any && !open && c.role != R_ROOM; } }
  close(s);
}
// Line ChurchMix channels up with the X32's: channel 9 here listens to whichever USB channel carries X32 channel 9.
static string matchInputs() {
  for (int w = 0; w < 30; w++) { { std::lock_guard<std::mutex> g(gainMx); bool all = true; for (int v : desk.card) all &= v >= 0; for (int v : desk.in) all &= v >= 0; for (int v : desk.src) all &= v >= 0; for (int i = 0; i < 32; i++) all &= desk.usbPreamp(i) != -1 && desk.chanPreamp(i) != -1; if (all) break; } usleep(100000); }
  std::lock_guard<std::mutex> g(gainMx); string miss; int hit = 0, unknown = 0;
  int twin = C.ch[TWIN].src == C.ch[TWIN_OF].src && C.ch[TWIN].role != R_OFF ? TWIN : -1;
  for (int j = 0; j < 32; j++) { if (j == twin) continue; int h = desk.chanPreamp(j), at = -1; if (h == -1) { unknown++; continue; } if (h >= 0) for (int i = 0; i < 32 && at < 0; i++) if (desk.usbPreamp(i) == h) at = i;
    if (at < 0) { std::lock_guard<std::mutex> l(mx); miss += (miss.empty() ? "" : ", ") + chName[j]; } else hit++; if (C.ch[j].src != at) { C.ch[j].src = at; C.ch[j].ref = -120; C.ch[j].dirty++; } }
  if (twin >= 0 && C.ch[TWIN].src != C.ch[TWIN_OF].src) { C.ch[TWIN].src = (int)C.ch[TWIN_OF].src; C.ch[TWIN].ref = -120; C.ch[TWIN].dirty++; }
  if (unknown || !hit) return "The X32's routing could not be read fully, so check each input by talking into the mic.";
  return std::to_string(hit) + " channels matched to their X32 inputs. Your channel names stay as they are." + (miss.empty() ? "" : " Not being sent to this Mac: " + miss + ".");
}
// Ask the X32 for its channel names. Questions only: this never changes anything on the mixer.
static string deskName[MAXCH];  // the X32's own names, only used in messages
static string x32Names() {
  string ip; { std::lock_guard<std::mutex> g(mx); ip = mixerIp; } sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(10023); if (inet_pton(AF_INET, ip.c_str(), &a.sin_addr) != 1) return "Type the X32's IP address, like 192.168.1.50. On the X32 it is under Setup > Network.";
  int s = socket(AF_INET, SOCK_DGRAM, 0); if (s < 0) return "Could not open the network."; timeval tv{0, 120000}; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); string got[MAXCH]; bool have[MAXCH] = {}; int n = 0;
  for (int round = 0; round < 4 && n < 32; round++) { for (int i = 0; i < 32; i++) if (!have[i]) { char q[24] = {}; snprintf(q, sizeof q, "/ch/%02d/config/name", i + 1); sendto(s, q, 24, 0, (sockaddr*)&a, sizeof a); usleep(1500); }
    char b[256]; ssize_t k; while (n < 32 && (k = recv(s, b, 255, 0)) > 0) { b[k] = 0; int c = 0; if (k < 28 || sscanf(b, "/ch/%02d/config/name", &c) != 1 || c < 1 || c > 32) continue; size_t p = (strlen(b) / 4 + 1) * 4; if (p + 4 >= (size_t)k || strncmp(b + p, ",s", 2)) continue; if (!have[c - 1]) { have[c - 1] = true; n++; } got[c - 1] = b + p + 4; } if (!n && round) break; }
  close(s); if (!n) return "The X32 did not answer at " + ip + ". Check the address, and that this Mac and the X32 are on the same network. This is optional: you can type names instead."; std::lock_guard<std::mutex> g(mx); for (int i = 0; i < 32; i++) if (!got[i].empty()) { for (auto& c : got[i]) if ((unsigned char)c < 32) c = ' '; deskName[i] = got[i].substr(0, 40); } return "";
}
static void client(int fd) {
  timeval tv{3, 0}; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); int one = 1;
#ifdef SO_NOSIGPIPE
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
  (void)one; string q; char b[4096]; size_t he; ssize_t n;
  while ((he = q.find("\r\n\r\n")) == string::npos && q.size() < 16384 && (n = recv(fd, b, sizeof b, 0)) > 0) q.append(b, n);
  string body, type = "text/plain", code = "200 OK";
  if (he != string::npos) {
    string head = q.substr(0, he), low = head; for (auto& c : low) c = tolower(c); size_t cl = 0, p = low.find("content-length:"); if (p != string::npos) cl = std::min<size_t>(strtoul(low.c_str() + p + 15, 0, 10), 16384);
    while (q.size() < he + 4 + cl && (n = recv(fd, b, sizeof b, 0)) > 0) q.append(b, n);
    string data = q.substr(he + 4), hp = std::to_string(PORT); bool local = low.find("host: 127.0.0.1:" + hp) != string::npos || low.find("host: localhost:" + hp) != string::npos;
    bool post = head.rfind("POST ", 0) == 0, trusted = low.find("x-churchmix:") != string::npos; string path = head.substr(head.find(' ') + 1); path = path.substr(0, path.find(' '));
    if (!local || (post && !trusted)) { code = "403 Forbidden"; body = "no"; }  // other web pages cannot touch the mix
    else if (path == "/") { type = "text/html; charset=utf-8"; body = UI_HTML; } else if (path == "/state") { type = "application/json"; body = stateJson(); } else if (path == "/devices") { type = "application/json"; body = devJson(); }
    else if (post && path == "/cmd") { if (!logicCmd(data)) { command(data); linked(data); } body = "ok"; }
    else if (path == "/recordings") body = tapes();
    else if (post && path == "/ideal") body = mixes(data == "save" ? "save " + (mixNow.empty() ? string("My ideal mix") : mixNow) : data);
    else if (path == "/mixes") { type = "application/json"; body = mixesJson(); } else if (post && path == "/mix") body = mixes(data);
    else if (post && path == "/practice") body = startPractice(data);
    else if (post && path == "/practice/end") body = endPractice(data == "keep");
    else if (post && path == "/start") { saveConfig(""); setStatus("Starting"); wantRun = true; body = "ok"; }
    else if (post && path == "/stop" && practice) body = endPractice(false);
    else if (post && path == "/stop") { wantRun = false; setStatus("Stopped"); body = "ok"; }
    else if (post && path == "/rec") { if (recOn) stopRec(); else body = startRec(); }
    else if (post && path == "/clip") body = saveClip();
    else if (post && path == "/board" && liveMode) body = "Locked while ChurchMix is set to Live.";
    else if (post && path == "/names" && liveMode) body = "Locked while ChurchMix is set to Live.";
    else if (post && path == "/board") { loadBoard(); body = "Your Logic layout is loaded: names, inputs, types, pans, sends and shared faders, as in the photos."; }
    else if (post && path == "/names") { body = x32Names(); if (body.empty()) body = matchInputs(); }
    else if (post && path == "/quit") { body = "ok"; quitting = true; }
    else { code = "404 Not Found"; body = "not found"; }
  }
  string r = "HTTP/1.1 " + code + "\r\nContent-Type: " + type + "\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body; size_t o = 0; while (o < r.size() && (n = send(fd, r.data() + o, r.size() - o, 0)) > 0) o += n; close(fd);
}
static void openPage() {
  if (getenv("CHURCHMIX_WINDOW")) return;  // the ChurchMix window shows the page itself
#ifdef __APPLE__
  if (system(("open http://127.0.0.1:" + std::to_string(PORT)).c_str())) {}
#endif
}

// ---------- mix a recorded folder without any audio device ----------
static int render(const string& dir, const string& out) {
  loadConfig(dir + "/channels.txt"); for (auto& c : C.ch) c.ref = -120; std::vector<string> fs(MAXCH); DIR* d = opendir(dir.c_str()); if (!d) { fprintf(stderr, "can't open %s\n", dir.c_str()); return 1; }
  while (dirent* e = readdir(d)) { string n = e->d_name; if (n.size() > 6 && n.substr(n.size() - 4) == ".wav" && isdigit(n[0]) && isdigit(n[1])) { int i = atoi(n.substr(0, 2).c_str()) - 1; if (i >= 0 && i < MAXCH) fs[i] = dir + "/" + n; } } closedir(d);
  std::vector<ma_decoder> dec(MAXCH); std::vector<bool> ok(MAXCH); ma_decoder_config dc = ma_decoder_config_init(ma_format_f32, 1, 48000); int nc = 0; for (int i = 0; i < MAXCH; i++) if (!fs[i].empty()) { ok[i] = ma_decoder_init_file(fs[i].c_str(), &dc, &dec[i]) == MA_SUCCESS; if (ok[i]) nc = i + 1; }
  if (!nc) { fprintf(stderr, "no recordings found\n"); return 1; } Engine e(C); e.init(48000, nc); Wav w; if (!w.open(out, 2, 48000)) return 1; const int F = 480; std::vector<float> x(F * nc), t(F); float o[2 * F]; std::ofstream log(out + ".csv"); log << "t,scene,lufs,duck,lev"; for (int i = 0; i < nc; i++) log << ",out" << i + 1 << ",fader" << i + 1 << ",notch" << i + 1; log << "\n"; long k = 0;
  auto t0 = std::chrono::steady_clock::now();
  while (true) { ma_uint64 most = 0; std::fill(x.begin(), x.end(), 0.f); for (int i = 0; i < nc; i++) if (ok[i]) { ma_uint64 g = 0; ma_decoder_read_pcm_frames(&dec[i], t.data(), F, &g); most = std::max(most, g); for (ma_uint64 j = 0; j < g; j++) x[j * nc + i] = t[j]; } if (!most) break;
    e.process(x.data(), nc, o, F); w.write(o, 2 * F, 1); if (++k % 10 == 0) { log << k * .01 << "," << C.scene << "," << C.lufs << "," << e.duck << "," << e.lev; for (int i = 0; i < nc; i++) log << "," << C.ch[i].mOut << "," << C.ch[i].mGain << "," << C.ch[i].mNotch; log << "\n"; } }
  w.close(); double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); printf("Mixed %.1f s in %.1f s\n", k * .01, el); return 0;
}

// Turns Live on at the scheduled times. Each time fires once, so someone can still switch back by hand. If ChurchMix was closed
// or the Mac was asleep at the time, it catches up for four hours. It never turns Live off, and never starts or stops the audio.
static void liveClock() { while (!quitting) { nextLive = schedTime(1); long long t = schedTime(-1); if (t > fired && nowSecs() - t < 4 * 3600) { fired = t; if (!liveMode) { liveMode = true; lockSolos(); firedShow = t; } saveConfig(""); } usleep(500000); } }
int main(int argc, char** argv) {
  signal(SIGPIPE, SIG_IGN); for (int i = 0; i < MAXCH; i++) gainNow[i] = gainSaved[i] = NAN; for (int i = 0; i < MAXCH; i++) chName[i] = "Ch " + std::to_string(i + 1);
  if (argc == 4 && string(argv[1]) == "--render") return render(argv[2], argv[3]);
  home = getenv("HOME") ? getenv("HOME") : ".";
#ifdef __APPLE__
  string dir = home + "/Library/Application Support/ChurchMix"; if (system(("caffeinate -ims -w " + std::to_string(getpid()) + " &").c_str())) {}
#else
  string dir = home + "/.churchmix";
#endif
  int s = socket(AF_INET, SOCK_STREAM, 0), one = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one); sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(PORT); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (bind(s, (sockaddr*)&a, sizeof a) || listen(s, 32)) { openPage(); return 0; }  // already open: just show it
  mkdir(dir.c_str(), 0755); cfgPath = dir + "/settings.txt"; LG.file = dir + "/logic faders 2.txt"; /* the first time this version opens, lay it out like the photos */ { bool had = access(cfgPath.c_str(), F_OK) == 0; loadConfig(cfgPath); if (!newLayout) { if (had) spit(besideCfg("settings before 0.11.txt"), slurp(cfgPath)); loadBoard(); newLayout = true; } } mixInit(); ma_context_config cc = ma_context_config_init(); cc.threadPriority = ma_thread_priority_realtime;
  ma_backend nul = ma_backend_null; bool pretend = getenv("CHURCHMIX_FAKE"); if (pretend && *getenv("CHURCHMIX_FAKE") == '/') { std::ifstream f(getenv("CHURCHMIX_FAKE"), std::ios::binary); f.seekg(0, std::ios::end); fake.resize(f.tellg() / 4); f.seekg(0); f.read((char*)fake.data(), fake.size() * 4); fakeCh = 32; }
  if (ma_context_init(pretend ? &nul : nullptr, pretend ? 1 : 0, &cc, &ctx) != MA_SUCCESS) { fprintf(stderr, "no audio system\n"); return 1; }
  if (pretend && getenv("CHURCHMIX_CLOCK")) clockShift = atoll(getenv("CHURCHMIX_CLOCK")) - (long long)time(nullptr);
  if (!fired) fired = nowSecs(); std::thread wd(watchdog), gw(gainWatch), lc(liveClock), lg([] { LG.run(); }); openPage();
  while (!quitting) { fd_set f; FD_ZERO(&f); FD_SET(s, &f); timeval tv{0, 200000}; if (select(s + 1, &f, 0, 0, &tv) > 0) { int fd = accept(s, 0, 0); if (fd >= 0) std::thread(client, fd).detach(); } }
  LG.bye = true; for (int i = 0; i < 40 && LG.linked; i++) usleep(100000); LG.stop = true; lg.join();  // Logic's faders go back to where they were
  usleep(200000); wd.join(); gw.join(); lc.join(); stopRec(); if (clipThread.joinable()) clipThread.join(); saveConfig(""); { std::lock_guard<std::mutex> l(audioMx); closeAudio(); } ma_context_uninit(&ctx); fflush(0); _exit(0);
}
