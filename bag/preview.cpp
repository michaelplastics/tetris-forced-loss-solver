// preview.cpp: exact 7-bag survival game with k previews and optional hold.
// Model: W x H well (W*H <= 64), hard drop only (rotation + column, drop from above),
// piece must rest fully inside the well, full rows clear. The adversary chooses
// the order of every bag adaptively (it sees the board, queue and hold). The player
// sees the current piece plus k preview pieces. Hold (if enabled): the player may
// place the held piece instead of the current one (current goes to hold), or, when
// the hold is empty, put the current piece into hold without placing anything.
// Output: whether the player can survive forever from the empty well
// (greatest fixed point over the reachable game graph).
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
const char* PN = "IOTSZJL";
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
// meta: mask(7) | len(3) | queue (len*3 bits, front first) | hold(3, 7 = none)
struct Key { u64 b; uint32_t m; bool operator==(const Key& o) const { return b == o.b && m == o.m; } };
struct KH { size_t operator()(const Key& k) const { return hash<u64>()(k.b * 0x9E3779B97F4A7C15ULL ^ ((u64)k.m << 1)); } };
inline uint32_t pack(int mask, const vector<int>& q, int hold) { uint32_t m = mask | (q.size() << 7); for (size_t i = 0; i < q.size(); i++) m |= q[i] << (10 + 3 * i); return m | (uint32_t)hold << 28; }
inline void unpack(uint32_t m, int& mask, vector<int>& q, int& hold) { mask = m & 127; int L = (m >> 7) & 7; q.resize(L); for (int i = 0; i < L; i++) q[i] = (m >> (10 + 3 * i)) & 7; hold = m >> 28; }
int main(int argc, char** argv) {
  W = atoi(argv[1]); H = atoi(argv[2]); K = atoi(argv[3]); HOLD = argc > 4 && string(argv[4]) == "hold";
  u64 LIMIT = getenv("LIMIT") ? atoll(getenv("LIMIT")) : 80000000ULL;
  addShape(0, {{0,0},{1,0},{2,0},{3,0}}); addShape(1, {{0,0},{1,0},{0,1},{1,1}});
  addShape(2, {{0,0},{1,0},{2,0},{1,1}}); addShape(3, {{0,0},{1,0},{1,1},{2,1}});
  addShape(4, {{1,0},{2,0},{0,1},{1,1}}); addShape(5, {{0,0},{1,0},{2,0},{0,1}});
  addShape(6, {{0,0},{1,0},{2,0},{2,1}});
  unordered_map<Key, int, KH> id; vector<Key> st; vector<char> isAdv;
  vector<u64> eStart; vector<int> succ;
  auto get = [&](Key k) { auto it = id.find(k); if (it != id.end()) return it->second; int j = st.size(); id.emplace(k, j); st.push_back(k); return j; };
  get(Key{0, pack(127, {}, 7)});
  vector<u64> pl; vector<int> q; int mask, hold;
  for (size_t i = 0; i < st.size(); i++) {
    Key k = st[i]; unpack(k.m, mask, q, hold); eStart.push_back(succ.size());
    if ((int)q.size() < K + 1) { isAdv.push_back(1);   // adversary reveals next piece
      for (int p = 0; p < 7; p++) if (mask >> p & 1) { int nm = mask & ~(1 << p); if (!nm) nm = 127; auto q2 = q; q2.push_back(p); succ.push_back(get(Key{k.b, pack(nm, q2, hold)})); }
    } else { isAdv.push_back(0);
      vector<int> rest(q.begin() + 1, q.end());
      placements(k.b, q[0], pl); for (u64 nb : pl) succ.push_back(get(Key{nb, pack(mask, rest, hold)}));
      if (HOLD) {
        if (hold == 7) succ.push_back(get(Key{k.b, pack(mask, rest, q[0])}));
        else if (hold != q[0]) { placements(k.b, hold, pl); for (u64 nb : pl) succ.push_back(get(Key{nb, pack(mask, rest, q[0])})); }
      }
    }
    if (st.size() > LIMIT) { printf("%dx%d k=%d %s: too many states (>%llu)\n", W, H, K, HOLD ? "hold" : "nohold", LIMIT); return 3; }
  }
  eStart.push_back(succ.size()); size_t N = st.size();
  vector<char> alive(N, 1); bool ch = true; int sweeps = 0;
  while (ch) { ch = false; sweeps++;
    for (size_t i = 0; i < N; i++) if (alive[i]) { bool ok;
      if (isAdv[i]) { ok = true; for (u64 e = eStart[i]; e < eStart[i+1]; e++) if (!alive[succ[e]]) { ok = false; break; } }
      else { ok = false; for (u64 e = eStart[i]; e < eStart[i+1]; e++) if (alive[succ[e]]) { ok = true; break; } }
      if (!ok) { alive[i] = 0; ch = true; } } }
  printf("%dx%d k=%d %s: states=%zu -> %s\n", W, H, K, HOLD ? "hold" : "nohold", N, alive[0] ? "SURVIVES" : "LOSES");
  return alive[0] ? 0 : 1;
}
