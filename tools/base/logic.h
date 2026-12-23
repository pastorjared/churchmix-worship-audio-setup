// Run Logic: ChurchMix listens and moves the faders inside Logic Pro. Logic makes the sound, ChurchMix sends silence to the stream.
// To Logic, ChurchMix looks like a Mackie Control, a desk with eight motor faders. Logic tells it the channel names and fader positions.
// This file only ever sends: fader moves, fader touch, mute and bank left/right. Never view, record, play, save or automation buttons.
// Rules: start from where Logic's faders are, stay there, make small moves around that place, and put them back when switched off.
#pragma once
#include <array>
#include <deque>
#ifdef __APPLE__
#include <CoreMIDI/CoreMIDI.h>
#include <sys/sysctl.h>
#else
#include <sys/un.h>
#endif

typedef std::vector<unsigned char> Bytes;

// ---- the wire: two MIDI ports named ChurchMix on the Mac. On Linux, a socket to a pretend Logic, for the tests.
struct Wire {
  std::mutex m; std::deque<Bytes> q; Bytes part; bool ok = false;
  void got(const unsigned char* p, size_t n) {  // splits a stream into messages. A long one can arrive in pieces
    std::lock_guard<std::mutex> l(m);
    for (size_t i = 0; i < n; i++) { unsigned char b = p[i]; if (b >= 0xf8) continue;
      if (b == 0xf0) { part = {b}; continue; }
      if (!part.empty() && part[0] == 0xf0) { if (b == 0xf7) { part.push_back(b); q.push_back(part); part.clear(); continue; } if (b < 0x80) { if (part.size() < 512) part.push_back(b); continue; } part.clear(); }
      if (b >= 0x80) { part = {b}; continue; }
      if (part.empty()) continue; part.push_back(b); int t = part[0] & 0xf0; size_t need = t == 0xc0 || t == 0xd0 ? 2 : 3; if (t == 0xf0) { part.clear(); continue; }
      if (part.size() == need) { q.push_back(part); part.resize(1); } }  // the status byte stays, for running status
    while (q.size() > 20000) q.pop_front(); }
  bool next(Bytes& b) { std::lock_guard<std::mutex> l(m); if (q.empty()) return false; b = q.front(); q.pop_front(); return true; }
#ifdef __APPLE__
  MIDIClientRef cl = 0; MIDIEndpointRef src = 0, dst = 0;
  static void in(const MIDIPacketList* pl, void* me, void*) { const MIDIPacket* p = &pl->packet[0]; for (unsigned i = 0; i < pl->numPackets; i++) { ((Wire*)me)->got(p->data, p->length); p = MIDIPacketNext(p); } }
  bool open() { if (ok) return true; if (MIDIClientCreate(CFSTR("ChurchMix"), nullptr, nullptr, &cl)) return false;
    if (MIDISourceCreate(cl, CFSTR("ChurchMix"), &src) || MIDIDestinationCreate(cl, CFSTR("ChurchMix"), in, this, &dst)) return false;
    MIDIObjectSetIntegerProperty(src, kMIDIPropertyUniqueID, 0x43684d31); MIDIObjectSetIntegerProperty(dst, kMIDIPropertyUniqueID, 0x43684d32);  // always the same, so Logic finds it again next week
    return ok = true; }
  void send(const Bytes& b) { if (!ok) return; alignas(8) unsigned char buf[1024]; MIDIPacketList* l = (MIDIPacketList*)buf; MIDIPacket* p = MIDIPacketListInit(l); p = MIDIPacketListAdd(l, sizeof buf, p, 0, b.size(), b.data()); if (p) MIDIReceived(src, l); }
  static bool logicOpen() { int mib[3] = {CTL_KERN, KERN_PROC, KERN_PROC_ALL}; size_t n = 0; if (sysctl(mib, 3, nullptr, &n, nullptr, 0)) return false; std::vector<char> b(n + n / 4 + 4096); n = b.size(); if (sysctl(mib, 3, b.data(), &n, nullptr, 0)) return true;
    auto* k = (kinfo_proc*)b.data(); for (size_t i = 0; i < n / sizeof *k; i++) if (!strncmp(k[i].kp_proc.p_comm, "Logic Pro", 9)) return true; return false; }
#else
  int fd = -1; std::thread rd; sockaddr_un to{};
  bool open() { if (ok) return true; const char* p = getenv("CHURCHMIX_MIDI"); if (!p) return false; fd = socket(AF_UNIX, SOCK_DGRAM, 0); sockaddr_un a{}; a.sun_family = AF_UNIX; snprintf(a.sun_path, sizeof a.sun_path, "%s.cm", p); unlink(a.sun_path); if (bind(fd, (sockaddr*)&a, sizeof a)) return false;
    to.sun_family = AF_UNIX; snprintf(to.sun_path, sizeof to.sun_path, "%s.logic", p); rd = std::thread([this] { unsigned char b[2048]; for (;;) { ssize_t n = recv(fd, b, sizeof b, 0); if (n <= 0) break; got(b, n); } }); rd.detach(); return ok = true; }
  void send(const Bytes& b) { if (ok) sendto(fd, b.data(), b.size(), MSG_DONTWAIT, (sockaddr*)&to, sizeof to); }
  static bool logicOpen() { const char* p = getenv("CHURCHMIX_MIDI"); if (!p) return false; return access((string(p) + ".open").c_str(), F_OK) == 0; }
#endif
};

