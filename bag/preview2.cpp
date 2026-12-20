// preview2.cpp: memory-lean exact 7-bag survival game with k previews and optional hold.
// Same model as preview.cpp (hard drop only; adversary orders each bag adaptively,
// seeing board, queue and hold; player sees current piece + k previews).
// Stores only player-to-move positions (queue full), canonicalised under left-right
// mirror (S<->Z, J<->L), in an open-addressing table; successors are recomputed on
// every sweep instead of being stored. Survival forever = root in greatest fixed point.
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
int W, H, K; bool HOLD;
vector<vector<array<int,8>>> shapes(7);
const int MIR[8] = {0,1,2,4,3,6,5,7};
void addShape(int p, vector<pair<int,int>> c) {
  set<vector<pair<int,int>>> seen;
  for (int r = 0; r < 4; r++) {
    int mx = 1e9, my = 1e9; for (auto& q : c) { mx = min(mx, q.first); my = min(my, q.second); }
    vector<pair<int,int>> n; for (auto& q : c) n.push_back({q.first - mx, q.second - my});
    sort(n.begin(), n.end());
    if (!seen.count(n)) { seen.insert(n); array<int,8> a; for (int i = 0; i < 4; i++) { a[2*i] = n[i].first; a[2*i+1] = n[i].second; } shapes[p].push_back(a); }
    for (auto& q : c) q = {q.second, -q.first};
  }
}
void placements(u64 b, int p, vector<u64>& out) {
  out.clear(); int ht[16];
  for (int x = 0; x < W; x++) { ht[x] = 0; for (int y = H - 1; y >= 0; y--) if ((b >> (y * W + x)) & 1) { ht[x] = y + 1; break; } }
  for (auto& s : shapes[p]) { int sw = 0; for (int i = 0; i < 4; i++) sw = max(sw, s[2*i]);
    for (int x0 = 0; x0 + sw < W; x0++) { int y0 = 0;
      for (int i = 0; i < 4; i++) y0 = max(y0, ht[x0 + s[2*i]] - s[2*i+1]);
      bool ok = true; u64 nb = b;
      for (int i = 0; i < 4; i++) { int y = y0 + s[2*i+1]; if (y >= H) { ok = false; break; } nb |= 1ULL << (y * W + x0 + s[2*i]); }
      if (!ok) continue;
      u64 full = (1ULL << W) - 1, r = 0; int k = 0;
      for (int y = 0; y < H; y++) { u64 row = (nb >> (y * W)) & full; if (row != full) { r |= row << (k * W); k++; } }
      out.push_back(r); } }
  sort(out.begin(), out.end()); out.erase(unique(out.begin(), out.end()), out.end());
}
// meta: mask(7) | queue (K+1 pieces, 3 bits each, from bit 7) | hold (3 bits at 28)
inline uint32_t pack(int mask, const int* q, int L, int hold) { uint32_t m = mask; for (int i = 0; i < L; i++) m |= (uint32_t)q[i] << (7 + 3 * i); return m | (uint32_t)hold << 28; }
u64 mirB(u64 b) { u64 r = 0; for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (b >> (y * W + x) & 1) r |= 1ULL << (y * W + W - 1 - x); return r; }
uint32_t mirM(uint32_t m) { int mask = m & 127, nm = 0; for (int p = 0; p < 7; p++) if (mask >> p & 1) nm |= 1 << MIR[p];
  uint32_t r = nm; for (int i = 0; i <= K; i++) r |= (uint32_t)MIR[(m >> (7 + 3 * i)) & 7] << (7 + 3 * i); return r | (uint32_t)MIR[m >> 28] << 28; }
inline void canon(u64& b, uint32_t& m) { u64 b2 = mirB(b); uint32_t m2 = mirM(m); if (b2 < b || (b2 == b && m2 < m)) { b = b2; m = m2; } }
// open addressing table
u64 CAP; vector<u64> TB; vector<uint32_t> TM; vector<char> USED; size_t cnt = 0;
inline u64 hsh(u64 b, uint32_t m) { u64 h = b * 0x9E3779B97F4A7C15ULL ^ (u64)m * 0xC2B2AE3D27D4EB4FULL; h ^= h >> 29; return h & (CAP - 1); }
inline long long find(u64 b, uint32_t m) { u64 i = hsh(b, m); while (USED[i]) { if (TB[i] == b && TM[i] == m) return i; i = (i + 1) & (CAP - 1); } return -1 - (long long)i; }
vector<u64> work;
inline void insert(u64 b, uint32_t m) { canon(b, m); long long r = find(b, m); if (r >= 0) return; u64 i = -1 - r; USED[i] = 1; TB[i] = b; TM[i] = m; cnt++; work.push_back(i);
  if (cnt > CAP * 7 / 10) { printf("%dx%d k=%d %s: table full (%zu states)\n", W, H, K, HOLD ? "hold" : "nohold", cnt); fflush(stdout); exit(3); } }
