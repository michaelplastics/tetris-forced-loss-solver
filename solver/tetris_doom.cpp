// tetris_doom.cpp - exact "forced loss" solver for Tetris in small wells.
//
// Question: given a FIXED sequence of pieces, does the player top out no matter
// where they place each piece? And what is the SHORTEST such sequence?
//
// Because the sequence is fixed and fully known, "no matter how they play" just
// means: there is no sequence of placements that survives every piece. So we
// track the frontier = the set of every board the player could be looking at
// after k pieces. The sequence is a forced loss iff that set becomes empty.
//
// Model (see README.md for discussion):
//   * Well: W columns x H rows, starts empty unless a board is given.
//   * Pieces: the 7 tetrominoes I O T S Z J L, SRS rotation states.
//   * A placement is legal iff the piece rests (on the floor or a block) with
//     all 4 cells inside the W x H well and not overlapping blocks.
//     Full rows clear after each placement.
//   * Top-out: you lose when the current piece has no legal placement.
//   * Placement modes (player strength, weakest to strongest):
//       drop  - choose rotation + column, hard drop straight down from above
//       reach - any resting spot reachable from above the well via
//               left/right/down/rotate moves (SRS states, no wall kicks;
//               spawn rotation/column is free because the sky is open)
//       any   - ANY resting position at all, reachable or not (teleporting
//               player). A loss here is a loss in every model.
//
// Build:  g++ -O2 -std=c++17 -o tetris_doom tetris_doom.cpp
// Usage:
//   tetris_doom check  W H MODE SEQ          e.g. check 6 8 any SZSZSZSZ
//   tetris_doom min    W H MODE [MAXLEN] [--first-only]
//                     shortest forcing sequence(s), BFS over frontier sets
//   tetris_doom adapt  W H MODE              adaptive adversary (picks each
//                     piece after seeing the board): min pieces to force a loss
//   tetris_doom cycle  W H MODE PATTERN      repeat PATTERN until loss or
//                     until the frontier repeats (=> survivable forever)
// Board (optional, for check): env BOARD="row_top/.../row_bottom" with
//   '#' = filled, '.' = empty, e.g. BOARD="......\n#.####" written as
//   BOARD="....../#.####".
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
typedef unsigned __int128 B;  // board bitset, bit (y*W + x), y=0 is the floor

static int W, H;
static B FULLROW, ALLMASK;
enum Mode { DROP, REACH, ANY };
static Mode mode;
static const char* PN = "IOTSZJL";

struct Shape { vector<pair<int,int>> c; };  // cells (dx,dy), dy up
static Shape shapes[7][4];
static int boxN[7];

static void initShapes() {
    const char* base[7][4] = {
        {"....", "XXXX", "....", "...."},
        {"XX", "XX", nullptr, nullptr},
        {".X.", "XXX", "...", nullptr},
        {".XX", "XX.", "...", nullptr},
        {"XX.", ".XX", "...", nullptr},
        {"X..", "XXX", "...", nullptr},
        {"..X", "XXX", "...", nullptr}};
    for (int p = 0; p < 7; p++) {
        int n = strlen(base[p][0]);
        boxN[p] = n;
        vector<string> g(n);
        for (int r = 0; r < n; r++) g[r] = base[p][r];
        for (int rot = 0; rot < 4; rot++) {
            Shape s;
            for (int r = 0; r < n; r++)
                for (int c = 0; c < n; c++)
                    if (g[r][c] == 'X') s.c.push_back({c, n - 1 - r});
            shapes[p][rot] = s;
            vector<string> ng(n, string(n, '.'));  // rotate clockwise
            for (int r = 0; r < n; r++)
                for (int c = 0; c < n; c++) ng[r][c] = g[n - 1 - c][r];
            g = ng;
        }
    }
}

static inline B bit(int x, int y) { return (B)1 << (y * W + x); }

// Piece mask at box origin (x,y); returns false if any cell is out of the
// walls/floor. Cells with y >= H are "sky": allowed only if allowSky, and they
// are not encoded in the mask (sky is always empty). skyCount reports them.
static inline bool pieceMask(int p, int rot, int x, int y, B& m, int& sky) {
    m = 0; sky = 0;
    for (auto& c : shapes[p][rot].c) {
        int cx = x + c.first, cy = y + c.second;
        if (cx < 0 || cx >= W || cy < 0) return false;
        if (cy >= H) { sky++; continue; }
        m |= bit(cx, cy);
    }
    return true;
}