// ---- a place in the mix: channels are 0 to 31, shared channels 100 and up
static const int LG_BUS = 100, LG_N = MAXCH + B_COUNT + 1, LG_OUT = B_COUNT;  // the last one is Stereo Out
static int lgIdx(int id) { return id >= LG_BUS ? MAXCH + id - LG_BUS : id; }
static int lgId(int ix) { return ix >= MAXCH ? LG_BUS + ix - MAXCH : ix; }
static float lgDb(int p) { float v = p * 127.f / 16383; return v < .5f ? -60 : clampf(40 * log10f(v / 90), -60, 6); }
static int lgPos(float db) { return db <= -59.9f ? 0 : (int)std::lround(std::min(1.f, 90 * powf(10, db / 40) / 127) * 16383); }

// How well a short name on the desk ("ChrMcL") fits a full one ("Choir Mic L"). 0 = no.
static int lgFit(const string& sh, const string& full) {
  auto norm = [](const string& s) { string o; for (char c : s) if (c == 1 || isalnum((unsigned char)c)) o += c == 1 ? c : tolower(c); return o; };
  auto dig = [](const string& s) { string o; for (char c : s) if (isdigit((unsigned char)c)) o += c; return o; };
  string a = norm(sh), f = norm(full); if (a.empty() || f.empty()) return 0; bool lost = a.size() >= 6 && dig(a).empty() && !dig(f).empty();  // the number did not fit on the little screen
  if (!lost && dig(a) != dig(f)) return 0; if (a == f) return 100;
  if (a.size() < 3 || a.size() > f.size() || (a[0] != f[0] && a[0] != 1)) return 0;
  size_t j = 0; for (char c : f) if (j < a.size() && (a[j] == c || a[j] == 1)) j++; if (j < a.size()) return 0;
  if (a.size() < 5 && f.size() > a.size() + 4) return 0;
  return 50 + (int)(20 * a.size() / f.size()) + (a.back() == f.back() ? 12 : 0) + (f.compare(0, a.size(), a) == 0 ? 8 : 0) - (lost ? 25 : 0); }