vector<char> alive;
// enumerate actions of position (b,m); for each action call f(after-board, mask, rest[K], hold)
template <class F> void actions(u64 b, uint32_t m, vector<u64>& pl, F f) {
  int mask = m & 127, q[8]; for (int i = 0; i <= K; i++) q[i] = (m >> (7 + 3 * i)) & 7; int hold = m >> 28;
  placements(b, q[0], pl); for (u64 nb : pl) f(nb, mask, q + 1, hold);
  if (HOLD) { if (hold == 7) f(b, mask, q + 1, q[0]);
    else if (hold != q[0]) { vector<u64> pl2; placements(b, hold, pl2); for (u64 nb : pl2) f(nb, mask, q + 1, q[0]); } }
}
int main(int argc, char** argv) {
  W = atoi(argv[1]); H = atoi(argv[2]); K = atoi(argv[3]); HOLD = argc > 4 && string(argv[4]) == "hold";
  int lg = getenv("LOGCAP") ? atoi(getenv("LOGCAP")) : 27; CAP = 1ULL << lg;
  TB.assign(CAP, 0); TM.assign(CAP, 0); USED.assign(CAP, 0);
  addShape(0, {{0,0},{1,0},{2,0},{3,0}}); addShape(1, {{0,0},{1,0},{0,1},{1,1}});
  addShape(2, {{0,0},{1,0},{2,0},{1,1}}); addShape(3, {{0,0},{1,0},{1,1},{2,1}});
  addShape(4, {{1,0},{2,0},{0,1},{1,1}}); addShape(5, {{0,0},{1,0},{2,0},{0,1}});
  addShape(6, {{0,0},{1,0},{2,0},{2,1}});
  // roots: adversary deals the first K+1 pieces from a fresh bag (bag refills after 7)
  vector<pair<u64,uint32_t>> roots;
  function<void(int, vector<int>&)> deal = [&](int mask, vector<int>& q) {
    if ((int)q.size() == K + 1) { u64 b = 0; uint32_t m = pack(mask, q.data(), K + 1, 7); canon(b, m); roots.push_back({b, m}); return; }
    for (int p = 0; p < 7; p++) if (mask >> p & 1) { int nm = mask & ~(1 << p); if (!nm) nm = 127; q.push_back(p); deal(nm, q); q.pop_back(); } };
  vector<int> tmp; deal(127, tmp);
  for (auto& r : roots) insert(r.first, r.second);
  vector<u64> pl;
  for (size_t w = 0; w < work.size(); w++) { u64 i = work[w];
    actions(TB[i], TM[i], pl, [&](u64 nb, int mask, const int* rest, int hold) {
      int q[8]; for (int j = 0; j < K; j++) q[j] = rest[j];
      for (int p = 0; p < 7; p++) if (mask >> p & 1) { int nm = mask & ~(1 << p); if (!nm) nm = 127; q[K] = p; insert(nb, pack(nm, q, K + 1, hold)); } }); }
  vector<u64>().swap(work);
  alive.assign(CAP, 0); for (u64 i = 0; i < CAP; i++) alive[i] = USED[i];
  bool ch = true; int sweeps = 0;
  while (ch) { ch = false; sweeps++; atomic<bool> any(false);
    auto job = [&](u64 lo, u64 hi) { vector<u64> pl; bool c = false;
      for (u64 i = lo; i < hi; i++) if (alive[i]) { bool ok = false;
        actions(TB[i], TM[i], pl, [&](u64 nb, int mask, const int* rest, int hold) {
          if (ok) return; int q[8]; for (int j = 0; j < K; j++) q[j] = rest[j]; bool all = true;
          for (int p = 0; p < 7 && all; p++) if (mask >> p & 1) { int nm = mask & ~(1 << p); if (!nm) nm = 127; q[K] = p;
            u64 b2 = nb; uint32_t m2 = pack(nm, q, K + 1, hold); canon(b2, m2); long long r = find(b2, m2); if (r < 0 || !alive[r]) all = false; }
          if (all) ok = true; });
        if (!ok) { alive[i] = 0; c = true; } }
      if (c) any = true; };
    int T = 4; vector<thread> th; for (int t = 0; t < T; t++) th.emplace_back(job, CAP * t / T, CAP * (t + 1) / T); for (auto& t : th) t.join();
    ch = any; }
  bool win = true; for (auto& r : roots) { long long x = find(r.first, r.second); if (x < 0 || !alive[x]) win = false; }
  size_t na = 0; for (u64 i = 0; i < CAP; i++) na += alive[i];
  printf("%dx%d k=%d %s: positions=%zu surviving=%zu sweeps=%d -> %s\n", W, H, K, HOLD ? "hold" : "nohold", cnt, na, sweeps, win ? "SURVIVES" : "LOSES");
  return win ? 0 : 1;
}