static B clearLines(B b) {
    B out = 0; int dst = 0;
    for (int y = 0; y < H; y++) {
        B row = (b >> (y * W)) & FULLROW;
        if (row == FULLROW) continue;
        out |= row << (dst * W);
        dst++;
    }
    return out;
}

static inline bool fits(B board, int p, int rot, int x, int y) {
    B m; int sky;
    if (!pieceMask(p, rot, x, y, m, sky)) return false;
    return (m & board) == 0;
}

// All distinct boards after placing piece p on board (post line clear).
static void placements(B board, int p, vector<B>& out) {
    out.clear();
    int n = boxN[p];
    auto lockAt = [&](int rot, int x, int y) {
        B m; int sky;
        pieceMask(p, rot, x, y, m, sky);
        if (sky) return;  // would lock poking out of the well: not legal
        out.push_back(clearLines(board | m));
    };
    if (mode == ANY) {
        for (int rot = 0; rot < 4; rot++)
            for (int x = -n; x < W; x++)
                for (int y = -n; y < H; y++) {
                    B m; int sky;
                    if (!pieceMask(p, rot, x, y, m, sky) || sky) continue;
                    if (m & board) continue;
                    if (fits(board, p, rot, x, y - 1)) continue;  // not resting
                    out.push_back(clearLines(board | m));
                }
    } else if (mode == DROP) {
        for (int rot = 0; rot < 4; rot++)
            for (int x = -n; x < W; x++) {
                int y = H;  // start fully in the sky
                if (!fits(board, p, rot, x, y)) continue;  // off the walls
                while (fits(board, p, rot, x, y - 1)) y--;
                lockAt(rot, x, y);
            }
    } else {  // REACH: BFS over (rot,x,y), sky allowed up to box height
        int X0 = -n, Y0 = -n, NX = W + n, NY = H + 2 * n + 1;
        vector<char> seen(4 * NX * NY, 0);
        auto id = [&](int r, int x, int y) { return (r * NX + (x - X0)) * NY + (y - Y0); };
        vector<array<int,3>> q;
        for (int rot = 0; rot < 4; rot++)
            for (int x = X0; x < W; x++)
                if (fits(board, p, rot, x, H)) {
                    seen[id(rot, x, H)] = 1; q.push_back({rot, x, H});
                }
        for (size_t i = 0; i < q.size(); i++) {
            auto [r, x, y] = q[i];
            if (!fits(board, p, r, x, y - 1)) lockAt(r, x, y);
            int nb[5][3] = {{r, x - 1, y}, {r, x + 1, y}, {r, x, y - 1},
                            {(r + 1) & 3, x, y}, {(r + 3) & 3, x, y}};
            for (auto& s : nb) {
                if (s[1] < X0 || s[1] >= W || s[2] < Y0 || s[2] > H) continue;
                if (!fits(board, p, s[0], s[1], s[2])) continue;
                int k = id(s[0], s[1], s[2]);
                if (seen[k]) continue;
                seen[k] = 1; q.push_back({s[0], s[1], s[2]});
            }
        }
    }
    sort(out.begin(), out.end());
    out.erase(unique(out.begin(), out.end()), out.end());
}

// ---- placement cache (boards recur constantly) ----
struct BH { size_t operator()(const B& b) const {
    uint64_t lo = (uint64_t)b, hi = (uint64_t)(b >> 64);
    return lo * 0x9E3779B97F4A7C15ULL ^ (hi + 0x632BE59BD9B4E019ULL + (lo << 6)); } };
static unordered_map<B, array<vector<B>,7>*, BH> pcache;
static const vector<B>& succ(B b, int p) {
    auto it = pcache.find(b);
    array<vector<B>,7>* a;
    if (it == pcache.end()) {
        a = new array<vector<B>,7>();
        for (int q = 0; q < 7; q++) placements(b, q, (*a)[q]);
        pcache[b] = a;
    } else a = it->second;
    return (*a)[p];
}

typedef vector<B> Frontier;  // sorted, unique
static Frontier step(const Frontier& f, int p) {
    Frontier o;
    for (B b : f) { auto& s = succ(b, p); o.insert(o.end(), s.begin(), s.end()); }
    sort(o.begin(), o.end()); o.erase(unique(o.begin(), o.end()), o.end());
    return o;
}
struct VH { size_t operator()(const Frontier& f) const {
    size_t h = f.size(); BH bh; for (B b : f) h = h * 1000003 ^ bh(b); return h; } };

