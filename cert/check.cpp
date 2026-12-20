// check.cpp: independent checker for lgfp survival certificates on a real 10x20 well.
// Written separately from lgfp.cpp: hand-listed rotation states, a cell-by-cell falling
// simulation on a 20-row grid, and its own line clearing.
// A certificate is a list of (position, chosen move). It is valid when
//   1. every opening position (empty well, empty hold, any first K+1 pieces of a bag) is listed;
//   2. each listed move is legal: hard-dropping the current piece (or the held piece, or
//      storing into an empty hold) in some rotation and column yields exactly the stated board,
//      with all four cells inside the 20-row well;
//   3. every position the 7-bag can deal next after that move is listed.
// Then the player survives every 7-bag sequence forever (hard drop only, k previews).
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
const int W = 10, H = 20;
// rotation states as 4x4 strings, all of them (duplicates harmless)
const char* ROT[7][4] = {
 {"....####........", "..#...#...#...#.", "........####....", ".#...#...#...#.."},          // I
 {".##..##.........", ".##..##.........", ".##..##.........", ".##..##........."},          // O
 {".#..###.........", ".#...##..#......", "....###..#......", ".#..##...#......"},          // T
 {".##.##..........", ".#...##...#.....", ".....##.##......", "#...##...#......"},          // S
 {"##...##.........", "..#..##..#......", "....##...##.....", ".#..##..#......."},          // Z
 {"#...###.........", ".##..#...#......", "....###...#.....", ".#...#..##......"},          // J
 {"..#.###.........", ".#...#...##.....", "....###.#.......", "##...#...#......"}};         // L
typedef array<uint16_t, H> Grid;
Grid fromKey(u64 lo, u64 hi) { Grid g{}; for (int y = 0; y < 12; y++) g[y] = y < 6 ? (lo >> (10 * y)) & 1023 : (hi >> (10 * (y - 6))) & 1023; return g; }
bool fits(const Grid& g, int p, int r, int x, int y) { // (x,y) = position of the 4x4 box's top-left, y counts rows from the bottom
  for (int i = 0; i < 16; i++) if (ROT[p][r][i] == '#') { int cx = x + i % 4, cy = y - i / 4;
    if (cx < 0 || cx >= W || cy < 0) return false; if (cy < H && (g[cy] >> cx & 1)) return false; }
  return true; }
// all boards reachable by hard drop: piece enters above the well, falls straight down
vector<Grid> drops(const Grid& g, int p) {
  vector<Grid> out;
  for (int r = 0; r < 4; r++) for (int x = -3; x < W; x++) {
    int y = H + 3; if (!fits(g, p, r, x, y)) continue;
    while (fits(g, p, r, x, y - 1)) y--;
    Grid n = g; bool inside = true;
    for (int i = 0; i < 16; i++) if (ROT[p][r][i] == '#') { int cx = x + i % 4, cy = y - i / 4; if (cy >= H) inside = false; else n[cy] |= 1 << cx; }
    if (!inside) continue;
    Grid c{}; int k = 0; for (int yy = 0; yy < H; yy++) if (n[yy] != 1023) c[k++] = n[yy];
    out.push_back(c); }
  return out; }
int main(int argc, char** argv) {
  FILE* f = fopen(argc > 1 ? argv[1] : "cert.bin", "rb"); int hdr[4]; if (fread(hdr, sizeof hdr, 1, f) != 1) return 2;
  int K = hdr[0]; bool HOLD = hdr[1];
  vector<array<u64,6>> recs; array<u64,6> r; while (fread(r.data(), sizeof(u64), 6, f) == 6) recs.push_back(r);
  auto keyOf = [](const Grid& g, uint32_t m) { string s((char*)g.data(), sizeof(Grid)); s.append((char*)&m, 4); return s; };
  unordered_set<string> have; for (auto& x : recs) have.insert(keyOf(fromKey(x[0], x[1]), (uint32_t)x[2]));
  size_t bad = 0, missing = 0, maxh = 0;
  auto pack = [&](int mask, int hold, const vector<int>& q) { uint32_t m = mask | hold << 7; for (int i = 0; i <= K; i++) m |= (uint32_t)q[i] << (10 + 3 * i); return m; };
  // 1. openings
  function<void(int, vector<int>&)> deal = [&](int mask, vector<int>& q) {
    if ((int)q.size() == K + 1) { if (!have.count(keyOf(Grid{}, pack(mask, 7, q)))) missing++; return; }
    for (int p = 0; p < 7; p++) if (mask >> p & 1) { int nm = mask & ~(1 << p); if (!nm) nm = 127; q.push_back(p); deal(nm, q); q.pop_back(); } };
  vector<int> t; deal(127, t);
  for (auto& x : recs) {
    Grid g = fromKey(x[0], x[1]); uint32_t m = x[2]; int mask = m & 127, hold = (m >> 7) & 7; vector<int> q(K + 1);
    for (int i = 0; i <= K; i++) q[i] = (m >> (10 + 3 * i)) & 7;
    Grid after = fromKey(x[3], x[4]); int nhold = x[5];
    // 2. legality
    bool legal = false;
    if (nhold == hold) { for (auto& d : drops(g, q[0])) if (d == after) legal = true; }
    else if (HOLD && nhold == q[0]) {
      if (hold == 7) legal = (after == g);
      else for (auto& d : drops(g, hold)) if (d == after) legal = true; }
    if (!legal) bad++;
    for (int y = 0; y < H; y++) if (after[y]) maxh = max(maxh, (size_t)y + 1);
    // 3. closure under every deal
    vector<int> nq(q.begin() + 1, q.end()); nq.push_back(0);
    for (int p = 0; p < 7; p++) if (mask >> p & 1) { int nm = mask & ~(1 << p); if (!nm) nm = 127; nq[K] = p;
      if (!have.count(keyOf(after, pack(nm, nhold, nq)))) missing++; } }
  printf("certificate: K=%d %s, %zu positions, max stack height %zu, illegal moves %zu, missing positions %zu -> %s\n",
    K, HOLD ? "hold" : "no hold", recs.size(), maxh, bad, missing, (bad == 0 && missing == 0 && !recs.empty()) ? "VALID" : "INVALID");
  return bad || missing;
}
