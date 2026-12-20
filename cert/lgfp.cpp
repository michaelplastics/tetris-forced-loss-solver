// lgfp.cpp: on-the-fly (local) greatest-fixed-point solver for Tetris survival on a
// 10-wide well under the 7-bag, with k previews and optional hold.
//
// Player restriction (sound for survival): only hole-free placements, i.e. the piece's
// bottom contour sits exactly on the surface. Such a placement is exactly where a hard
// drop lands, so every certified move is legal in real Tetris with hard drop only.
// Stack height is capped at CAP (moves beyond are forbidden), so the whole play stays
// inside a 10 x CAP band; with CAP <= 18 it fits a 10x20 well with room for the spawn.
// Hole-free + full rows clear => board = column-height profile with min 0.
//
// Search: nodes are player-to-move positions (profile, bag remainder, queue, hold).
// Each node holds one chosen move (tried in heuristic order); its children are all
// positions the adversary can deal next. Children are optimistically assumed alive
// (coinductive); when a node runs out of moves it dies, and each parent whose current
// move leads to it re-chooses. When the worklist empties, the surviving nodes reachable
// from the roots form a closed winning region: a survival certificate, written to disk
// and re-checked by check.cpp.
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
const int W = 10; int CAP = 12, K = 0, DIFF = 99; bool HOLD = false;
const char* PN = "IOTSZJL";
struct Ori { int w; int bot[4]; int top[4]; };
vector<Ori> oris[7]; vector<vector<pair<int,int>>> cellsOf[7];
void addShape(int p, vector<pair<int,int>> c) {
  set<vector<pair<int,int>>> seen;
  for (int r = 0; r < 4; r++) {
    int mx = 1e9, my = 1e9; for (auto& q : c) { mx = min(mx, q.first); my = min(my, q.second); }
    vector<pair<int,int>> n; for (auto& q : c) n.push_back({q.first - mx, q.second - my}); sort(n.begin(), n.end());
    if (!seen.count(n)) { seen.insert(n); Ori o; o.w = 0; for (auto& q : n) o.w = max(o.w, q.first + 1);
      for (int i = 0; i < o.w; i++) { o.bot[i] = 99; o.top[i] = -1; }
      for (auto& q : n) { o.bot[q.first] = min(o.bot[q.first], q.second); o.top[q.first] = max(o.top[q.first], q.second + 1); }
      // hole-free also needs each column of the piece to be contiguous (true for tetrominoes)
      oris[p].push_back(o); cellsOf[p].push_back(n); }
    for (auto& q : c) q = {q.second, -q.first};
  }
}
// exact board: rows 0..11, 10 bits each; rows 0-5 in lo, 6-11 in hi
struct Bd { u64 lo = 0, hi = 0; bool operator==(const Bd& o) const { return lo == o.lo && hi == o.hi; } bool operator<(const Bd& o) const { return lo != o.lo ? lo < o.lo : hi < o.hi; } };
inline int rowOf(const Bd& b, int y) { return y < 6 ? (b.lo >> (10 * y)) & 1023 : (b.hi >> (10 * (y - 6))) & 1023; }
inline void setRow(Bd& b, int y, u64 r) { if (y < 6) { b.lo &= ~(1023ULL << (10 * y)); b.lo |= r << (10 * y); } else { b.hi &= ~(1023ULL << (10 * (y - 6))); b.hi |= r << (10 * (y - 6)); } }
typedef Bd Prof;
// node key: board + meta (mask 7 | hold 3 @7 | queue (K+1)*3 @10)
struct Key { Bd b; uint32_t m; bool operator==(const Key& o) const { return b == o.b && m == o.m; } };
struct KH { size_t operator()(const Key& k) const { u64 h = k.b.lo * 0x9E3779B97F4A7C15ULL ^ k.b.hi * 0xC2B2AE3D27D4EB4FULL ^ (u64)k.m * 0x165667B19E3779F9ULL; return h ^ (h >> 31); } };
inline Key mkKey(Bd b, int mask, int hold, const int* q) { uint32_t m = mask | hold << 7; for (int i = 0; i <= K; i++) m |= (uint32_t)q[i] << (10 + 3 * i); return Key{b, m}; }
// all hard-drop placements of piece p on board b -> resulting boards (rows cleared)
bool HF = false; // optional: forbid placements that create holes
void colHeights(const Bd& b, int* ht) { for (int x = 0; x < W; x++) { ht[x] = 0; for (int y = CAP - 1; y >= 0; y--) if (rowOf(b, y) >> x & 1) { ht[x] = y + 1; break; } } }
void place(const Bd& b, int p, vector<Bd>& out) {
  out.clear(); int ht[W]; colHeights(b, ht);
  for (auto& o : oris[p]) for (int x = 0; x + o.w <= W; x++) {
    int base = 0; for (int i = 0; i < o.w; i++) base = max(base, ht[x + i] - o.bot[i]);
    bool ok = true; for (int i = 0; i < o.w; i++) { if (base + o.top[i] > CAP) ok = false; if (HF && ht[x + i] != base + o.bot[i]) ok = false; }
    if (!ok) continue;
    u64 rows[16]; for (int y = 0; y < CAP; y++) rows[y] = rowOf(b, y);
    for (auto& c : cellsOf[p][&o - &oris[p][0]]) rows[base + c.second] |= 1ULL << (x + c.first);
    Bd n; int k = 0; for (int y = 0; y < CAP; y++) if (rows[y] != 1023) setRow(n, k++, rows[y]);
    if (DIFF < 99) { int h2[W]; colHeights(n, h2); bool okd = true; for (int i = 0; i + 1 < W; i++) if (abs(h2[i] - h2[i+1]) > DIFF) okd = false; if (!okd) continue; }
    out.push_back(n);
  }
  sort(out.begin(), out.end()); out.erase(unique(out.begin(), out.end()), out.end());
}
// heuristic: lower is better
double score(const Bd& b) {
  int ht[W]; colHeights(b, ht); int mx = 0, bump = 0, holes = 0, cells = 0;
  for (int x = 0; x < W; x++) { mx = max(mx, ht[x]); for (int y = 0; y < ht[x]; y++) if (!(rowOf(b, y) >> x & 1)) holes++; else cells++; }
  for (int i = 0; i + 1 < W; i++) bump += abs(ht[i] - ht[i+1]);
  int fit = 0; vector<Bd> tmp; bool save = HF; HF = true;
  for (int p = 0; p < 7; p++) { place(b, p, tmp); fit += min((int)tmp.size(), 3); }
  HF = save;
  return 2.0 * mx + 1.0 * bump + 6.0 * holes + 0.3 * cells - 1.5 * fit;
}
// a "move" = (after-profile, new hold); children = deals
struct Move { Bd prof; int hold; double sc; };
struct Node { int choice = -1; bool dead = false; bool expanded = false; vector<uint32_t> parents; };
unordered_map<Key, uint32_t, KH> idx; vector<Key> keys; vector<Node> nodes; vector<uint32_t> work;
int sweep_max = 0;
uint32_t getNode(Key k) { auto it = idx.find(k); if (it != idx.end()) return it->second; uint32_t i = keys.size(); idx.emplace(k, i); keys.push_back(k); nodes.emplace_back(); work.push_back(i); return i; }
void decode(const Key& k, Prof& h, int& mask, int& hold, int* q) { h = k.b; mask = k.m & 127; hold = (k.m >> 7) & 7; for (int i = 0; i <= K; i++) q[i] = (k.m >> (10 + 3 * i)) & 7; }
vector<Move> moves(const Key& k) {
  Prof h; int mask, hold, q[8]; decode(k, h, mask, hold, q); vector<Move> mv; vector<Bd> pl;
  place(h, q[0], pl); for (auto& r : pl) mv.push_back({r, hold, 0});
  if (HOLD) { if (hold == 7) mv.push_back({h, q[0], 0}); // store, place nothing
    else if (hold != q[0]) { place(h, hold, pl); for (auto& r : pl) mv.push_back({r, q[0], 0}); } }
  for (auto& m : mv) m.sc = score(m.prof) + (m.prof == h ? 1.0 : 0);
  stable_sort(mv.begin(), mv.end(), [](const Move& a, const Move& b) { return a.sc < b.sc; });
  return mv;
}
vector<Key> children(const Key& k, const Move& m) {
  Prof h; int mask, hold, q[8]; decode(k, h, mask, hold, q); vector<Key> ch; int nq[8];
  for (int i = 0; i < K; i++) nq[i] = q[i + 1];
  for (int p = 0; p < 7; p++) if (mask >> p & 1) { int nm = mask & ~(1 << p); if (!nm) nm = 127; nq[K] = p; ch.push_back(mkKey(m.prof, nm, m.hold, nq)); }
  return ch;
}
vector<uint32_t> dying; unordered_map<uint32_t, vector<int>> order;
inline int realChoice(uint32_t i) { return order[i][nodes[i].choice]; }
// pick the next viable move for node i starting after its current choice
void choose(uint32_t i) {
  auto mv = moves(keys[i]);
  // reuse-first: among viable moves, prefer one whose children all exist already
  // (adds no new positions), then by heuristic. Choice indices refer to this fixed order,
  // so compute the order once per node and cache it.
  auto& ord = order[i];
  if (ord.empty()) { vector<pair<pair<int,double>,int>> v;
    for (int c = 0; c < (int)mv.size(); c++) { int nw = 0; for (auto& ck : children(keys[i], mv[c])) if (!idx.count(ck)) nw++; v.push_back({{nw > 0, mv[c].sc}, c}); }
    sort(v.begin(), v.end()); for (auto& x : v) ord.push_back(x.second); }
  for (int cc = nodes[i].choice + 1; cc < (int)ord.size(); cc++) { int c = ord[cc];
    auto ch = children(keys[i], mv[c]); bool ok = true;
    for (auto& ck : ch) { auto it = idx.find(ck); if (it != idx.end() && nodes[it->second].dead) { ok = false; break; } }
    if (!ok) continue;
    nodes[i].choice = cc;
    for (auto& ck : ch) { uint32_t j = getNode(ck); nodes[j].parents.push_back(i); }
    return;
  }
  nodes[i].dead = true; dying.push_back(i);
}
int main(int argc, char** argv) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  K = atoi(argv[1]); HF = getenv("HOLEFREE") != nullptr; HOLD = argc > 2 && string(argv[2]) == "hold"; if (argc > 3) CAP = atoi(argv[3]); if (argc > 4) DIFF = atoi(argv[4]);
  size_t LIMIT = getenv("LIMIT") ? atoll(getenv("LIMIT")) : 40000000;
  addShape(0, {{0,0},{1,0},{2,0},{3,0}}); addShape(1, {{0,0},{1,0},{0,1},{1,1}});
  addShape(2, {{0,0},{1,0},{2,0},{1,1}}); addShape(3, {{0,0},{1,0},{1,1},{2,1}});
  addShape(4, {{1,0},{2,0},{0,1},{1,1}}); addShape(5, {{0,0},{1,0},{2,0},{0,1}});
  addShape(6, {{0,0},{1,0},{2,0},{2,1}});
  // roots: every possible first K+1 pieces from a fresh bag, empty board, empty hold
  vector<uint32_t> roots;
  function<void(int, vector<int>&)> deal = [&](int mask, vector<int>& q) {
    if ((int)q.size() == K + 1) { roots.push_back(getNode(mkKey(Bd{}, mask, 7, q.data()))); return; }
    for (int p = 0; p < 7; p++) if (mask >> p & 1) { int nm = mask & ~(1 << p); if (!nm) nm = 127; q.push_back(p); deal(nm, q); q.pop_back(); } };
  vector<int> t; deal(127, t);
  auto t0 = chrono::steady_clock::now();
  size_t wpos = 0;
  while (wpos < work.size() || !dying.empty()) {
    while (!dying.empty()) { uint32_t d = dying.back(); dying.pop_back();
      for (uint32_t par : nodes[d].parents) if (!nodes[par].dead) {
        // does par's current move still lead to d?  (re-check: re-choose if any child dead)
        auto mv = moves(keys[par]); auto ch = children(keys[par], mv[realChoice(par)]); bool hit = false;
        for (auto& ck : ch) if (ck == keys[d]) hit = true;
        if (hit) choose(par); }
      for (uint32_t r : roots) if (nodes[r].dead) { printf("K=%d %s CAP=%d DIFF=%d: root dead -> no certificate in this restricted model (%zu nodes)\n", K, HOLD ? "hold" : "nohold", CAP, DIFF, keys.size()); return 1; } }
    if (wpos >= work.size()) break;
    uint32_t i = work[wpos++];
    if (nodes[i].dead || nodes[i].expanded) continue;
    nodes[i].expanded = true; choose(i);
    if ((wpos % 20000) == 0) { size_t nd = 0; for (auto& x : nodes) nd += x.dead; fprintf(stderr, "  expanded %zu / %zu nodes, dead %zu\n", wpos, keys.size(), nd); }
    if (keys.size() > LIMIT) { printf("node limit hit (%zu)\n", keys.size()); return 3; }
  }
  // collect certificate: live nodes reachable from roots via chosen moves
  vector<char> in(keys.size(), 0); vector<uint32_t> st(roots.begin(), roots.end()); for (auto r : roots) in[r] = 1;
  FILE* f = fopen("cert.bin", "wb"); size_t n = 0;
  int hdr[4] = {K, HOLD, CAP, DIFF}; fwrite(hdr, sizeof hdr, 1, f);
  while (!st.empty()) { uint32_t i = st.back(); st.pop_back();
    auto mv = moves(keys[i]); const Move& m = mv[realChoice(i)];
    u64 rec[6] = {keys[i].b.lo, keys[i].b.hi, keys[i].m, m.prof.lo, m.prof.hi, (u64)m.hold}; fwrite(rec, sizeof rec, 1, f); n++;
    for (auto& ck : children(keys[i], m)) { uint32_t j = idx[ck]; if (!in[j]) { in[j] = 1; st.push_back(j); } } }
  fclose(f);
  double secs = chrono::duration<double>(chrono::steady_clock::now() - t0).count();
  printf("K=%d %s CAP=%d DIFF=%d: SURVIVES. explored %zu nodes, certificate %zu positions, %.1fs -> cert.bin\n", K, HOLD ? "hold" : "nohold", CAP, DIFF, keys.size(), n, secs);
}
