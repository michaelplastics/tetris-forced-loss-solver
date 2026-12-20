// toc2check.cpp: our own independent checker for tetris-killer's TOC2 certificates.
// Shares no code with their checker. It reuses only the file layout (header, board list,
// situation list, opening list), which we read from their documentation as data.
// Our own pieces come from hand-drawn 4x4 rotation pictures (same as cert/check.cpp).
// Our own physics: a 24-row grid; the visible well is rows 0..19; the piece enters above
// and falls cell by cell. All four cells must end inside rows 0..19.
//
// It checks three things:
//   A. Closure. Take any situation (board, hold o, bag remainder R) and any piece r the bag
//      can deal next. Then one of these must land on a listed situation:
//      - hard drop r, keeping o;
//      - swap and hard drop o, keeping r.
//      Any number of cleared lines is accepted; it only has to land back in the set.
//   B. Opening. Each listed opening move must be physically legal: a hard drop, or a
//      reach-mode slide (rotate, then left, right and down steps). Every deal after it must
//      lead to a listed opening position, or to a position that has a move into the region.
//   C. Start. For every ordered pair of first two pieces (a, then b), the position must be
//      covered. "Strict" requires the real 0-preview line: hold a when it spawns, then place
//      b while keeping a, because the hold is locked right after use. "Lenient" accepts
//      either piece, as their checker does.
#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <queue>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>  // standard headers (bits/stdc++.h is GCC-only; Apple clang lacks it)
using namespace std;
typedef unsigned long long u64;
const int W = 10, VIS = 20, ROWS = 24;
const char* ROT[7][4] = {
 {"....####........", "..#...#...#...#.", "........####....", ".#...#...#...#.."},
 {".##..##.........", ".##..##.........", ".##..##.........", ".##..##........."},
 {".#..###.........", ".#...##..#......", "....###..#......", ".#..##...#......"},
 {".##.##..........", ".#...##...#.....", ".....##.##......", "#...##...#......"},
 {"##...##.........", "..#..##..#......", "....##...##.....", ".#..##..#......."},
 {"#...###.........", ".##..#...#......", "....###...#.....", ".#...#..##......"},
 {"..#.###.........", ".#...#...##.....", "....###.#.......", "##...#...#......"}};
typedef array<uint16_t, ROWS> G;
bool fits(const G& g, int p, int r, int x, int y) {
  for (int i = 0; i < 16; i++) if (ROT[p][r][i] == '#') { int cx = x + i % 4, cy = y - i / 4;
    if (cx < 0 || cx >= W || cy < 0 || cy >= ROWS) return false; if (g[cy] >> cx & 1) return false; }
  return true; }
G lockClear(const G& g, int p, int r, int x, int y, bool& inside) {
  G n = g; inside = true;
  for (int i = 0; i < 16; i++) if (ROT[p][r][i] == '#') { int cx = x + i % 4, cy = y - i / 4; if (cy >= VIS) inside = false; n[cy] |= 1 << cx; }
  G c{}; int k = 0; for (int y2 = 0; y2 < ROWS; y2++) if (n[y2] != 1023) c[k++] = n[y2]; return c; }
const int SPAWN_Y = 23; // top row of the 4x4 box at row 23: cells in rows 20..23, above the visible well
void hardDrops(const G& g, int p, vector<G>& out) {
  out.clear();
  for (int r = 0; r < 4; r++) for (int x = -3; x < W; x++) { if (!fits(g, p, r, x, SPAWN_Y)) continue;
    int y = SPAWN_Y; while (fits(g, p, r, x, y - 1)) y--;
    bool in; G n = lockClear(g, p, r, x, y, in); if (in) out.push_back(n); }
  sort(out.begin(), out.end()); out.erase(unique(out.begin(), out.end()), out.end()); }
bool reachTo(const G& g, int p, const G& target) { // rotate at spawn height, then left/right/down
  for (int r = 0; r < 4; r++) { set<pair<int,int>> seen; vector<pair<int,int>> st;
    for (int x = -3; x < W; x++) if (fits(g, p, r, x, SPAWN_Y)) { seen.insert({x, SPAWN_Y}); st.push_back({x, SPAWN_Y}); }
    while (!st.empty()) { auto [x, y] = st.back(); st.pop_back();
      pair<int,int> nb[3] = {{x - 1, y}, {x + 1, y}, {x, y - 1}};
      for (auto& q : nb) if (!seen.count(q) && fits(g, p, r, q.first, q.second)) { seen.insert(q); st.push_back(q); }
      if (!fits(g, p, r, x, y - 1)) { bool in; G n = lockClear(g, p, r, x, y, in); if (in && n == target) return true; } } }
  return false; }
