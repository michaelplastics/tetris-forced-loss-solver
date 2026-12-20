// Count surviving placement sequences (exact, big integers) for the 435-piece
// S/Z sequence of Gehnen et al. on a 10x20 well, hard-drop model:
// choose orientation + column, drop straight down, any cell above row 20 loses,
// full rows clear. Two placements are different if they put the piece in
// different cells (orientation, column).
//
// usage: count435 <restrict> <start> [startWaves]
//   restrict = pieces at the start for which the player is restricted to
//              upright pieces in even columns ("lanes"), 0 = no restriction
//   start    = piece index to start from (0 = empty board, or k waves board)
//   startWaves = waves on the start board (needed if start > 0)
// prints, per piece, #boards, total #ways so far, and at the end the total
// number of surviving lines and of distinct final boards.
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
const int W = 10, H = 20;
typedef array<uint16_t, H> Board; // row 0 = bottom
struct BH { size_t operator()(const Board& b) const { size_t h = 1469598103934665603ull; for (auto r : b) { h ^= r; h *= 1099511628211ull; } return h; } };

struct Big { vector<uint64_t> d; // little endian
  void add(const Big& o) { if (d.size() < o.d.size()) d.resize(o.d.size(), 0); unsigned __int128 c = 0;
    for (size_t i = 0; i < d.size(); i++) { c += (unsigned __int128)d[i] + (i < o.d.size() ? o.d[i] : 0); d[i] = (uint64_t)c; c >>= 64; }
    if (c) d.push_back((uint64_t)c); }
  string str() const { vector<uint32_t> a; // base 1e9 conversion
    vector<uint64_t> x = d; string s; while (!x.empty() && x.back() == 0) x.pop_back(); if (x.empty()) return "0";
    while (!x.empty()) { unsigned __int128 r = 0; for (int i = (int)x.size() - 1; i >= 0; i--) { unsigned __int128 cur = (r << 64) | x[i]; x[i] = (uint64_t)(cur / 1000000000); r = cur % 1000000000; }
      a.push_back((uint32_t)r); while (!x.empty() && x.back() == 0) x.pop_back(); }
    s = to_string(a.back()); for (int i = (int)a.size() - 2; i >= 0; i--) { char buf[16]; snprintf(buf, 16, "%09u", a[i]); s += buf; } return s; }
};

// orientations: list of cells (x,y), normalized
vector<vector<pair<int,int>>> ORS[2]; // 0=S 1=Z
void mk() {
  vector<pair<int,int>> S = {{0,0},{1,0},{1,1},{2,1}}, Z = {{1,0},{2,0},{0,1},{1,1}};
  for (int p = 0; p < 2; p++) { auto c = p ? Z : S;
    for (int r = 0; r < 4; r++) { int mx = 99, my = 99; for (auto [x,y] : c) mx = min(mx,x), my = min(my,y);
      vector<pair<int,int>> o; for (auto [x,y] : c) o.push_back({x-mx,y-my}); sort(o.begin(), o.end());
      if (find(ORS[p].begin(), ORS[p].end(), o) == ORS[p].end()) ORS[p].push_back(o);
      for (auto& [x,y] : c) { int t = x; x = y; y = -t; } } }
}
bool drop(const Board& b, int p, int oi, int x, Board& out) {
  auto& o = ORS[p][oi]; int w = 0; for (auto [a,c] : o) w = max(w, a+1);
  if (x < 0 || x + w > W) return false;
  int y = H + 4; // lowest y such that piece at y collides-free and y-1 collides or y==0
  auto fits = [&](int yy) { for (auto [a,c] : o) { int r = c + yy; if (r < H && (b[r] >> (a+x) & 1)) return false; } return true; };
  while (y > 0 && fits(y-1)) y--;
  Board nb = b; for (auto [a,c] : o) { int r = c + y; if (r >= H) return false; nb[r] |= 1 << (a+x); }
  int k = 0; for (int r = 0; r < H; r++) if (nb[r] != (1<<W)-1) out[k++] = nb[r]; while (k < H) out[k++] = 0;
  return true;
}
bool upright(int p, int oi) { int w = 0; for (auto [a,c] : ORS[p][oi]) w = max(w, a+1); return w == 2; }
Board waves(int k) { Board b{}; for (int i = 0; i < k; i++) { // wave i occupies rows 2i (lower), 2i+1 (upper) from bottom
    uint16_t lo = 0, hi = 0; for (int x = 0; x < W; x++) { bool lower = (i % 2 == 0) ? (x % 2 == 1) : (x % 2 == 0); if (lower) lo |= 1<<x; else hi |= 1<<x; }
    b[2*i] = lo; b[2*i+1] = hi; } return b; }

int main(int argc, char** argv) {
  mk();
  int restrict_ = atoi(argv[1]), start = atoi(argv[2]), sw = argc > 3 ? atoi(argv[3]) : 0;
  vector<pair<int,int>> SEQ = {{0,40},{1,70},{0,65},{1,65},{0,60},{1,55},{0,30},{1,30},{0,15},{1,5}};
  int extra = getenv("EXTRA") ? atoi(getenv("EXTRA")) : 0; // append extra Z pieces
  vector<int> seq; for (auto [p,n] : SEQ) for (int i = 0; i < n; i++) seq.push_back(p);
  for (int i = 0; i < extra; i++) seq.push_back(1);
  unordered_map<Board, Big, BH> cur; Big one; one.d = {1}; cur[waves(sw)] = one;
  int report = getenv("REPORT") ? atoi(getenv("REPORT")) : -1;
  for (int i = start; i < (int)seq.size(); i++) {
    int p = seq[i]; unordered_map<Board, Big, BH> nx; nx.reserve(cur.size() * 4);
    for (auto& [b, c] : cur) for (int oi = 0; oi < (int)ORS[p].size(); oi++) {
      if (i < restrict_ && !upright(p, oi)) continue;
      for (int x = 0; x < W; x++) { if (i < restrict_ && x % 2) continue; Board nb; if (drop(b, p, oi, x, nb)) nx[nb].add(c); } }
    cur.swap(nx);
    Big tot; for (auto& [b,c] : cur) tot.add(c);
    if (i + 1 == report || i + 1 == (int)seq.size() || (i+1) % 5 == 0 || cur.size() < 50)
      fprintf(stderr, "after piece %d (%c): %zu boards, ways=%s\n", i+1, "SZ"[p], cur.size(), tot.str().c_str());
    if (i + 1 == report) { auto w = waves(report == 385 ? 7 : report == 415 ? 8 : 0); auto it = cur.find(w);
      fprintf(stderr, "  ways to the %d-wave board: %s\n", report==385?7:8, it == cur.end() ? "0" : it->second.str().c_str()); }
    if (cur.empty()) { printf("FORCED LOSS at piece %d\n", i+1); return 0; }
  }
  Big tot; for (auto& [b,c] : cur) tot.add(c);
  printf("SURVIVING LINES: %s\nDISTINCT FINAL BOARDS: %zu\n", tot.str().c_str(), cur.size());
}
