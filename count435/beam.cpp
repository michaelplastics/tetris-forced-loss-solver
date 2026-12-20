// Beam search for long survival on S/Z sequences, 10x20, hard-drop model
// (same rules as count435.cpp / sim435.py). Finds an explicit line; any line it
// prints is a genuine survival proof (re-verified by replay at the end).
// usage: beam <seq-string e.g. from python> <beamwidth> [outfile]
// Sequence string over {S,Z}. Prints how far the best line got.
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
typedef array<uint16_t, H> Board;
struct BH { size_t operator()(const Board& b) const { size_t h = 1469598103934665603ull; for (auto r : b) { h ^= r; h *= 1099511628211ull; } return h; } };
vector<vector<pair<int,int>>> ORS[2];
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
  auto fits = [&](int yy) { for (auto [a,c] : o) { int r = c + yy; if (r < H && (b[r] >> (a+x) & 1)) return false; } return true; };
  int y = H + 4; while (y > 0 && fits(y-1)) y--;
  Board nb = b; for (auto [a,c] : o) { int r = c + y; if (r >= H) return false; nb[r] |= 1 << (a+x); }
  int k = 0; for (int r = 0; r < H; r++) if (nb[r] != (1<<W)-1) out[k++] = nb[r]; while (k < H) out[k++] = 0;
  return true;
}
double WH, WHOLE, WBUMP, WMAX, WCELLS;
double score(const Board& b) { // lower is better
  int h[W]; for (int x = 0; x < W; x++) { h[x] = 0; for (int r = H-1; r >= 0; r--) if (b[r] >> x & 1) { h[x] = r+1; break; } }
  int holes = 0, cells = 0; for (int x = 0; x < W; x++) for (int r = 0; r < h[x]; r++) { if (!(b[r] >> x & 1)) holes++; else cells++; }
  int agg = 0, mx = 0, bump = 0; for (int x = 0; x < W; x++) { agg += h[x]; mx = max(mx, h[x]); if (x) bump += abs(h[x]-h[x-1]); }
  return WH*agg + WHOLE*holes + WBUMP*bump + WMAX*mx*mx + WCELLS*cells;
}
int main(int argc, char** argv) {
  mk(); string seq = argv[1]; size_t B = atol(argv[2]);
  WH = getenv("WH") ? atof(getenv("WH")) : 1; WHOLE = getenv("WHOLE") ? atof(getenv("WHOLE")) : 0.5;
  WBUMP = getenv("WBUMP") ? atof(getenv("WBUMP")) : 0.3; WMAX = getenv("WMAX") ? atof(getenv("WMAX")) : 0.2;
  WCELLS = getenv("WCELLS") ? atof(getenv("WCELLS")) : 0;
  unsigned seed = getenv("SEED") ? atoi(getenv("SEED")) : 1; mt19937 rng(seed);
  Board b0{}; int sw = getenv("START_WAVES") ? atoi(getenv("START_WAVES")) : 0;
  for (int i = 0; i < sw; i++) { uint16_t lo = 0, hi = 0; for (int x = 0; x < W; x++) { bool lower = (i % 2 == 0) ? (x % 2 == 1) : (x % 2 == 0); if (lower) lo |= 1<<x; else hi |= 1<<x; } b0[2*i] = lo; b0[2*i+1] = hi; }
  vector<Board> cur = {b0};
  vector<vector<uint64_t>> par; // per layer: parent idx<<8 | oi<<4 | x
  for (size_t i = 0; i < seq.size(); i++) {
    int p = seq[i] == 'Z';
    unordered_map<Board, uint64_t, BH> seen; seen.reserve(cur.size()*8);
    vector<Board> nx; vector<uint64_t> np;
    for (size_t j = 0; j < cur.size(); j++) for (int oi = 0; oi < (int)ORS[p].size(); oi++) for (int x = 0; x < W; x++) {
      Board nb; if (!drop(cur[j], p, oi, x, nb)) continue;
      if (seen.emplace(nb, nx.size()).second) { nx.push_back(nb); np.push_back(j << 8 | oi << 4 | x); } }
    if (nx.empty()) { printf("best line survives %zu pieces, dies on piece %zu (%c)\n", i, i+1, seq[i]);
      // reconstruct a line of length i from cur[0]
      vector<uint64_t> mv; size_t idx = 0; for (int k = (int)i-1; k >= 0; k--) { mv.push_back(par[k][idx]); idx = par[k][idx] >> 8; }
      reverse(mv.begin(), mv.end());
      Board b = b0; for (size_t k = 0; k < mv.size(); k++) { Board nb; if (!drop(b, seq[k]=='Z', mv[k]>>4&15, mv[k]&15, nb)) { printf("REPLAY FAIL at %zu\n", k); return 1; } b = nb; }
      printf("REPLAY OK (%zu pieces)\n", mv.size());
      if (argc > 3) { FILE* f = fopen(argv[3], "w"); for (size_t k = 0; k < mv.size(); k++) fprintf(f, "%c %d %d\n", seq[k], int(mv[k]>>4&15), int(mv[k]&15)); fclose(f); }
      for (int r = H-1; r >= 0; r--) { printf("|"); for (int x = 0; x < W; x++) printf("%c", b[r]>>x&1 ? '#' : '.'); printf("|\n"); }
      return 0; }
    if (nx.size() > B) {
      vector<pair<double,uint32_t>> sc(nx.size()); uniform_real_distribution<double> U(0, 1e-3);
      for (size_t j = 0; j < nx.size(); j++) sc[j] = {score(nx[j]) + U(rng), (uint32_t)j};
      nth_element(sc.begin(), sc.begin() + B, sc.end()); sc.resize(B);
      vector<Board> nx2; vector<uint64_t> np2; for (auto& [s, j] : sc) { nx2.push_back(nx[j]); np2.push_back(np[j]); }
      nx.swap(nx2); np.swap(np2);
    }
    cur.swap(nx); par.push_back(np);
    if ((i+1) % 25 == 0 || i+1 >= 380) { double best = 1e18; for (auto& b : cur) best = min(best, score(b)); fprintf(stderr, "piece %zu: %zu boards, best score %.1f\n", i+1, cur.size(), best); }
  }
  printf("survived the whole sequence (%zu pieces)\n", seq.size());
}