// ---- certificate ----
int H, D; uint32_t NB, NS, LB, LS, NO;
vector<array<uint8_t,9>> HB; unordered_map<u64, uint32_t> IDX; vector<array<u64,14>> WB; // per board: bits (hold*128+R)
bool inW(uint32_t j, int o, int R) { int i = o * 128 + R; return WB[j][i >> 6] >> (i & 63) & 1; }
G gridOf(uint32_t j) { G g{}; for (int x = 0; x < 9; x++) for (int y = 0; y < HB[j][x]; y++) g[y] |= 1 << x; return g; }
long lookup(const G& g) { // listed board number, or -1. A listed board is 9 solid columns and an empty column 9.
  u64 k = 0; for (int x = 0; x < 10; x++) { int h = 0; while (h < ROWS && (g[h] >> x & 1)) h++;
    for (int y = h; y < ROWS; y++) if (g[y] >> x & 1) return -1;
    if (x == 9) { if (h) return -1; } else k = k * 16 + h; }
  auto it = IDX.find(k); return it == IDX.end() ? -1 : (long)it->second; }
int main(int argc, char** argv) {
  FILE* f = fopen(argv[1], "rb"); vector<uint8_t> M; int ch; while ((ch = fgetc(f)) != EOF) M.push_back(ch); fclose(f);
  auto rd = [&](size_t o) { return (uint32_t)M[o] | M[o+1] << 8 | M[o+2] << 16 | (uint32_t)M[o+3] << 24; };
  if (M.size() < 28 || memcmp(M.data(), "TOC2", 4)) { puts("not TOC2"); return 1; }
  H = M[4]; D = M[5]; NB = rd(8); NS = rd(12); LB = rd(16); LS = rd(20); NO = rd(24);
  printf("header: max height %d, neighbour diff %d, %u boards, %u situations, %u opening positions\n", H, D, NB, NS, NO);
  if (H > 16) { puts("height above 16: refuse"); return 1; }
  // board list: gaps (varint) between listed vectors, in lexicographic order of all valid vectors
  { size_t p = 28, end = 28 + LB; uint32_t j = 0; u64 gap = 0; bool more = true;
    auto readGap = [&]() { if (j >= NB || p >= end) { more = false; return; } gap = 0; int s = 0; for (;;) { uint8_t c = M[p++]; gap |= (u64)(c & 127) << s; s += 7; if (!(c & 128) || p >= end) break; } };
    readGap(); array<uint8_t,9> h{};
    function<void(int,int)> walk = [&](int i, int sum) {
      if (!more) return;
      if (i == 9) { if (sum % 4) return; if (gap) { gap--; return; } HB.push_back(h); j++; readGap(); return; }
      int lo = i ? max(0, h[i-1] - D) : 0, hi = i ? min(H, h[i-1] + D) : H;
      for (int v = lo; v <= hi && more; v++) { h[i] = v; walk(i + 1, sum + v); } };
    walk(0, 0);
    if (HB.size() != NB || p != end) { puts("board list does not decode"); return 1; } }
  for (uint32_t j = 0; j < NB; j++) { u64 k = 0; for (int x = 0; x < 9; x++) k = k * 16 + HB[j][x]; IDX[k] = j; }
  WB.assign(NB, {});
  { size_t p = 28 + LB, end = 28 + LB + LS; u64 ns = 0;
    for (uint32_t j = 0; j < NB; j++) { int hm = M[p++];
      for (int o = 0; o < 7; o++) if (hm >> o & 1) for (;;) { int c = M[p++], R = c & 127; if (R == 0) { puts("bad R"); return 1; }
        int i = o * 128 + R; WB[j][i >> 6] |= 1ULL << (i & 63); ns++; if (c & 128) break; } }
    if (p != end || ns != NS) { puts("situation list does not decode"); return 1; } }
  // A. closure
  atomic<u64> fails{0}, deals{0}; int maxh = 0;
  for (auto& h : HB) for (int x = 0; x < 9; x++) maxh = max(maxh, (int)h[x]);
  { int T = thread::hardware_concurrency(); vector<thread> th;
    for (int t = 0; t < T; t++) th.emplace_back([&, t]() { vector<G> d; vector<long> tg[7];
      for (uint32_t j = t; j < NB; j += T) { G g = gridOf(j);
        for (int p = 0; p < 7; p++) { hardDrops(g, p, d); tg[p].clear(); for (auto& n : d) { long k = lookup(n); if (k >= 0) tg[p].push_back(k); } }
        for (int o = 0; o < 7; o++) for (int R = 1; R < 128; R++) if (inW(j, o, R))
          for (int r = 0; r < 7; r++) if (R >> r & 1) { int R2 = R & ~(1 << r); if (!R2) R2 = 127; deals++; bool ok = false;
            for (long k : tg[r]) if (inW(k, o, R2)) { ok = true; break; }
            if (!ok) for (long k : tg[o]) if (inW(k, r, R2)) { ok = true; break; }
            if (!ok) fails++; } } });
    for (auto& x : th) x.join(); }
  printf("A. closure: %llu (situation, deal) pairs, %llu with no move back into the region, tallest listed stack %d\n",
         (unsigned long long)deals.load(), (unsigned long long)fails.load(), maxh);
  // B. opening
  struct Op { G g, h; int a, b, R, keep; }; vector<Op> ops; set<tuple<G,int,int,int>> OPEN;
  { size_t p = 28 + LB + LS;
    for (uint32_t i = 0; i < NO; i++) { Op w{}; w.a = M[p]; w.b = M[p+1]; w.R = M[p+2]; w.keep = M[p+3]; p += 4;
      for (int k = 0; k < 2; k++) { int n = M[p++]; for (int y = 0; y < n; y++) { int row = M[p] | M[p+1] << 8; p += 2; (k ? w.h : w.g)[y] = row; } }
      ops.push_back(w); OPEN.insert({w.g, min(w.a, w.b), max(w.a, w.b), w.R}); }
    if (p != M.size()) { puts("opening list does not decode"); return 1; } }
  auto hasMoveIn = [&](const G& g, int o, int r, int R2) { vector<G> d;
    for (int t = 0; t < 2; t++) { int pl = t ? o : r, kp = t ? r : o; hardDrops(g, pl, d);
      for (auto& n : d) { long k = lookup(n); if (k >= 0 && inW(k, kp, R2)) return true; } } return false; };
  auto covered = [&](const G& g, int a, int b, int R) { return OPEN.count({g, min(a, b), max(a, b), R}) || hasMoveIn(g, a, b, R); };
  u64 obad = 0, nslide = 0; vector<G> d;
  for (auto& w : ops) { bool ok = (w.keep == w.a || w.keep == w.b); int pl = w.keep == w.a ? w.b : w.a;
    if (ok) { hardDrops(w.g, pl, d); if (!binary_search(d.begin(), d.end(), w.h)) { ok = reachTo(w.g, pl, w.h); nslide += ok; } }
    for (int r = 0; ok && r < 7; r++) if (w.R >> r & 1) { int R2 = w.R & ~(1 << r); if (!R2) R2 = 127; if (!covered(w.h, w.keep, r, R2)) ok = false; }
    if (!ok) obad++; }
  printf("B. opening: %zu listed moves, %llu illegal or not covered; %llu need a slide (reach mode), the rest are hard drops\n",
         ops.size(), (unsigned long long)obad, (unsigned long long)nslide);
  // C. start, lenient and strict
  G empty{}; int lenBad = 0, strictBad = 0;
  for (int a = 0; a < 7; a++) for (int b = 0; b < 7; b++) if (a != b) { int R = 127 & ~(1 << a) & ~(1 << b);
    if (!covered(empty, a, b, R)) lenBad++;
    // strict: a was held at spawn (hold now locked for b), so b must be placed and a kept
    bool s = false;
    for (auto& w : ops) if (w.g == empty && w.R == R && ((w.a == a && w.b == b) || (w.a == b && w.b == a)) && w.keep == a) s = true;
    if (!s) { hardDrops(empty, b, d); for (auto& n : d) { long k = lookup(n); if (k >= 0 && inW(k, a, R)) s = true; } }
    if (!s) strictBad++; }
  printf("C. start: 42 ordered first-two-piece pairs; lenient uncovered %d, strict (hold first piece, place second) uncovered %d\n", lenBad, strictBad);
  // D. strict 0-preview start, per first piece a. The bot must decide before seeing b.
  //    Path 1: hold a, then place b keeping a (the hold is locked for b).
  //    Path 2: hard-drop a blind somewhere; when b spawns, store b in the empty hold; then c
  //            spawns locked and must be placed keeping b.
  auto strictCov = [&](const G& g, int held, int locked, int R) {
    for (auto& w : ops) if (w.g == g && w.R == R && ((w.a == held && w.b == locked) || (w.a == locked && w.b == held)) && w.keep == held) return true;
    vector<G> dd; hardDrops(g, locked, dd); for (auto& n : dd) { long k = lookup(n); if (k >= 0 && inW(k, held, R)) return true; } return false; };
  int firstBad = 0;
  for (int a = 0; a < 7; a++) { int Ra = 127 & ~(1 << a);
    bool p1 = true; for (int b = 0; b < 7; b++) if (Ra >> b & 1) if (!strictCov(empty, a, b, Ra & ~(1 << b))) p1 = false;
    bool p2 = false; vector<G> da; hardDrops(empty, a, da);
    for (auto& ga : da) { bool all = true;
      for (int b = 0; b < 7 && all; b++) if (Ra >> b & 1) { int Rb = Ra & ~(1 << b);
        for (int c = 0; c < 7 && all; c++) if (Rb >> c & 1) if (!strictCov(ga, b, c, Rb & ~(1 << c))) all = false; }
      if (all) { p2 = true; break; } }
    printf("   first piece %c: hold-it path %s, place-it-blind path %s\n", "IOTSZJL"[a], p1 ? "works" : "fails", p2 ? "works" : "fails");
    if (!p1 && !p2) firstBad++; }
  printf("D. strict 0-preview start: %d of 7 first pieces have no line that the certificate covers\n", firstBad);
  // ===== Strict 0-preview opening search =====
  // Rules: the bot sees only the current piece and the held piece. Hold may be used once per
  // spawned piece: storing into an empty hold brings the next piece, which is locked (cannot be
  // held); swapping brings the held piece out, and it is locked too. A piece that spawns from
  // the queue normally is unlocked. Moves are hard drops (or reach-mode slides if SLIDE=1).
  // A covered empty cell can never be cleared, and region boards have none, so the search only
  // keeps hole-free boards. Targets: a region situation right after a placement, or one of
  // the certificate's opening positions reached with the new piece unlocked.
  bool SLIDE = getenv("SLIDE") != nullptr; int MAXD = argc > 2 ? atoi(argv[2]) : 8; int CAPH = getenv("CAPH") ? atoi(getenv("CAPH")) : 12;
  auto holesOf = [](const G& g) { int n = 0; uint16_t above = 0; for (int y = ROWS - 1; y >= 0; y--) { n += __builtin_popcount(above & ~g[y] & 1023); above |= g[y]; } return n; };
  auto heightOf = [](const G& g) { int h = 0; for (int y = 0; y < ROWS; y++) if (g[y]) h = y + 1; return h; };
  auto placements = [&](const G& g, int p, vector<G>& out) {
    vector<G> d; hardDrops(g, p, d); out.clear();
    if (SLIDE) { // add reach-mode results: BFS over rotation at spawn, left/right/down
      set<G> seenB(d.begin(), d.end());
      for (int r = 0; r < 4; r++) { set<pair<int,int>> seen; vector<pair<int,int>> st;
        for (int x = -3; x < W; x++) if (fits(g, p, r, x, SPAWN_Y)) { seen.insert({x, SPAWN_Y}); st.push_back({x, SPAWN_Y}); }
        while (!st.empty()) { auto [x, y] = st.back(); st.pop_back(); pair<int,int> nb[3] = {{x - 1, y}, {x + 1, y}, {x, y - 1}};
          for (auto& q : nb) if (!seen.count(q) && fits(g, p, r, q.first, q.second)) { seen.insert(q); st.push_back(q); }
          if (!fits(g, p, r, x, y - 1)) { bool in; G n = lockClear(g, p, r, x, y, in); if (in && !seenB.count(n)) { seenB.insert(n); d.push_back(n); } } } } }
    int HOLES = getenv("HOLES") ? atoi(getenv("HOLES")) : 0;
    for (auto& n : d) if (holesOf(n) <= HOLES && heightOf(n) <= CAPH) out.push_back(n);
    // order: region boards first, then fewer cells in the well column, then lower
    auto sc = [&](const G& n) { int well = 0; for (int y = 0; y < ROWS; y++) well += n[y] >> 9 & 1; return (lookup(n) >= 0 ? 0 : 1000) + 100 * holesOf(n) + 10 * well + heightOf(n); };
    sort(out.begin(), out.end(), [&](const G& a, const G& b) { return sc(a) < sc(b); }); };
  auto inOpen = [&](const G& g, int o, int n, int R) { return o != 7 && OPEN.count({g, min(o, n), max(o, n), R}) > 0; };
  typedef tuple<G,int,int,int,int> St; // board, hold, cur, locked, R
  map<St, int> failAt;                 // failed with this many pieces of search left
  map<St, pair<int,G>> book;           // winning action: 0 place cur, 1 swap, 2 store; resulting board
  long long nodes = 0;
  function<bool(const St&, int)> solve = [&](const St& s, int d) -> bool {
    auto bi = book.find(s); if (bi != book.end()) return true;
    auto fi = failAt.find(s); if (fi != failAt.end() && fi->second >= d) return false;
    if (d <= 0) return false; nodes++;
    auto [g, hold, cur, locked, R] = s;
    auto allDeals = [&](const G& g2, int h2, bool lk) { // after an action: every deal must be won
      if (!lk && h2 != 7) { long k = lookup(g2); if (k >= 0 && inW(k, h2, R)) return true; }
      if (d <= 1) return false;
      for (int n = 0; n < 7; n++) if (R >> n & 1) { int R2 = R & ~(1 << n); if (!R2) R2 = 127;
        if (!lk && inOpen(g2, h2, n, R2)) continue;
        if (!solve(St{g2, h2, n, lk ? 1 : 0, R2}, d - 1)) return false; }
      return true; };
    vector<G> pl;
    placements(g, cur, pl); for (auto& g2 : pl) if (allDeals(g2, hold, false)) { book[s] = {0, g2}; return true; }
    if (!locked && hold != 7) { placements(g, hold, pl); for (auto& g2 : pl) if (allDeals(g2, cur, false)) { book[s] = {1, g2}; return true; } }
    if (!locked && hold == 7) { if (allDeals(g, cur, true)) { book[s] = {2, g}; return true; } }
    failAt[s] = max(failAt[s], d); return false; };
  int okc = 0;
  const char* FIRST = getenv("FIRST");
  for (int a = 0; a < 7; a++) { if (FIRST && !strchr(FIRST, "IOTSZJL"[a])) continue; St s0{empty, 7, a, 0, 127 & ~(1 << a)}; bool w = false; int dd;
    for (dd = 1; dd <= MAXD && !w; dd++) { w = solve(s0, dd); fprintf(stderr, "  %c depth %d: %s (%lld nodes)\n", "IOTSZJL"[a], dd, w ? "win" : "-", nodes); }
    okc += w; printf("   first piece %c: %s (search depth %d, %lld nodes so far)\n", "IOTSZJL"[a], w ? "strict opening FOUND" : "none", dd - 1, nodes); fflush(stdout); }
  printf("F. strict search: %d of 7 first pieces solved, book has %zu positions\n", okc, book.size());
  // export the book (only entries reachable from the starts)
  FILE* bf = fopen(argc > 3 ? argv[3] : "book.txt", "w"); set<St> seen; vector<St> st;
  for (int a = 0; a < 7; a++) { St s0{empty, 7, a, 0, 127 & ~(1 << a)}; if (book.count(s0)) { st.push_back(s0); seen.insert(s0); } }
  size_t nb = 0;
  while (!st.empty()) { St s = st.back(); st.pop_back(); auto [g, hold, cur, locked, R] = s; auto [act, g2] = book[s];
    auto pr = [&](const G& x) { int h = heightOf(x); fprintf(bf, " %d", h); for (int y = 0; y < h; y++) fprintf(bf, " %d", x[y]); };
    fprintf(bf, "%d %d %d %d %d", hold, cur, locked, R, act); pr(g); pr(g2); fprintf(bf, "\n"); nb++;
    int h2 = act == 0 ? hold : cur; bool lk = act == 2;
    if (!lk && h2 != 7) { long k = lookup(g2); if (k >= 0 && inW(k, h2, R)) continue; }
    for (int n = 0; n < 7; n++) if (R >> n & 1) { int R2 = R & ~(1 << n); if (!R2) R2 = 127; if (!lk && inOpen(g2, h2, n, R2)) continue;
      St t{g2, h2, n, lk ? 1 : 0, R2}; if (!seen.count(t)) { seen.insert(t); st.push_back(t); } } }
  fclose(bf); printf("book exported: %zu positions\n", nb);
  return okc == 7 ? 0 : 1;
}