struct LogicDesk {
  struct Slot { string name, key; int pos = 0; bool mute = false, seen = false; int who = -1, fit = 0; bool sure = false; };
  struct Item { int slot = -1; float base = -60, off = 0, want = 0, ref = NAN, held = NAN; bool yours = false; float heard = 0; double muteAt = 0; int muteTo = -1; };
  // set from outside, all under mx2
  std::mutex mx2; std::vector<Slot> slots; Item it[LG_N]; std::map<string, int> map; std::map<int, float> refs; struct Was { float base, now; }; std::map<string, Was> was;
  std::atomic<bool> on{false}, linked{false}, open{false}, everLinked{false}, silent{false}; std::atomic<int> rescan{0}; string msg; string file;
  // the desk as Logic sees it. Logic only sends what changes, so this is a copy of the whole thing
  Wire w; char lcd[56]; int pos[8] = {}; bool mute[8] = {}, posSeen[8] = {}; double lastIn = 0, t0 = 0; bool heard = false, lcdNew = false;
  int cur = -1;  // the slot under the first of the eight faders
  bool touch[8] = {}; double touchT[8] = {}, stay = 0, nextTry = 0, bankT = 0, calm = 0; float duckNow = 0, voxNow = 0; std::atomic<bool> stop{false}, bye{false};
  static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
  void note(int n, int v) { w.send({0x90, (unsigned char)n, (unsigned char)v}); }
  void press(int n) { if (n != 0x2e && n != 0x2f && (n < 0x10 || n > 0x17)) return; note(n, 127); note(n, 0); }  // bank and mute, nothing else
  string cell(int i) const { string s(lcd + i * 7, 7); while (!s.empty() && s.back() == ' ') s.pop_back(); size_t k = s.find_first_not_of(' '); return k == string::npos ? "" : s.substr(k); }
  static bool same(const string& a, const string& b) { if (a.size() != b.size()) return false; for (size_t i = 0; i < a.size(); i++) if (a[i] != b[i] && a[i] != 1 && b[i] != 1 && a[i] != '?' && b[i] != '?') return false; return true; }
  std::array<string, 8> cells() const { std::array<string, 8> a; for (int i = 0; i < 8; i++) a[i] = cell(i); return a; }
  static bool sameBank(const std::array<string, 8>& a, const std::array<string, 8>& b) { for (int i = 0; i < 8; i++) if (!same(a[i], b[i])) return false; return true; }

  void hello() { w.send({0xf0, 0, 0, 0x66, 0x14, 1, 'C', 'h', 'u', 'r', 'c', 'h', 'M', 1, 2, 3, 4, 0xf7}); }
  void pump() { Bytes b; while (w.next(b)) { lastIn = now(); heard = true; int t = b[0] & 0xf0, ch = b[0] & 15;
      if (b[0] == 0xf0) { if (b.size() < 7 || b[3] != 0x66) continue; int c = b[5];
        if (c == 0) hello(); else if (c == 2 && b.size() >= 13) { Bytes r = {0xf0, 0, 0, 0x66, 0x14, 3}; r.insert(r.end(), b.begin() + 6, b.begin() + 13); r.push_back(0xf7); w.send(r); }
        else if (c == 0x13) w.send({0xf0, 0, 0, 0x66, 0x14, 0x14, 'V', '3', '.', '0', '0', 0xf7});
        else if (c == 0x12) for (size_t i = 7; i + 1 < b.size(); i++) { size_t k = b[6] + i - 7; if (k < 56) { lcd[k] = b[i] < 32 ? ' ' : b[i]; lcdNew = true; } } }
      else if (t == 0xe0 && ch < 8 && b.size() == 3) { pos[ch] = b[1] | b[2] << 7; posSeen[ch] = true; }
      else if ((t == 0x90 || t == 0x80) && b.size() == 3) { int v = t == 0x80 ? 0 : b[2]; if (b[1] >= 0x10 && b[1] < 0x18) mute[b[1] - 0x10] = v == 127; } } }
  bool settle(double lo, double hi) { double s = now(); for (;;) { usleep(4000); pump(); double n = now(); if (stop) return false; if (n - s > hi || (n - s > lo && n - lastIn > .035)) return true; } }
  void letGo() { for (int i = 0; i < 8; i++) if (touch[i]) { note(0x68 + i, 0); touch[i] = false; } }
  void bank(int dir) { letGo(); press(dir < 0 ? 0x2e : 0x2f); bankT = now(); settle(.045, .4); }