static int pidx(char c) { const char* s = strchr(PN, toupper(c)); return s ? int(s - PN) : -1; }

static string show(B b) {
    string s;
    for (int y = H - 1; y >= 0; y--) {
        s += "  |";
        for (int x = 0; x < W; x++) s += (b & bit(x, y)) ? '#' : '.';
        s += "|\n";
    }
    return s;
}

static B parseBoard(const char* s) {
    vector<string> rows; string cur;
    for (const char* c = s; ; c++) {
        if (*c == '/' || *c == '\n' || !*c) { if (!cur.empty()) rows.push_back(cur); cur.clear(); if (!*c) break; }
        else cur += *c;
    }
    B b = 0;
    for (size_t i = 0; i < rows.size(); i++) {
        int y = rows.size() - 1 - i;
        for (int x = 0; x < W && x < (int)rows[i].size(); x++) if (rows[i][x] == '#') b |= bit(x, y);
    }
    return b;
}

static int cmdCheck(const string& seq, B start) {
    Frontier f{start};
    for (size_t k = 0; k < seq.size(); k++) {
        int p = pidx(seq[k]);
        if (p < 0) { fprintf(stderr, "bad piece %c\n", seq[k]); return 2; }
        f = step(f, p);
        printf("after %2zu (%c): %zu reachable boards\n", k + 1, PN[p], f.size());
        if (f.empty()) { printf("FORCED LOSS: no placement of piece #%zu (%c) is possible on any reachable board.\n", k + 1, PN[p]); return 0; }
    }
    printf("SURVIVABLE: player can place all %zu pieces. One surviving final board:\n%s", seq.size(), show(f[0]).c_str());
    return 1;
}

// Repeat a pattern; if the frontier ever repeats, the player survives forever.
static int cmdCycle(const string& pat) {
    Frontier f{0};
    map<Frontier, long> seen;  // keyed at pattern boundaries
    for (long k = 0;; k++) {
        if (k % pat.size() == 0) {
            auto it = seen.find(f);
            if (it != seen.end()) { printf("SURVIVES FOREVER: frontier repeats (pieces %ld and %ld, %zu boards)\n", it->second, k, f.size()); return 1; }
            seen[f] = k;
        }
        f = step(f, pidx(pat[k % pat.size()]));
        if (f.empty()) { printf("FORCED LOSS after %ld pieces of repeated '%s'\n", k + 1, pat.c_str()); return 0; }
    }
}

// Shortest forcing sequence: BFS over distinct frontiers.
static int cmdMin(int maxLen, bool firstOnly) {
    struct Node { int parent; int piece; };
    vector<Node> nodes; vector<Frontier> layer, next; vector<int> layerIds, nextIds;
    unordered_set<Frontier, VH> seenAll;
    layer.push_back(Frontier{0}); nodes.push_back({-1, -1}); layerIds.push_back(0);
    seenAll.insert(layer[0]);
    auto seqOf = [&](int id, int lastPiece) {
        string s(1, PN[lastPiece]);
        while (id > 0) { s += PN[nodes[id].piece]; id = nodes[id].parent; }
        reverse(s.begin(), s.end()); return s;
    };
    for (int len = 1; len <= maxLen; len++) {
        next.clear(); nextIds.clear();
        vector<string> found;
        size_t maxF = 0;
        for (size_t i = 0; i < layer.size(); i++) {
            for (int p = 0; p < 7; p++) {
                // mirror symmetry: the first piece can be restricted to I O T S J
                if (len == 1 && (p == 4 || p == 6)) continue;
                Frontier f = step(layer[i], p);
                if (f.empty()) { found.push_back(seqOf(layerIds[i], p)); continue; }
                if (!found.empty()) continue;
                if (seenAll.count(f)) continue;  // same frontier reached by a shorter/equal prefix
                maxF = max(maxF, f.size());
                seenAll.insert(f);
                nodes.push_back({layerIds[i], p});
                next.push_back(std::move(f)); nextIds.push_back(nodes.size() - 1);
            }
            if (firstOnly && !found.empty()) break;
        }
        if (!found.empty()) {
            printf("MIN LENGTH = %d (%zu forcing sequences found with first piece in {I,O,T,S,J}; mirror S<->Z, J<->L for the rest)\n", len, found.size());
            for (size_t i = 0; i < found.size() && i < 40; i++) printf("  %s\n", found[i].c_str());
            return len;
        }
        printf("len %2d: no forcing sequence; %zu distinct frontiers (largest %zu boards), %zu boards cached\n",
               len, next.size(), maxF, pcache.size());
        fflush(stdout);
        swap(layer, next); swap(layerIds, nextIds);
        if (layer.empty()) { printf("no frontiers left\n"); return -1; }
    }
    printf("no forcing sequence up to length %d\n", maxLen);
    return -1;
}

