// survive.cpp: does the player survive FOREVER against an adaptive adversary?
// Model: W x H well, hard drop only (choose rotation + column, drop from above),
// piece must rest fully inside the well, full rows clear, no hold, no preview.
// The adversary sees the board and picks the next piece, restricted either to an
// alphabet (any piece from a subset, any number of times) or to the 7-bag rule.
// Survival forever = the start state lies in the greatest fixed point of
// "for every allowed next piece there is a placement into a surviving state".
// Because the adversary adapts, survival here implies survival against every
// fixed sequence of that kind, and since the player is the weakest (drop-only),
// it holds under every stronger movement model too.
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
int W, H; bool HF = false; // HF: player restricts itself to hole-free boards (still a valid survival proof)
const char* PN = "IOTSZJL";
vector<vector<array<int,8>>> shapes(7); // per piece: list of orientations, cells as (x,y)*4
void addShape(int p, vector<pair<int,int>> c) {
  // generate 4 rotations, normalise, dedupe
  set<vector<pair<int,int>>> seen;
  for (int r = 0; r < 4; r++) {
    int mx = 1e9, my = 1e9; for (auto& q : c) { mx = min(mx, q.first); my = min(my, q.second); }
    vector<pair<int,int>> n; for (auto& q : c) n.push_back({q.first - mx, q.second - my});
    sort(n.begin(), n.end());
    if (!seen.count(n)) { seen.insert(n); array<int,8> a; for (int i = 0; i < 4; i++) { a[2*i] = n[i].first; a[2*i+1] = n[i].second; } shapes[p].push_back(a); }
    for (auto& q : c) q = {q.second, -q.first};
  }
}
struct Key { u64 b; int m; bool operator==(const Key& o) const { return b == o.b && m == o.m; } };
struct KH { size_t operator()(const Key& k) const { return hash<u64>()(k.b * 1000003ULL ^ (u64)k.m * 0x9E3779B97F4A7C15ULL); } };
inline bool cell(u64 b, int x, int y) { return (b >> (y * W + x)) & 1; }
void placements(u64 b, int p, vector<u64>& out) {
  out.clear();
  int ht[16]; for (int x = 0; x < W; x++) { ht[x] = 0; for (int y = H - 1; y >= 0; y--) if (cell(b, x, y)) { ht[x] = y + 1; break; } }
  for (auto& s : shapes[p]) {
    int sw = 0; for (int i = 0; i < 4; i++) sw = max(sw, s[2*i]); 
    for (int x0 = 0; x0 + sw < W; x0++) {
      int y0 = 0;
      for (int i = 0; i < 4; i++) y0 = max(y0, ht[x0 + s[2*i]] - s[2*i+1]);
      bool ok = true; u64 nb = b;
      for (int i = 0; i < 4; i++) { int y = y0 + s[2*i+1]; if (y >= H) { ok = false; break; } nb |= 1ULL << (y * W + x0 + s[2*i]); }
      if (!ok) continue;
      // clear full rows
      u64 full = (1ULL << W) - 1, r = 0; int k = 0;
      for (int y = 0; y < H; y++) { u64 row = (nb >> (y * W)) & full; if (row != full) { r |= row << (k * W); k++; } }
      if (HF) { bool ok2 = true; for (int x = 0; x < W && ok2; x++) { bool gap = false; for (int y = 0; y < H; y++) { bool c = (r >> (y * W + x)) & 1; if (!c) gap = true; else if (gap) { ok2 = false; break; } } } if (!ok2) continue; }
      out.push_back(r);
    }
  }
}
int main(int argc, char** argv) {
  if (argc < 4) { fprintf(stderr, "usage: survive W H (bag | PIECES)\n"); return 2; }
  W = atoi(argv[1]); H = atoi(argv[2]); string mode = argv[3];
  if (W * H > 64) { fprintf(stderr, "W*H must be <= 64\n"); return 2; }
  addShape(0, {{0,0},{1,0},{2,0},{3,0}}); addShape(1, {{0,0},{1,0},{0,1},{1,1}});
  addShape(2, {{0,0},{1,0},{2,0},{1,1}}); addShape(3, {{0,0},{1,0},{1,1},{2,1}});
  addShape(4, {{1,0},{2,0},{0,1},{1,1}}); addShape(5, {{0,0},{1,0},{2,0},{0,1}});
  addShape(6, {{0,0},{1,0},{2,0},{2,1}});
  HF = getenv("HOLEFREE") != nullptr;
  bool bag = mode == "bag"; int alpha = 0;
  if (!bag) for (char c : mode) { const char* q = strchr(PN, c); if (q) alpha |= 1 << (q - PN); }
  auto allowedMask = [&](int m) { return bag ? m : alpha; };
  auto nextMask = [&](int m, int p) { if (!bag) return 0; int n = m & ~(1 << p); return n ? n : 127; };
  // BFS reachable states
  unordered_map<Key, int, KH> id; vector<Key> st;
  vector<int> off; vector<int> succ; vector<int> pieceOf; // CSR: for state s, edges grouped by piece
  vector<int> grpStart; // per state: start index into groups; groups store [begin,end) of succ
  vector<int> gB, gE;
  Key s0{0, bag ? 127 : 0}; id[s0] = 0; st.push_back(s0);
  vector<u64> pl;
  for (size_t i = 0; i < st.size(); i++) {
    Key k = st[i]; grpStart.push_back(gB.size());
    int am = allowedMask(k.m);
    for (int p = 0; p < 7; p++) if (am >> p & 1) {
      placements(k.b, p, pl); gB.push_back(succ.size());
      int nm = nextMask(k.m, p);
      for (u64 nb : pl) { Key nk{nb, nm}; auto it = id.find(nk); int j;
        if (it == id.end()) { j = st.size(); id[nk] = j; st.push_back(nk); } else j = it->second;
        succ.push_back(j); }
      gE.push_back(succ.size());
    }
    if (st.size() > 60000000) { printf("too many states\n"); return 3; }
  }
  grpStart.push_back(gB.size());
  size_t N = st.size();
  vector<char> alive(N, 1); size_t nAlive = N; int sweeps = 0; bool ch = true;
  while (ch) { ch = false; sweeps++;
    for (size_t i = 0; i < N; i++) if (alive[i]) {
      for (int g = grpStart[i]; g < grpStart[i+1]; g++) { bool any = false;
        for (int e = gB[g]; e < gE[g]; e++) if (alive[succ[e]]) { any = true; break; }
        if (!any) { alive[i] = 0; nAlive--; ch = true; break; } } } }
  printf("%dx%d %s: reachable=%zu surviving=%zu sweeps=%d -> %s\n", W, H, mode.c_str(), N, nAlive, sweeps,
         alive[0] ? "PLAYER SURVIVES FOREVER" : "adversary forces a loss");
  return alive[0] ? 0 : 1;
}