  // reads every bank from left to right
  bool scanView() {
    for (int k = 0; k < 40; k++) { auto a = cells(); bank(-1); if (stop) return false; if (sameBank(a, cells()) && k) break; }
    std::vector<Slot> sl; std::map<string, int> cnt; std::array<string, 8> prev; int at = 0;
    for (int k = 0; k < 40; k++) { auto a = cells(); int from = 0;  // the last bank can show some of the bank before it again
      if (k) { if (sameBank(a, prev)) break; for (int s = 1; s < 8 && !from; s++) { bool eq = true; for (int i = 0; i + s < 8; i++) eq = eq && !a[i].empty() && same(a[i], prev[i + s]); if (eq) from = 8 - s; } }
      at = (int)sl.size() - from; for (int i = from; i < 8; i++) { Slot s; s.name = a[i]; for (auto& c : s.name) if (c == 1) c = '?'; s.key = s.name + "#" + std::to_string(++cnt[s.name]); s.pos = pos[i]; s.mute = mute[i]; s.seen = posSeen[i]; sl.push_back(s); }
      prev = a; bank(1); if (stop) return false; }
    while (!sl.empty() && sl.back().name.empty()) sl.pop_back(); { std::lock_guard<std::mutex> l(mx2); slots = sl; } cur = at; return !sl.empty(); }
  // Finds which slots are under the eight faders, by their names. -1 = the desk shows something else
  int where(int hint) const { auto a = cells(); int n = (int)slots.size(), best = -1; for (int o = 0; o < n; o++) { bool eq = true; for (int i = 0; i < 8 && eq; i++) eq = o + i < n ? same(a[i], slots[o + i].name) : a[i].empty(); if (eq && (best < 0 || abs(o - hint) < abs(best - hint))) best = o; } return best; }
  int slotAt(int k) const { int s = cur + k; return cur < 0 || s >= (int)slots.size() || slots[s].name.empty() ? -1 : s; }
  int guess() {  // whose strip is this? What a person picked wins, then the best fitting name. Equal names go left to right
    std::vector<string> names; std::vector<int> order; { std::istringstream f(LAYOUT); string k; std::map<int, int> rank; int n = 0; auto bus = [](const string& s) { for (int b = 0; b < B_COUNT; b++) if (s == BUSES[b].key) return b; return -1; };
      while (f >> k) { int id = isdigit((unsigned char)k[0]) ? atoi(k.c_str()) : -1; if (id < 0) { int b = bus(k); if (b < 0) continue; id = LG_BUS + b; } order.push_back(id); rank[id] = n++; } order.push_back(LG_BUS + LG_OUT); }
    std::lock_guard<std::mutex> g(mx); std::lock_guard<std::mutex> l(mx2); for (int id : order) names.push_back(id == LG_BUS + LG_OUT ? "Stereo Out" : id >= LG_BUS ? BUSES[id - LG_BUS].name : chName[id]);
    for (auto& i : it) i.slot = -1; std::vector<char> used(order.size()); int hit = 0; auto take = [&](int s, int o, int fit, bool sure) { slots[s].who = order[o]; slots[s].fit = fit; slots[s].sure = sure; it[lgIdx(order[o])].slot = s; used[o] = 1; hit++; };
    for (size_t s = 0; s < slots.size(); s++) { auto m = map.find(slots[s].key); if (m == map.end()) continue; slots[s].sure = true; if (m->second < 0) continue; for (size_t o = 0; o < order.size(); o++) if (order[o] == m->second && !used[o]) take((int)s, (int)o, 100, true); }
    for (;;) { int best = 0, bs = -1, bo = -1; for (size_t s = 0; s < slots.size(); s++) if (slots[s].who < 0 && !slots[s].sure && !slots[s].name.empty()) for (size_t o = 0; o < order.size(); o++) if (!used[o]) { int f = lgFit(slots[s].name, names[o]); if (f > best) { best = f; bs = (int)s; bo = (int)o; } } if (!best) break; take(bs, bo, best, false); }
    return hit; }
  // What Logic showed, to look at later if something is off. Names and fader places only
  void diary() { std::ofstream f(file.substr(0, file.rfind('/') + 1) + "logic seen.txt"); std::lock_guard<std::mutex> l(mx2); f << "ChurchMix saw " << slots.size() << " channels in Logic. Name on the desk, fader, mute, what ChurchMix took it for\n"; for (auto& z : slots) f << z.name << "\t" << (z.seen ? lgDb(z.pos) : NAN) << "\t" << z.mute << "\t" << z.who << (z.sure ? " checked" : "") << "\n"; }
  bool scan() {
    // Never press Global View here. In the real Logic that button switches the church's mixer from Tracks to All and brings out every hidden channel
    rescan = 0; std::map<string, int> old; { std::lock_guard<std::mutex> l(mx2); for (auto& z : slots) if (z.seen) old[z.key] = z.pos; } if (!scanView()) return false; guess(); diary();
    std::lock_guard<std::mutex> l(mx2); for (auto& i : it) { if (i.slot < 0) continue; auto& s = slots[i.slot]; float f = lgDb(s.pos); auto r = was.find(s.key); i.off = i.want = 0; i.base = f; { auto o = old.find(s.key); if (o != old.end() && abs(o->second - s.pos) > 24 && s.who < LG_BUS) i.yours = true; }  // moved by a person since the last time
      if (r != was.end() && fabsf(r->second.now - f) < 2.5f && fabsf(r->second.base - f) > .05f) { i.base = r->second.base; i.off = f - i.base; } }  // Logic is still where ChurchMix left it, for example after a crash while someone spoke
    return true; }

