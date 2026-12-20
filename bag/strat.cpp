// strat.cpp: closure proof for a fixed heuristic player.
// The player uses one deterministic rule (score each hard-drop placement, take the best).
// We enumerate every state reachable when the adversary may send any allowed piece
// (alphabet, or the 7-bag rule) and the player follows the rule. If that set is finite
// and no state in it has a piece with zero legal placements, the rule survives forever
// against every allowed sequence: a machine-checked survival proof (drop-only model).
// If it fails, we print the piece sequence that kills this rule: a candidate kill
// to re-check with the exact solver (doom2 check).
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
int W, H; const char* PN = "IOTSZJL";
typedef array<uint16_t, 24> B;
vector<vector<array<int,8>>> shapes(7);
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
double wH = 1, wHole = 8, wBump = 1, wMax = 2, wWell = 0.5;
double score(const B& b, int cleared) {
  int ht[16]; int holes = 0, agg = 0, mx = 0, bump = 0, wells = 0;
  for (int x = 0; x < W; x++) { ht[x] = 0; for (int y = H - 1; y >= 0; y--) if (b[y] >> x & 1) { ht[x] = y + 1; break; }
    for (int y = 0; y < ht[x]; y++) if (!(b[y] >> x & 1)) holes++; agg += ht[x]; mx = max(mx, ht[x]); }
  for (int x = 0; x + 1 < W; x++) bump += abs(ht[x] - ht[x+1]);
  for (int x = 0; x < W; x++) { int l = x ? ht[x-1] : 99, r = x + 1 < W ? ht[x+1] : 99; int d = min(l, r) - ht[x]; if (d > 2) wells += d - 2; }
  return wH * agg + wHole * holes + wBump * bump + wMax * mx * mx / 4.0 + wWell * wells - 3.0 * cleared;
}
bool best(const B& b, int p, B& out) {
  int ht[16]; for (int x = 0; x < W; x++) { ht[x] = 0; for (int y = H - 1; y >= 0; y--) if (b[y] >> x & 1) { ht[x] = y + 1; break; } }
  double bs = 1e18; bool found = false;
  for (auto& s : shapes[p]) { int sw = 0; for (int i = 0; i < 4; i++) sw = max(sw, s[2*i]);
    for (int x0 = 0; x0 + sw < W; x0++) { int y0 = 0;
      for (int i = 0; i < 4; i++) y0 = max(y0, ht[x0 + s[2*i]] - s[2*i+1]);
      bool ok = true; B nb = b;
      for (int i = 0; i < 4; i++) { int y = y0 + s[2*i+1]; if (y >= H) { ok = false; break; } nb[y] |= 1 << (x0 + s[2*i]); }
      if (!ok) continue;
      B r{}; int k = 0, cl = 0; for (int y = 0; y < H; y++) { if (nb[y] == (1 << W) - 1) cl++; else r[k++] = nb[y]; }
      double sc = score(r, cl);
      if (sc < bs) { bs = sc; out = r; found = true; } } }
  return found;
}
struct Key { B b; int m; bool operator==(const Key& o) const { return m == o.m && b == o.b; } };
struct KH { size_t operator()(const Key& k) const { size_t h = k.m; for (int i = 0; i < H; i++) h = h * 0x100000001B3ULL ^ k.b[i]; return h; } };
int main(int argc, char** argv) {
  W = atoi(argv[1]); H = atoi(argv[2]); string mode = argv[3];
  if (argc > 4) sscanf(argv[4], "%lf,%lf,%lf,%lf,%lf", &wH, &wHole, &wBump, &wMax, &wWell);
  addShape(0, {{0,0},{1,0},{2,0},{3,0}}); addShape(1, {{0,0},{1,0},{0,1},{1,1}});
  addShape(2, {{0,0},{1,0},{2,0},{1,1}}); addShape(3, {{0,0},{1,0},{1,1},{2,1}});
  addShape(4, {{1,0},{2,0},{0,1},{1,1}}); addShape(5, {{0,0},{1,0},{2,0},{0,1}});
  addShape(6, {{0,0},{1,0},{2,0},{2,1}});
  bool bag = mode == "bag"; int alpha = 0;
  if (!bag) for (char c : mode) { const char* q = strchr(PN, c); if (q) alpha |= 1 << (q - PN); }
  unordered_map<Key, pair<int,char>, KH> par; vector<Key> st; // parent index + piece
  Key s0{B{}, bag ? 127 : 0}; par[s0] = {-1, 0}; st.push_back(s0);
  int maxh = 0;
  for (size_t i = 0; i < st.size(); i++) {
    Key k = st[i]; int am = bag ? k.m : alpha;
    for (int p = 0; p < 7; p++) if (am >> p & 1) {
      B nb; if (!best(k.b, p, nb)) {
        string seq; seq += PN[p]; int j = i; while (par[st[j]].first >= 0) { seq += par[st[j]].second; j = par[st[j]].first; }
        reverse(seq.begin(), seq.end());
        printf("%dx%d %s: heuristic player DIES after %zu states; kill vs this player (len %zu): %s\n", W, H, mode.c_str(), st.size(), seq.size(), seq.c_str());
        return 1; }
      int nm = 0; if (bag) { nm = k.m & ~(1 << p); if (!nm) nm = 127; }
      Key nk{nb, nm}; if (!par.count(nk)) { par[nk] = {(int)i, PN[p]}; st.push_back(nk);
        for (int y = 0; y < H; y++) if (nb[y]) maxh = max(maxh, y + 1); }
    }
    if (st.size() > 30000000) { printf("too many states\n"); return 3; }
  }
  printf("%dx%d %s: CLOSED, %zu states, max stack height %d -> survives forever (drop model)\n", W, H, mode.c_str(), st.size(), maxh);
}