// Adaptive adversary: it sees the board before choosing each piece.
// Exact attractor computation over all boards reachable from empty.
static int cmdAdapt() {
    vector<B> all{0}; unordered_map<B, int, BH> id{{0, 0}};
    for (size_t i = 0; i < all.size(); i++)
        for (int p = 0; p < 7; p++)
            for (B s : succ(all[i], p))
                if (!id.count(s)) { id[s] = all.size(); all.push_back(s); }
    size_t N = all.size();
    printf("%zu reachable boards\n", N);
    const int INF = INT_MAX;
    vector<int> val(N, INF);  // pieces needed to force loss from this board
    // round r: val=r if some piece p has all successors with val<=r-1 (or none)
    for (int r = 1;; r++) {
        vector<int> nv = val; bool changed = false;
        for (size_t i = 0; i < N; i++) {
            if (val[i] != INF) continue;
            for (int p = 0; p < 7; p++) {
                bool ok = true;
                for (B s : succ(all[i], p)) if (val[id[s]] > r - 1) { ok = false; break; }
                if (ok) { nv[i] = r; changed = true; break; }
            }
        }
        val = nv;
        if (val[0] != INF) {
            printf("ADAPTIVE: adversary forces a loss from the empty well in %d pieces\n", val[0]);
            // print a principal line: adversary piece, then player's longest-surviving reply
            B b = 0;
            while (true) {
                int v = val[id[b]];
                for (int p = 0; p < 7; p++) {
                    auto& s = succ(b, p); bool ok = true; int best = -1; B bb = 0;
                    for (B t : s) { int tv = val[id[t]]; if (tv > v - 1) { ok = false; break; } if (tv > best) { best = tv; bb = t; } }
                    if (!ok) continue;
                    printf("  board needs %d more; adversary plays %c%s\n%s", v, PN[p], s.empty() ? " -> no legal placement, TOP OUT" : "", show(b).c_str());
                    if (s.empty()) return v;
                    b = bb; break;
                }
            }
        }
        if (!changed) { printf("ADAPTIVE: player survives forever (adversary cannot force a loss)\n"); return -1; }
    }
}

// ---- depth-limited adaptive search, used as a sound lower bound ----
// killIn(b, r): can an adversary who SEES the board force a loss from b within
// r pieces? A fixed sequence is a special case of an adaptive adversary, so if
// killIn(b, r) is false for any board in the frontier, no fixed sequence of
// length r can finish the job: prune.
struct KB { int notWithin = 0; int within = INT_MAX; };  // value > notWithin, value <= within
static unordered_map<B, KB, BH> kmemo;
static long kcalls = 0;
static bool killIn(B b, int r) {
    KB& e = kmemo[b];
    if (r >= e.within) return true;
    if (r <= e.notWithin) return false;
    kcalls++;
    bool res = false;
    for (int p = 0; p < 7 && !res; p++) {
        const vector<B>& s = succ(b, p);
        if (s.empty()) { res = true; break; }
        if (r == 1) continue;
        bool all = true;
        // try the likely survivors first (fewest blocks)
        for (B t : s) if (!killIn(t, r - 1)) { all = false; break; }
        if (all) res = true;
    }
    KB& e2 = kmemo[b];  // rehash-safe re-lookup
    if (res) e2.within = min(e2.within, r); else e2.notWithin = max(e2.notWithin, r);
    return res;
}
static int popc(B b) { return __builtin_popcountll((uint64_t)b) + __builtin_popcountll((uint64_t)(b >> 64)); }