  void saveWas() { std::ostringstream o; { std::lock_guard<std::mutex> l(mx2); for (auto& i : it) if (i.slot >= 0 && fabsf(i.off) > .05f) o << i.base << " " << i.base + i.off << " " << slots[i.slot].key << "\n"; } static string last; if (o.str() == last) return; last = o.str(); std::ofstream(file + ".new") << last; rename((file + ".new").c_str(), file.c_str()); }
  void loadWas() { was.clear(); std::ifstream f(file); float a, b; string k; while (f >> a >> b && std::getline(f, k)) if (k.size() > 1) was[k.substr(1)] = {a, b}; }

  // ---- how the mix should move. dt = time since last call
  void think(float dt, bool home) {
    std::lock_guard<std::mutex> l(mx2); bool speak = C.scene == S_PREACH || C.scene == S_ALTAR, live = running && !practice, act = C.autoOn && !home;  // stopped or practising: shared faders go home, channels stay
    if (home) { duckNow = voxNow = 0; } else if (act) {  // steps with a gap between them, so a fader does not tremble
      float d = speak && live ? clampf(C.mDuck, -14, 0) : 0, v = live ? clampf(C.mSing, -14, 0) : 0; if (fabsf(d - duckNow) > 2 || (d > -.3f && duckNow < 0)) duckNow = d; if (fabsf(v - voxNow) > 2 || (v > -.3f && voxNow < 0)) voxNow = v; }
    
    for (int x = 0; x < LG_N; x++) { auto& i = it[x]; if (i.slot < 0) continue; if (home) { i.want = 0; if (fabsf(i.off) > .02f) i.off = slew(i.off, 0, 30 * dt, 30 * dt); continue; }
      if (!act) continue; if (!slots[i.slot].sure) { i.want = 0; continue; } float want = 0;
      if (x == MAXCH + B_BAND) want = duckNow; else if (x == MAXCH + B_VOCALS) want = voxNow;
      else if (x < MAXCH) { auto& c = C.ch[x]; int r = c.role; bool sing = isSinger(r), sp = isSpeech(r);
        if (r == R_OFF || i.yours || c.manual) { i.want = 0; if (i.yours) continue; }
        else { float m = c.mPlace; bool ok = live && m > -100 && c.mSet;  // where ChurchMix would put this channel, measured from the mic. Only the change since the good mix counts
          if (ok && c.mActive) i.heard += dt; if (std::isnan(i.ref) && ok) { auto q = refs.find(x); if (q != refs.end()) i.ref = q->second; else if (i.heard > 15) i.ref = m; }
          if (!std::isnan(i.ref) && ok && c.mActive && (sp || !speak)) { float e = m - i.ref, dead = sing || sp ? 1.5f : 3, lo = sing || sp ? -5 : -6, hi = sing || sp ? 5 : 3; float held = i.want; e = clampf(e, lo, hi); if (fabsf(e) < dead * .6f) e = 0; else if (fabsf(e) < dead) e = held; if (fabsf(e - held) > dead * .6f || e == 0) i.want = e; }
          want = i.want; }
        if (!i.yours) { if (r == R_VIDEO) want += live && fabsf(C.mVid) > 1 ? clampf(C.mVid, -22, 0) : 0; } }
      else continue;
      if (want > -.3f) i.held = NAN; else if (x >= MAXCH && !std::isnan(i.held)) want = i.held;
      bool fast = x >= MAXCH || C.ch[std::min(x, MAXCH - 1)].role == R_VIDEO || want < i.off - 6; want = clampf(want, -60 - i.base, std::max(0.f, 6 - i.base)); if (i.base < -45) want = std::min(want, 0.f);  // a fader that is all the way down stays down
      i.off = slew(i.off, want, (fast ? 2.f : .7f) * dt, (fast ? 7.f : .7f) * dt); } }

  // A person moves a shared fader. While it is down for a speaker that is only for now, and it goes home afterwards. Otherwise it is the new home
  static void place(Item& i, float x) { x = clampf(x, -60, 6); if (i.off < -.5f && x <= i.base) i.held = i.off = x - i.base; else { i.base = x; i.off = i.want = 0; i.held = NAN; } }

  // what one bank says now: a fader that is not where we left it was moved by a person
  void readBank() {
    std::lock_guard<std::mutex> l(mx2); double n = now(); for (int k = 0; k < 8; k++) { int s = slotAt(k); if (s < 0 || touch[k] || !posSeen[k] || n - touchT[k] < .4) continue; auto& z = slots[s]; z.mute = mute[k]; if (!z.seen) { z.seen = true; z.pos = pos[k]; if (z.who >= 0) { auto& i = it[lgIdx(z.who)]; i.base = lgDb(z.pos); i.off = i.want = 0; } continue; } if (pos[k] == z.pos) continue; bool far = abs(pos[k] - z.pos) > 24; z.pos = pos[k]; if (!far) continue;
      if (z.who < 0) continue; auto& i = it[lgIdx(z.who)]; float f = lgDb(pos[k]); if (z.who >= LG_BUS) place(i, f); else { i.base = f; i.off = i.want = 0; i.yours = true; } } }
  int target(const Item& i) const { return lgPos(clampf(i.base + i.off, -60, 6)); }
  bool writeBank() {  // true = something is still moving here
    bool busy = false; double n = now(); struct Ev { int k, p; }; std::vector<Ev> ev; std::vector<int> mu;
    { std::lock_guard<std::mutex> l(mx2); for (int k = 0; k < 8; k++) { int s = slotAt(k); if (s < 0 || slots[s].who < 0) continue; auto& i = it[lgIdx(slots[s].who)]; int p = target(i); if (slots[s].seen && abs(p - slots[s].pos) >= (touch[k] ? 6 : 24)) { float was = lgDb(slots[s].pos), to = lgDb(p); if (was > -40 && fabsf(to - was) > .5f) p = lgPos(was + (to > was ? .5f : -.5f)); ev.push_back({k, p}); slots[s].pos = p; busy = true; }  // glides, never jumps
        if (i.muteTo >= 0) { if (mute[k] == (i.muteTo > 0)) { i.muteTo = -1; slots[s].mute = mute[k]; } else if (n - i.muteAt > .5) { i.muteAt = n; mu.push_back(k); busy = true; } else busy = true; } } }
    for (auto& e : ev) { if (!touch[e.k]) { note(0x68 + e.k, 127); touch[e.k] = true; } touchT[e.k] = n; pos[e.k] = e.p; w.send({(unsigned char)(0xe0 + e.k), (unsigned char)(e.p & 127), (unsigned char)(e.p >> 7)}); }
    for (int k : mu) press(0x10 + k);
    for (int k = 0; k < 8; k++) if (touch[k]) { if (n - touchT[k] > .3) { note(0x68 + k, 0); touch[k] = false; touchT[k] = n; } else busy = true; }
    return busy; }
  int neediest() { std::lock_guard<std::mutex> l(mx2); int best = -1; float most = 0; for (int s = 0; s < (int)slots.size(); s++) { if (slots[s].who < 0) continue; auto& i = it[lgIdx(slots[s].who)]; float d = fabsf(clampf(i.base + i.off, -60, 6) - lgDb(slots[s].pos)); if (!slots[s].seen || abs(target(i) - slots[s].pos) < 24) d = 0; if (i.muteTo >= 0) d += 20; if (d > most) { most = d; best = s; } } return best; }
  bool shows(int s) const { return cur >= 0 && s >= cur && s < cur + 8; }
  bool goTo(int s) { for (int tries = 0; !shows(s) && !stop; tries++) { if (tries > 40) return false; int was = cur, dir = s < cur ? -1 : 1; bank(dir); double t = now(); for (;;) { int w = where(was + 8 * dir); if (w >= 0 && w != was) { cur = w; break; } if (now() - t > 1.2 || stop) { cur = -1; return false; } usleep(5000); pump(); } } return !stop; }
  void say(const string& s) { std::lock_guard<std::mutex> l(mx2); msg = s; }
  void lose(const string& s) { letGo(); linked = false; cur = -1; say(s); }
  void run() {
    memset(lcd, 1, sizeof lcd); loadWas(); double last = now(), chk = 0, sv = 0; bool wasOpen = Wire::logicOpen(), trust = everLinked && wasOpen;  // trust: Logic is making the sound. A Logic that is still opening is not, so ChurchMix plays until it answers
    while (!stop) { usleep(15000); double n = now(); float dt = std::min(.2, n - last); last = n;
      if (n > chk) { chk = n + 1; open = Wire::logicOpen(); if (wasOpen && !open) { lose(""); trust = false; memset(lcd, 1, sizeof lcd); heard = false; } wasOpen = open; }
      trust = trust || linked; silent = on && open && trust; C.silent = silent && !practice;
      bool home = bye || !on; if (!on && !linked) { if (w.ok) pump(); continue; }
      if (on && !w.ok && !w.open()) { say("The Mac would not make the connection for Logic."); usleep(500000); continue; }
      pump();
      if (!open) { say("Logic is not open, so ChurchMix is mixing by itself. Open your Logic project."); continue; }
      if (!linked) { if (bye || n < nextTry) continue; nextTry = n + 3; for (int k = 0; k < 8; k++) posSeen[k] = false; hello(); for (int k = 0; k < 8; k++) note(0x68 + k, 0); press(0x2f); settle(.1, .5); press(0x2e); settle(.1, .5);
        if (!lcdNew) { say("Logic is open but is not talking to ChurchMix yet. Do the one-time setup: Setup, then Run Logic."); continue; }
        say("Reading the channels in Logic..."); if (!scan()) { say("Logic is connected but showed no channels. Open your project in Logic."); continue; }
        linked = true; everLinked = true; { std::lock_guard<std::mutex> l(mx2); int un = 0; for (auto& z : slots) un += !z.name.empty() && !z.seen; msg = un ? "Logic has not told ChurchMix where every fader is. Quit Logic and open it again, with ChurchMix already open." : it[MAXCH + B_BAND].slot < 0 || it[MAXCH + B_VOCALS].slot < 0 ? "Connected, but the Band or Vocals fader of Logic was not found. Press Run Logic and pick it in the list." : ""; } continue; }
      if (rescan) { letGo(); saveWas(); loadWas(); if (!scan()) { lose("Reading the channels in Logic again..."); continue; } }
      think(dt, home); if (where(cur) != cur) { if (!calm) calm = n; if (n - calm > 1.5) { calm = 0; rescan = 1; } continue; } calm = 0;  // the desk shows something else for a moment: move nothing until the names are right again
      readBank(); bool busy = writeBank(); if (n > sv) { sv = n + .2; saveWas(); }
      if (home && !busy) { bool done = true; { std::lock_guard<std::mutex> l(mx2); for (auto& i : it) done = done && fabsf(i.off) < .05f; } if (done && neediest() < 0) { saveWas(); lose(""); if (bye) return; continue; } }
      if (busy && n - stay < .5) continue; int b = neediest(); if (b >= 0 && !shows(b)) { stay = now(); if (!goTo(b)) rescan = 1; continue; } }
    letGo(); }