static unordered_map<uint64_t, int> failMemo;  // frontier hash -> largest rem proven to fail
static long dfsNodes = 0;
static int WITNESSES = 6;
static uint64_t fhash(const Frontier& f) {
    uint64_t h = 1469598103934665603ULL ^ f.size();
    for (B b : f) { h ^= (uint64_t)b; h *= 1099511628211ULL; h ^= (uint64_t)(b >> 64); h *= 1099511628211ULL; h ^= h >> 29; }
    return h;
}
static bool lbPrune(const Frontier& f, int rem) {
    // witnesses: the emptiest boards are the hardest to kill
    vector<pair<int,B>> c; c.reserve(f.size());
    for (B b : f) c.push_back({popc(b), b});
    int k = min((int)c.size(), WITNESSES);
    partial_sort(c.begin(), c.begin() + k, c.end());
    for (int i = 0; i < k; i++) if (!killIn(c[i].second, rem)) return true;
    return false;
}
static string path;
static bool dfs(const Frontier& f, int rem, bool first) {
    dfsNodes++;
    if (rem == 0) return false;
    uint64_t h = fhash(f);
    auto it = failMemo.find(h);
    if (it != failMemo.end() && it->second >= rem) return false;
    if (lbPrune(f, rem)) { failMemo[h] = max(failMemo[h], rem); return false; }
    vector<pair<size_t,int>> kids; vector<Frontier> fs(7);
    for (int p = 0; p < 7; p++) {
        if (first && (p == 4 || p == 6)) continue;  // mirror symmetry
        fs[p] = step(f, p);
        if (fs[p].empty()) { path += PN[p]; return true; }
        kids.push_back({fs[p].size(), p});
    }
    sort(kids.begin(), kids.end());
    for (auto [sz, p] : kids) {
        path += PN[p];
        if (dfs(fs[p], rem - 1, false)) return true;
        path.pop_back();
    }
    failMemo[h] = max(failMemo[h], rem);
    return false;
}
static int cmdMin2(int maxLen) {
    auto t0 = chrono::steady_clock::now();
    auto secs = [&] { return chrono::duration<double>(chrono::steady_clock::now() - t0).count(); };
    int L = 1;
    while (!killIn(0, L)) L++;  // adaptive optimum is a lower bound
    printf("adaptive adversary needs %d pieces (lower bound)  [%.1fs]\n", L, secs());
    for (; L <= maxLen; L++) {
        path.clear();
        if (dfs(Frontier{0}, L, true)) {
            printf("MIN FIXED-SEQUENCE LENGTH = %d : %s  [%.1fs, %ld dfs nodes, %zu boards cached]\n", L, path.c_str(), secs(), dfsNodes, pcache.size());
            return L;
        }
        printf("no forcing sequence of length %d  [%.1fs, %ld dfs nodes, %zu boards cached]\n", L, secs(), dfsNodes, pcache.size());
        fflush(stdout);
    }
    return -1;
}

int main(int argc, char** argv) {
    if (argc < 5) { fprintf(stderr, "see header comment for usage\n"); return 2; }
    string cmd = argv[1]; W = atoi(argv[2]); H = atoi(argv[3]);
    string m = argv[4];
    mode = m == "drop" ? DROP : m == "reach" ? REACH : ANY;
    if (W * H > 128 || W < 4) { fprintf(stderr, "need W>=4 and W*H<=128\n"); return 2; }
    FULLROW = ((B)1 << W) - 1;
    initShapes();
    if (cmd == "check") { const char* bs = getenv("BOARD"); return cmdCheck(argv[5], bs ? parseBoard(bs) : 0); }
    if (cmd == "cycle") return cmdCycle(argv[5]) < 0;
    if (cmd == "min") {
        int ml = argc > 5 ? atoi(argv[5]) : 60; bool fo = argc > 6 && string(argv[6]) == "--first-only";
        return cmdMin(ml, fo) < 0;
    }
    if (cmd == "adapt") return cmdAdapt() < 0;
    if (cmd == "min2") { if (getenv("WITNESSES")) WITNESSES = atoi(getenv("WITNESSES")); return cmdMin2(argc > 5 ? atoi(argv[5]) : 60) < 0; }
    if (cmd == "adapt2") {  // adaptive optimum via depth-limited search (no full enumeration)
        int maxL = argc > 5 ? atoi(argv[5]) : 40;
        for (int L = 1; L <= maxL; L++) { if (killIn(0, L)) { printf("ADAPTIVE (depth-limited): %d pieces\n", L); return 0; } printf("not within %d (%zu boards)\n", L, pcache.size()); fflush(stdout); }
        return 1;
    }
    fprintf(stderr, "unknown command\n"); return 2;
}