  // ---- buttons. true = this one was for Logic
  bool take(const string& k, int i, float x) {
    if (!on || !linked) return false; int id = -1; bool bus = k.compare(0, 2, "b_") == 0; if (bus && i >= 0 && i < B_COUNT) id = LG_BUS + i; else if (!bus && i >= 0 && i < MAXCH) id = i;
    if (k == "outmute" || k == "master") id = LG_BUS + LG_OUT; if (id < 0) return false; std::lock_guard<std::mutex> l(mx2); auto& t = it[lgIdx(id)];
    if (k == "fader" || k == "b_fader" || k == "master") { if (t.slot < 0) return true; if (k == "fader") { t.base = clampf(x, -60, 6); t.off = t.want = 0; t.yours = true; } else place(t, x); return true; }
    if (k == "b_home") return true;
    if (k == "auto" || k == "release") { t.yours = false; t.ref = NAN; t.heard = 0; refs.erase(id); return true; }  // the place where it was left is the new starting place
    if (k == "mute" || k == "b_mute" || k == "outmute") { if (t.slot >= 0) { t.muteTo = x > 0; t.muteAt = 0; } return true; }
    if (k == "solo") return !C.soloPhones;
    return false; }
  void keep() { std::lock_guard<std::mutex> l(mx2); refs.clear(); for (int x = 0; x < LG_N; x++) { auto& i = it[x]; if (i.slot < 0) continue; if (x < MAXCH) { i.base = clampf(i.base + i.off, -60, 6); i.off = i.want = 0; i.yours = false; i.heard = 0; i.ref = NAN; float m = C.ch[x].mPlace; if (m > -100 && C.ch[x].mSet) { i.ref = m; refs[x] = m; } } } }
  void sureAll() { std::lock_guard<std::mutex> l(mx2); for (auto& s : slots) { map[s.key] = s.who; s.sure = true; } }
  void pick(int s, int who) { { std::lock_guard<std::mutex> l(mx2); if (s < 0 || s >= (int)slots.size()) return; for (auto& z : slots) if (who >= 0 && z.who == who) map[z.key] = -1; map[slots[s].key] = who; } saveWas(); rescan = 1; }
  string text() { std::ostringstream o; std::lock_guard<std::mutex> l(mx2); o << "lgon 0 " << (on ? 1 : 0) << "\nlgever 0 " << (everLinked ? 1 : 0) << "\n"; for (auto& m : map) o << "lgmap2 " << m.second << " " << m.first << "\n"; for (auto& r : refs) o << "lgref2 " << r.first << " " << r.second << "\n"; return o.str(); }
  string json() {
    std::ostringstream o; o << "\"on\":" << (on ? 1 : 0) << ",\"link\":" << (linked ? 1 : 0) << ",\"open\":" << (open ? 1 : 0) << ",\"quiet\":" << (silent ? 1 : 0); std::lock_guard<std::mutex> l(mx2); int unsure = 0; for (auto& s : slots) unsure += !s.sure && !s.name.empty(); o << ",\"sent\":" << C.sent << ",\"msg\":" << js(msg) << ",\"unsure\":" << (linked ? unsure : 0) << ",\"kept\":" << refs.size() << ",\"slots\":[";
    for (size_t s = 0; s < slots.size(); s++) o << (s ? "," : "") << "[" << js(slots[s].name) << "," << slots[s].who << "," << (int)slots[s].sure << "]"; o << "],\"it\":{"; bool c = false;
    for (int x = 0; x < LG_N; x++) { auto& i = it[x]; if (i.slot < 0) continue; o << (c ? "," : "") << "\"" << lgId(x) << "\":[" << std::round(10 * lgDb(slots[i.slot].pos)) / 10 << "," << std::round(10 * i.off) / 10 << "," << (int)i.yours << "," << (int)(i.muteTo >= 0 ? i.muteTo > 0 : slots[i.slot].mute) << "]"; c = true; } o << "}"; return o.str(); }
};
static LogicDesk LG;
