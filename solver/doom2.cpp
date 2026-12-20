// doom2.cpp - forced-loss Tetris solver, v2: scales the engine to 10x20 and
// adds sound "combination" pruning. See README.md for the model and the
// soundness arguments for each pruning rule.
//
// Board: one uint16_t bitmask per row (bit x = column x), so W <= 16, H <= 24.
// Modes (player strength): drop < reach < any. Same rules as tetris_doom.cpp.
//
// Commands
//   check  W H MODE SEQ            exact frontier (small wells) + survival witness
//   witness W H MODE SEQ [BEAM]    beam search for ONE surviving line (proves survival only)
//   lb     W H MODE [MAXR] [SECS] [THREADS]
//                                  provable lower bound on the shortest kill: proves an
//                                  adversary that even SEES the board cannot force a loss
//                                  within r pieces, for r = 1, 2, ...
//   min    W H MODE [MAXLEN] [THREADS]
//                                  exact shortest fixed kill sequence (small/mid wells)
//   cycle  W H MODE PATTERN        repeat PATTERN: loss, or proven survivable forever
//   band   W H MODE h [THREADS]    exact adaptive game on all boards of height <= h,
//                                  certificate at the band edge: sound lower bound
//   sky    W H MODE [MAXR] [SECS]  full-width skyline (no-clear) game search
//   hf     W H MODE hcap [THREADS] hole-free skyline game WITH line clears, band <= hcap
//
// Build (Linux):        g++ -O3 -march=native -std=c++17 -pthread -o doom2 doom2.cpp
// Build (Apple silicon): clang++ -O3 -mcpu=native -std=c++17 -o doom2 doom2.cpp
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

static int W, H;
static uint16_t FULL;
enum Mode { DROP, REACH, ANY };
static Mode mode;
static const char* PN = "IOTSZJL";

struct Board {
    array<uint16_t, 24> r{};
    bool operator==(const Board& o) const { return r == o.r; }
    bool operator<(const Board& o) const { return r < o.r; }
};
struct BoardHash {
    size_t operator()(const Board& b) const {
        const uint64_t* w = reinterpret_cast<const uint64_t*>(b.r.data());
        uint64_t h = 0x9E3779B97F4A7C15ULL;
        for (int i = 0; i < 6; i++) { h ^= w[i]; h *= 0xBF58476D1CE4E5B9ULL; h ^= h >> 31; }
        return h;
    }
};

// ---------------- pieces (SRS states, box coordinates, y up) ----------------
struct Orient {          // one rotation state, normalized
    int w, h;            // footprint
    int offx, offy;      // footprint origin relative to the SRS box origin
    uint16_t m[4];       // row masks bottom..top
    int bot[4];          // lowest filled row per footprint column
};
static Orient OR[7][4];
static int boxN[7];
static void initPieces() {
    const char* base[7][4] = {{"....", "XXXX", "....", "...."}, {"XX", "XX"}, {".X.", "XXX", "..."},
                              {".XX", "XX.", "..."}, {"XX.", ".XX", "..."}, {"X..", "XXX", "..."}, {"..X", "XXX", "..."}};
    for (int p = 0; p < 7; p++) {
        int n = strlen(base[p][0]); boxN[p] = n;
        vector<string> g(n); for (int i = 0; i < n; i++) g[i] = base[p][i];
        for (int rot = 0; rot < 4; rot++) {
            vector<pair<int,int>> c;
            for (int r = 0; r < n; r++) for (int x = 0; x < n; x++) if (g[r][x] == 'X') c.push_back({x, n - 1 - r});
            int mx = 99, my = 99, Mx = -1, My = -1;
            for (auto& q : c) { mx = min(mx, q.first); my = min(my, q.second); Mx = max(Mx, q.first); My = max(My, q.second); }
            Orient o{}; o.w = Mx - mx + 1; o.h = My - my + 1; o.offx = mx; o.offy = my;
            for (int i = 0; i < 4; i++) { o.m[i] = 0; o.bot[i] = 99; }
            for (auto& q : c) { o.m[q.second - my] |= 1 << (q.first - mx); o.bot[q.first - mx] = min(o.bot[q.first - mx], q.second - my); }
            OR[p][rot] = o;
            vector<string> ng(n, string(n, '.'));
            for (int r = 0; r < n; r++) for (int x = 0; x < n; x++) ng[r][x] = g[n - 1 - x][r];
            g = ng;
        }
    }
}

// footprint (x,y) = lower-left of the piece's own bounding box
static inline bool fitsFP(const Board& b, const Orient& o, int x, int y) {
    if (x < 0 || x + o.w > W || y < 0) return false;
    for (int k = 0; k < o.h; k++) {
        int yy = y + k; if (yy >= H) break;  // sky is empty
        if (b.r[yy] & (o.m[k] << x)) return false;
    }
    return true;
}
static inline void heights(const Board& b, int* h) {
    for (int x = 0; x < W; x++) h[x] = 0;
    for (int y = H - 1; y >= 0; y--) {
        uint16_t row = b.r[y];
        while (row) { int x = __builtin_ctz(row); row &= row - 1; if (!h[x]) h[x] = y + 1; }
    }
}
static inline bool lockFP(const Board& b, const Orient& o, int x, int y, Board& out) {
    if (y + o.h > H) return false;  // pokes out of the well: illegal
    out = b;
    for (int k = 0; k < o.h; k++) out.r[y + k] |= o.m[k] << x;
    int lo = y, hi = y + o.h, dst = lo;
    for (int src = lo; src < H; src++) {
        if (src < hi && out.r[src] == FULL) continue;
        out.r[dst++] = out.r[src];
    }
    for (; dst < H; dst++) out.r[dst] = 0;
    return true;
}

static void placements(const Board& b, int p, vector<Board>& out) {
    out.clear();
    Board nb;
    int nrot = (p == 1) ? 1 : 4;
    if (mode == DROP || mode == ANY) {
        int hh[16]; heights(b, hh);
        for (int rot = 0; rot < nrot; rot++) {
            const Orient& o = OR[p][rot];
            if (mode == DROP) {
                for (int x = 0; x + o.w <= W; x++) {
                    int y = 0;
                    for (int c = 0; c < o.w; c++) y = max(y, hh[x + c] - o.bot[c]);
                    if (lockFP(b, o, x, y, nb)) out.push_back(nb);
                }
            } else {
                for (int x = 0; x + o.w <= W; x++)
                    for (int y = 0; y + o.h <= H; y++)
                        if (fitsFP(b, o, x, y) && (y == 0 || !fitsFP(b, o, x, y - 1)))
                            if (lockFP(b, o, x, y, nb)) out.push_back(nb);
            }
        }
    } else {  // REACH: BFS over SRS box positions, free spawn in the sky, no kicks
        int n = boxN[p], X0 = -n, Y0 = -n, NX = W + n, NY = H + 2 * n + 1;
        vector<char> seen(4 * NX * NY, 0);
        auto id = [&](int r, int x, int y) { return (r * NX + (x - X0)) * NY + (y - Y0); };
        auto fitsBox = [&](int r, int x, int y) { const Orient& o = OR[p][r]; return fitsFP(b, o, x + o.offx, y + o.offy); };
        vector<array<int,3>> q;
        for (int r = 0; r < 4; r++) for (int x = X0; x < W; x++)
            if (fitsBox(r, x, H)) { seen[id(r, x, H)] = 1; q.push_back({r, x, H}); }
        for (size_t i = 0; i < q.size(); i++) {
            auto [r, x, y] = q[i];
            if (!fitsBox(r, x, y - 1)) { const Orient& o = OR[p][r]; if (lockFP(b, o, x + o.offx, y + o.offy, nb)) out.push_back(nb); }
            int nbs[5][3] = {{r, x - 1, y}, {r, x + 1, y}, {r, x, y - 1}, {(r + 1) & 3, x, y}, {(r + 3) & 3, x, y}};
            for (auto& s : nbs) {
                if (s[1] < X0 || s[1] >= W || s[2] < Y0 || s[2] > H) continue;
                if (!fitsBox(s[0], s[1], s[2])) continue;
                int k = id(s[0], s[1], s[2]); if (seen[k]) continue;
                seen[k] = 1; q.push_back({s[0], s[1], s[2]});
            }
        }
    }
    sort(out.begin(), out.end()); out.erase(unique(out.begin(), out.end()), out.end());
}

// ---------------- certificate: lane capacity (sound in all modes) ----------------
// Split the columns into contiguous lanes. Any piece dropped inside a lane of
// width >= 4 raises that lane's top by at most 2 (I flat = 1, others flat = 2);
// in a lane of width 2 or 3 by at most 4 (I upright; others 3). Clears never
// raise a lane's top. So a lane with top t can absorb floor((H - t)/cost)
// arbitrary pieces, and the board survives ANY sequence of length <= cap(b).
static int laneCost(int w) { return w >= 4 ? 2 : (w >= 2 ? 4 : 0); }
static int cap(const Board& b) {
    int hh[16]; heights(b, hh);
    int best[17]; best[0] = 0;
    for (int e = 1; e <= W; e++) {
        best[e] = best[e - 1];  // column e-1 unused
        int top = 0;
        for (int s = e - 1; s >= 0 && e - s <= 6; s--) {
            top = max(top, hh[s]);
            int c = laneCost(e - s); if (!c) continue;
            best[e] = max(best[e], best[s] + (H - top) / c);
        }
    }
    return best[W];
}
// ---- stronger certificate: exact "skyline game" values per lane ----
// Skyline game: state = column heights only, pieces are hard-dropped, and line
// clears are IGNORED. If the player hard-drops each piece at the same rotation
// and column in the real game, the real heights stay <= the skyline-game heights
// (landing height is monotone in heights, and clears only lower heights). So
// surviving r pieces in the skyline game implies surviving them for real, in
// every mode. Lanes are solved exactly; playing lanes one after another gives
// cap2 = sum of lane values.
static vector<int8_t> LV[7];  // LV[w][encoded heights] = pieces survivable
static int laneVal(int w, const int* h);
static int laneEnc(int w, const int* h) { int k = 0; for (int i = 0; i < w; i++) k = k * (H + 1) + h[i]; return k; }
static int laneVal(int w, const int* h) {
    int8_t& v = LV[w][laneEnc(w, h)];
    if (v >= 0) return v;
    int worst = 127;
    for (int p = 0; p < 7 && worst > 0; p++) {
        int best = -1;
        for (int rot = 0; rot < (p == 1 ? 1 : 4); rot++) {
            const Orient& o = OR[p][rot];
            for (int x = 0; x + o.w <= w; x++) {
                int y = 0; for (int c = 0; c < o.w; c++) y = max(y, h[x + c] - o.bot[c]);
                if (y + o.h > H) continue;
                int nh[8]; memcpy(nh, h, sizeof(int) * w);
                for (int c = 0; c < o.w; c++) {  // top of piece in column c
                    int t = 0; for (int k = 0; k < o.h; k++) if (o.m[k] >> c & 1) t = k + 1;
                    nh[x + c] = y + t;
                }
                best = max(best, 1 + laneVal(w, nh));
                if (best >= worst) break;
            }
            if (best >= worst) break;
        }
        worst = min(worst, max(best, 0));
    }
    v = (int8_t)min(worst, 127);
    return v;
}
static int MAXLANE = 5;
static void initLanes() {
    for (int w = 1; w <= MAXLANE && w <= W; w++) {
        size_t n = 1; for (int i = 0; i < w; i++) n *= (H + 1);
        LV[w].assign(n, -1);
        vector<int> h(w, 0);  // precompute every state (thread safety)
        for (size_t k = 0; k < n; k++) { size_t t = k; for (int i = w - 1; i >= 0; i--) { h[i] = t % (H + 1); t /= (H + 1); } laneVal(w, h.data()); }
    }
}
static int cap2(const Board& b) {
    int hh[16]; heights(b, hh);
    int best[17]; best[0] = 0;
    for (int e = 1; e <= W; e++) {
        best[e] = best[e - 1];
        for (int s = e - 1; s >= 0 && e - s <= MAXLANE; s--)
            best[e] = max(best[e], best[s] + laneVal(e - s, hh + s));
    }
    return max(best[W], cap(b));
}
static int maxH(const Board& b) { for (int y = H - 1; y >= 0; y--) if (b.r[y]) return y + 1; return 0; }
static int holes(const Board& b) {
    int n = 0; uint16_t cover = 0;
    for (int y = H - 1; y >= 0; y--) { n += __builtin_popcount(cover & ~b.r[y] & FULL); cover |= b.r[y]; }
    return n;
}
static int cells(const Board& b) { int n = 0; for (int y = 0; y < H; y++) n += __builtin_popcount(b.r[y]); return n; }
// heuristic for ordering player moves (lower = better)
static long score(const Board& b) {
    int hh[16]; heights(b, hh);
    int bump = 0; for (int x = 0; x + 1 < W; x++) bump += abs(hh[x] - hh[x + 1]);
    return -1000L * cap2(b) + 50L * holes(b) + 8L * maxH(b) + 3L * bump + cells(b);
}

static string show(const Board& b) {
    string s;
    for (int y = maxH(b) + 1; y >= 0; y--) { if (y >= H) continue; s += "  |"; for (int x = 0; x < W; x++) s += (b.r[y] >> x & 1) ? '#' : '.'; s += "|\n"; }
    return s;
}
static int pidx(char c) { const char* s = strchr(PN, toupper(c)); return s ? int(s - PN) : -1; }

// ---------------- adaptive search with memo = the composition engine ----------------
// killIn(b, r): can an adversary who sees the board force a loss within r pieces?
// Proving FALSE needs, for each piece, ONE placement t with killIn(t, r-1) false.
// Memo entries are lemmas "board b survives any r pieces"; every time a line of
// play reaches a board with a stored lemma (the empty board after a clean clear
// being the commonest case) the whole subtree is closed by composition.
static size_t MEMO_MAX = 4000000;
static bool skySafe(const struct Board& b, int r);
struct KB { int16_t notWithin = 0, within = 32767; };
struct Solver {
    unordered_map<Board, KB, BoardHash> memo;
    long nodes = 0;
    chrono::steady_clock::time_point deadline;
    bool timedOut = false;
    // returns 1 = killable, 0 = not killable, -1 = unknown (timeout)
    int killIn(const Board& b, int r) {
        {
            auto it = memo.find(b);
            if (it != memo.end()) { if (r >= it->second.within) return 1; if (r <= it->second.notWithin) return 0; }
        }
        if (cap2(b) >= r || skySafe(b, r)) { memo[b].notWithin = max<int>(memo[b].notWithin, r); return 0; }
        if ((++nodes & 4095) == 0) {
            if (chrono::steady_clock::now() > deadline) timedOut = true;
            if (memo.size() > MEMO_MAX) memo.clear();  // forgetting lemmas is always sound
        }
        if (timedOut) return -1;
        bool killable = false;
        vector<Board> s;
        for (int p = 0; p < 7 && !killable; p++) {
            placements(b, p, s);
            if (s.empty()) { killable = true; break; }
            if (r == 1) continue;
            vector<pair<long,int>> ord; ord.reserve(s.size());
            for (size_t i = 0; i < s.size(); i++) ord.push_back({score(s[i]), (int)i});
            sort(ord.begin(), ord.end());
            bool saved = false;
            for (auto& [sc, i] : ord) {
                int v = killIn(s[i], r - 1);
                if (v < 0) return -1;
                if (v == 0) { saved = true; break; }
            }
            if (!saved) killable = true;
        }
        KB& e = memo[b];
        if (killable) e.within = min<int>(e.within, r); else e.notWithin = max<int>(e.notWithin, r);
        return killable ? 1 : 0;
    }
};

// Full-width skyline game (sound relaxation, see laneVal): adaptive search with
// memo on the height vector and the lane certificate at the leaves.
struct Sky {
    unordered_map<uint64_t, KB> memo; long nodes = 0; long budget = LONG_MAX;
    static uint64_t enc(const int* h) { uint64_t k = 0; for (int i = 0; i < W; i++) k = k * 32 + h[i]; return k; }
    int capH(const int* h) {
        int best[17]; best[0] = 0;
        for (int e = 1; e <= W; e++) { best[e] = best[e - 1]; for (int s = e - 1; s >= 0 && e - s <= MAXLANE; s--) best[e] = max(best[e], best[s] + laneVal(e - s, h + s)); }
        return best[W];
    }
    // 1 killable, 0 safe, -1 budget exhausted
    int kill(const int* h, int r) {
        uint64_t k = enc(h);
        { auto it = memo.find(k); if (it != memo.end()) { if (r >= it->second.within) return 1; if (r <= it->second.notWithin) return 0; } }
        if (capH(h) >= r) { memo[k].notWithin = max<int>(memo[k].notWithin, r); return 0; }
        if (++nodes > budget) return -1;
        bool killable = false;
        for (int p = 0; p < 7 && !killable; p++) {
            vector<pair<int, array<int,16>>> kids;
            for (int rot = 0; rot < (p == 1 ? 1 : 4); rot++) {
                const Orient& o = OR[p][rot];
                for (int x = 0; x + o.w <= W; x++) {
                    int y = 0; for (int c = 0; c < o.w; c++) y = max(y, h[x + c] - o.bot[c]);
                    if (y + o.h > H) continue;
                    array<int,16> nh; memcpy(nh.data(), h, sizeof(int) * W);
                    for (int c = 0; c < o.w; c++) { int t = 0; for (int kk = 0; kk < o.h; kk++) if (o.m[kk] >> c & 1) t = kk + 1; nh[x + c] = y + t; }
                    kids.push_back({-capH(nh.data()), nh});
                }
            }
            if (kids.empty()) { killable = true; break; }
            if (r == 1) continue;
            sort(kids.begin(), kids.end(), [](auto& a, auto& b) { return a.first < b.first; });
            bool saved = false;
            for (auto& kd : kids) { int v = kill(kd.second.data(), r - 1); if (v < 0) return -1; if (v == 0) { saved = true; break; } }
            if (!saved) killable = true;
        }
        KB& e = memo[k];
        if (killable) e.within = min<int>(e.within, r); else e.notWithin = max<int>(e.notWithin, r);
        return killable;
    }
};
static thread_local Sky* tlSky = nullptr;
static long SKY_BUDGET = 0;  // per-call node budget for the skyline certificate inside killIn (0 = off)
static bool skySafe(const Board& b, int r) {
    if (!SKY_BUDGET) return false;
    if (!tlSky) tlSky = new Sky();
    if (tlSky->memo.size() > MEMO_MAX) tlSky->memo.clear();
    int hh[16]; heights(b, hh);
    tlSky->nodes = 0; tlSky->budget = SKY_BUDGET;
    return tlSky->kill(hh, r) == 0;
}
static int cmdSky(int maxR, double secs) {
    auto t0 = chrono::steady_clock::now(); Sky S; int h[16] = {0};
    int r = S.capH(h);
    printf("lane certificate from empty: %d\n", r);
    for (r = r + 1; r <= maxR; r++) {
        S.budget = LONG_MAX; S.nodes = 0;
        int v = S.kill(h, r);
        double el = chrono::duration<double>(chrono::steady_clock::now() - t0).count();
        if (v == 1) { printf("skyline game: adversary kills within %d (so this relaxation proves at most %d)\n", r, r - 1); break; }
        printf("skyline game: PROVEN any %d pieces survivable  [%.1fs, %zu states]\n", r, el, S.memo.size()); fflush(stdout);
        if (el > secs) break;
    }
    return 0;
}

// ---------------- band game: exact retrograde analysis on low boards ----------------
// F = every board of height <= h reachable from empty while staying that low.
// Inside F we solve the adaptive game EXACTLY (value iteration); a placement that
// leaves F is scored by its certificate 1 + cap2(t). Restricting the player to
// these options can only lower the value, so V(empty) is a sound lower bound on
// the shortest kill (adaptive, hence also fixed). Uses hard drops only, so it is
// valid for drop, reach and any.
static uint64_t packLow(const Board& b, int h) { uint64_t k = 0; for (int y = 0; y < h; y++) k |= (uint64_t)b.r[y] << (y * W); return k; }
static Board unpackLow(uint64_t k, int h) { Board b; for (int y = 0; y < h; y++) b.r[y] = (k >> (y * W)) & FULL; return b; }
static int cmdBand(int h, int threads) {
    if (W * h > 64) { fprintf(stderr, "need W*h <= 64\n"); return 2; }
    auto t0 = chrono::steady_clock::now();
    auto el = [&] { return chrono::duration<double>(chrono::steady_clock::now() - t0).count(); };
    Mode saved = mode; mode = DROP;
    vector<uint64_t> states{0}; unordered_map<uint64_t, uint32_t> id{{0, 0}};
    // per state & piece: offset into succ array, count, best exit value
    vector<uint32_t> off, cnt; vector<int16_t> exitv; vector<uint32_t> succ;
    vector<Board> pl;
    for (size_t i = 0; i < states.size(); i++) {
        Board b = unpackLow(states[i], h);
        for (int p = 0; p < 7; p++) {
            placements(b, p, pl);
            off.push_back(succ.size()); int ex = -1; uint32_t c = 0;
            for (auto& t : pl) {
                if (maxH(t) <= h) {
                    uint64_t k = packLow(t, h);
                    auto it = id.find(k); uint32_t j;
                    if (it == id.end()) { j = states.size(); id[k] = j; states.push_back(k); } else j = it->second;
                    succ.push_back(j); c++;
                } else ex = max(ex, cap2(t));
            }
            cnt.push_back(c); exitv.push_back(ex);
        }
        if ((i & 0xFFFFF) == 0xFFFFF) { fprintf(stderr, "  %zu/%zu states expanded [%.0fs]\n", i + 1, states.size(), el()); }
    }
    size_t N = states.size();
    printf("band h=%d: %zu boards, %zu edges  [%.1fs]\n", h, N, succ.size(), el()); fflush(stdout);
    id.clear();
    vector<int16_t> V(N, 0), NV(N);
    for (int it = 1;; it++) {
        atomic<bool> changed{false};
        vector<thread> th;
        for (int t = 0; t < threads; t++) th.emplace_back([&, t] {
            for (size_t i = t; i < N; i += threads) {
                int worst = INT_MAX;
                for (int p = 0; p < 7; p++) {
                    size_t q = i * 7 + p; int best = exitv[q] >= 0 ? 1 + exitv[q] : 0;
                    for (uint32_t e = off[q]; e < off[q] + cnt[q]; e++) best = max(best, 1 + (int)V[succ[e]]);
                    worst = min(worst, best);
                }
                worst = min(worst, 30000);
                NV[i] = worst; if (worst != V[i]) changed = true;
            }
        });
        for (auto& x : th) x.join();
        swap(V, NV);
        if (it % 5 == 0 || !changed) { printf("  iteration %d: V(empty) = %d  [%.1fs]\n", it, V[0], el()); fflush(stdout); }
        if (!changed) break;
        if (V[0] >= 30000) { printf("  unbounded?\n"); break; }
    }
    printf("BAND LOWER BOUND: every sequence of %d pieces is survivable (shortest kill >= %d)\n", V[0], V[0] + 1);
    mode = saved;
    return V[0];
}

// ---------------- hole-free skyline game WITH line clears ----------------
// Restrict the player to hard drops that leave no hole. On a hole-free board the
// column heights are the whole state, and row r is full exactly when every
// column is taller than r, so line clears are "subtract the minimum height".
// After clears the minimum is always 0. States with max height <= hcap form the
// band, solved exactly by value iteration. Any other legal drop (one that makes
// a hole, or leaves the band) scores 1 + cap2 of its heights with clears ignored
// (sound: lower heights never hurt the skyline certificate). The result is a
// sound lower bound in every mode, because it only restricts the player.
static int hcapG;
static inline uint64_t hfEnc(const int* h) { uint64_t k = 0; for (int i = 0; i < W; i++) k |= (uint64_t)h[i] << (5 * i); return k; }
static inline void hfDec(uint64_t k, int* h) { for (int i = 0; i < W; i++) h[i] = (k >> (5 * i)) & 31; }
static int capHeights(const int* h) {
    int best[17]; best[0] = 0;
    for (int e = 1; e <= W; e++) { best[e] = best[e - 1]; for (int s = e - 1; s >= 0 && e - s <= MAXLANE; s--) best[e] = max(best[e], best[s] + laneVal(e - s, h + s)); }
    return best[W];
}
static int cmdHF(int hcap, int threads) {
    auto t0 = chrono::steady_clock::now();
    auto el = [&] { return chrono::duration<double>(chrono::steady_clock::now() - t0).count(); };
    // per-piece column tops for each orientation
    int topc[7][4][4];
    for (int p = 0; p < 7; p++) for (int r = 0; r < 4; r++) { const Orient& o = OR[p][r]; for (int c = 0; c < o.w; c++) { int t = 0; for (int k = 0; k < o.h; k++) if (o.m[k] >> c & 1) t = k + 1; topc[p][r][c] = t; } }
    vector<uint64_t> states; unordered_map<uint64_t, uint32_t> id;
    { int z[16] = {0}; uint64_t k = hfEnc(z); states.push_back(k); id[k] = 0; }
    vector<uint32_t> off, cnt, succ; vector<int16_t> fb;  // fb = best fallback value (-1 none)
    long nPlace = 0, nHoleFree = 0;
    for (size_t i = 0; i < states.size(); i++) {
        int h[16]; hfDec(states[i], h);
        for (int p = 0; p < 7; p++) {
            off.push_back(succ.size()); uint32_t c0 = succ.size(); int best = -1;
            int nrot = (p == 1) ? 1 : 4;
            for (int r = 0; r < nrot; r++) {
                const Orient& o = OR[p][r];
                for (int x = 0; x + o.w <= W; x++) {
                    int y = 0; for (int c = 0; c < o.w; c++) y = max(y, h[x + c] - o.bot[c]);
                    if (y + o.h > H) continue;  // illegal: pokes out of the well
                    nPlace++;
                    bool holeFree = true; for (int c = 0; c < o.w; c++) if (y + o.bot[c] != h[x + c]) holeFree = false;
                    int nh[16]; memcpy(nh, h, sizeof(int) * W);
                    for (int c = 0; c < o.w; c++) nh[x + c] = y + topc[p][r][c];
                    if (holeFree) {
                        int mn = 99; for (int c = 0; c < W; c++) mn = min(mn, nh[c]);
                        int mx = 0; for (int c = 0; c < W; c++) { nh[c] -= mn; mx = max(mx, nh[c]); }
                        if (mx <= hcap) {
                            nHoleFree++;
                            uint64_t k = hfEnc(nh); auto it = id.find(k); uint32_t j;
                            if (it == id.end()) { j = states.size(); id[k] = j; states.push_back(k); } else j = it->second;
                            succ.push_back(j); continue;
                        }
                    }
                    best = max(best, capHeights(nh));  // fallback certificate (clears ignored: sound)
                }
            }
            sort(succ.begin() + c0, succ.end()); succ.erase(unique(succ.begin() + c0, succ.end()), succ.end());
            cnt.push_back(succ.size() - c0); fb.push_back(best);
        }
        if ((i & 0x3FFFF) == 0x3FFFF) fprintf(stderr, "  expanded %zu / %zu [%.0fs]\n", i + 1, states.size(), el());
    }
    size_t N = states.size(); id.clear();
    printf("hole-free band hcap=%d: %zu states, %zu edges, %.1f%% of drops hole-free  [%.1fs]\n", hcap, N, succ.size(), 100.0 * nHoleFree / max(1L, nPlace), el());
    fflush(stdout);
    vector<int16_t> V(N, 0);
    // Gauss-Seidel value iteration from below (in place; monotone, so still a lower bound at every step)
    for (int it = 1;; it++) {
        atomic<long> changed{0};
        vector<thread> th;
        for (int t = 0; t < threads; t++) th.emplace_back([&, t] {
            long ch = 0;
            for (size_t i = t; i < N; i += threads) {
                int worst = INT_MAX;
                for (int p = 0; p < 7 && worst > V[i]; p++) {
                    size_t q = i * 7 + p; int best = fb[q] >= 0 ? 1 + fb[q] : 0;
                    for (uint32_t e = off[q]; e < off[q] + cnt[q]; e++) best = max(best, 1 + (int)V[succ[e]]);
                    worst = min(worst, best);
                }
                if (worst > V[i]) { V[i] = (int16_t)min(worst, 30000); ch++; }
            }
            changed += ch;
        });
        for (auto& x : th) x.join();
        printf("  sweep %d: V(empty) = %d, %ld states improved  [%.1fs]\n", it, V[0], changed.load(), el()); fflush(stdout);
        if (!changed) break;
        if (V[0] >= 30000) { printf("  value unbounded: player survives forever in this game?!\n"); break; }
    }
    printf("HOLE-FREE LOWER BOUND: every sequence of %d pieces is survivable (shortest kill >= %d)\n", V[0], V[0] + 1);
    return V[0];
}

static int cmdLB(int maxR, double secs, int threads) {
    auto t0 = chrono::steady_clock::now();
    Board empty;
    printf("certificates from empty: bounding-box lanes %d, skyline lanes %d\n", cap(empty), cap2(empty));
    // Root split: the adversary's first piece. Each first piece is proven in its own
    // thread (mirror symmetry: Z = mirrored S, L = mirrored J, so 5 roots).
    vector<int> roots = {0, 1, 2, 3, 5};
    int proven = cap2(empty);
    for (int r = proven + 1; r <= maxR; r++) {
        atomic<bool> fail{false}, tout{false};
        vector<thread> th; mutex mu; long totalNodes = 0;
        vector<int> work = roots; atomic<int> next{0};
        double left = secs - chrono::duration<double>(chrono::steady_clock::now() - t0).count();
        if (left <= 0) break;
        for (int t = 0; t < threads; t++) th.emplace_back([&] {
            Solver S; S.deadline = chrono::steady_clock::now() + chrono::milliseconds((long)(left * 1000));
            int i;
            while ((i = next++) < (int)work.size() && !fail && !tout) {
                vector<Board> s; placements(Board{}, work[i], s);
                vector<pair<long,int>> ord;
                for (size_t k = 0; k < s.size(); k++) ord.push_back({score(s[k]), (int)k});
                sort(ord.begin(), ord.end());
                bool saved = false;
                for (auto& [sc, k] : ord) { int v = S.killIn(s[k], r - 1); if (v < 0) { tout = true; break; } if (v == 0) { saved = true; break; } }
                if (!saved && !tout) fail = true;
            }
            lock_guard<mutex> g(mu); totalNodes += S.nodes;
        });
        for (auto& t : th) t.join();
        double el = chrono::duration<double>(chrono::steady_clock::now() - t0).count();
        if (tout) { printf("r=%d: timed out  [%.1fs]\n", r, el); break; }
        if (fail) { printf("r=%d: adversary CAN force a loss within %d pieces (adaptive)  [%.1fs]\n", r, r, el); return r; }
        proven = r;
        printf("r=%d: PROVEN no sequence of %d pieces (fixed or adaptive) forces a loss  [%.1fs, %ld nodes]\n", r, r, el, totalNodes);
        fflush(stdout);
    }
    printf("LOWER BOUND: the shortest forced-loss sequence has length >= %d\n", proven + 1);
    return proven;
}

// ---------------- exact fixed-sequence search ----------------
typedef vector<Board> Frontier;
static Frontier step(const Frontier& f, int p) {
    Frontier o; vector<Board> s;
    for (auto& b : f) { placements(b, p, s); o.insert(o.end(), s.begin(), s.end()); }
    sort(o.begin(), o.end()); o.erase(unique(o.begin(), o.end()), o.end());
    return o;
}
static Board parseBoard(const char* s) {  // rows top..bottom separated by '/', '#' = filled
    vector<string> rows; string cur;
    for (const char* c = s;; c++) { if (*c == '/' || !*c) { if (!cur.empty()) rows.push_back(cur); cur.clear(); if (!*c) break; } else cur += *c; }
    Board b;
    for (size_t i = 0; i < rows.size(); i++) { int y = rows.size() - 1 - i; for (int x = 0; x < W && x < (int)rows[i].size(); x++) if (rows[i][x] == '#') b.r[y] |= 1 << x; }
    return b;
}
static int cmdCheck(const string& seq) {
    Frontier f{getenv("BOARD") ? parseBoard(getenv("BOARD")) : Board{}};
    for (size_t k = 0; k < seq.size(); k++) {
        int p = pidx(seq[k]); f = step(f, p);
        printf("after %3zu (%c): %zu boards\n", k + 1, PN[p], f.size()); fflush(stdout);
        if (f.empty()) { printf("FORCED LOSS at piece %zu\n", k + 1); return 0; }
    }
    printf("SURVIVABLE\n%s", show(f[0]).c_str()); return 1;
}
// Beam search for one surviving line; a success is a proof of survival.
static int cmdWitness(const string& seq, int beam) {
    vector<Board> cur{Board{}}; vector<Board> s;
    for (size_t k = 0; k < seq.size(); k++) {
        int p = pidx(seq[k]);
        vector<pair<long,Board>> nx;
        for (auto& b : cur) { placements(b, p, s); for (auto& t : s) nx.push_back({score(t), t}); }
        sort(nx.begin(), nx.end(), [](auto& a, auto& b) { return a.first < b.first; });
        cur.clear();
        for (auto& [sc, t] : nx) { if (!cur.empty() && cur.back() == t) continue; cur.push_back(t); if ((int)cur.size() >= beam) break; }
        if (cur.empty()) { printf("no surviving line found by beam %d (piece %zu) - NOT a proof of loss\n", beam, k + 1); return 1; }
    }
    printf("SURVIVES (witness found, beam %d). Final board:\n%s", beam, show(cur[0]).c_str()); return 0;
}

// Exact shortest fixed sequence: iterative deepening over sequences, frontier of
// all player boards, pruned by (1) lemma memo from the adaptive search, (2) the
// lane certificate, (3) a failed-frontier memo. Root pieces run in parallel.
static int WIT = 6;
static bool allowed[7] = {1,1,1,1,1,1,1};  // adversary alphabet for min (env PIECES)
struct MinSearch {
    Solver S; unordered_map<uint64_t, int> fail;
    static uint64_t fh(const Frontier& f) {
        uint64_t h = 1469598103934665603ULL ^ f.size(); BoardHash bh;
        for (auto& b : f) { h ^= bh(b); h *= 1099511628211ULL; h ^= h >> 29; }
        return h;
    }
    bool prune(const Frontier& f, int rem) {
        vector<pair<int,int>> c; for (size_t i = 0; i < f.size(); i++) c.push_back({cells(f[i]), (int)i});
        int k = min((int)c.size(), WIT); partial_sort(c.begin(), c.begin() + k, c.end());
        for (int i = 0; i < k; i++) if (cap2(f[c[i].second]) >= rem || S.killIn(f[c[i].second], rem) == 0) return true;
        return false;
    }
    string path;
    bool dfs(const Frontier& f, int rem) {
        if (rem == 0) return false;
        uint64_t h = fh(f); auto it = fail.find(h);
        if (it != fail.end() && it->second >= rem) return false;
        if (prune(f, rem)) { fail[h] = max(fail[h], rem); return false; }
        vector<pair<size_t,int>> kids; Frontier fs[7];
        for (int p = 0; p < 7; p++) { if (!allowed[p]) continue; fs[p] = step(f, p); if (fs[p].empty()) { path += PN[p]; return true; } kids.push_back({fs[p].size(), p}); }
        sort(kids.begin(), kids.end());
        for (auto [sz, p] : kids) { path += PN[p]; if (dfs(fs[p], rem - 1)) return true; path.pop_back(); }
        fail[h] = max(fail[h], rem); return false;
    }
};
static int cmdMin(int maxLen, int threads) {
    auto t0 = chrono::steady_clock::now();
    auto el = [&] { return chrono::duration<double>(chrono::steady_clock::now() - t0).count(); };
    int L = 1;
    Board st0 = getenv("BOARD") ? parseBoard(getenv("BOARD")) : Board{};
    { Solver S; S.deadline = chrono::steady_clock::time_point::max(); while (S.killIn(st0, L) == 0) L++; }
    printf("adaptive adversary optimum (lower bound): %d  [%.1fs]\n", L, el());
    Board start = getenv("BOARD") ? parseBoard(getenv("BOARD")) : Board{};
    vector<int> roots;
    // mirror symmetry (skip Z and L as first piece) is only valid from the empty board
    if (!getenv("BOARD")) for (int p : {0, 1, 2, 3, 5}) if (allowed[p]) roots.push_back(p);
    if (roots.empty()) for (int p = 0; p < 7; p++) if (allowed[p]) roots.push_back(p);
    vector<MinSearch> ms(threads);
    for (; L <= maxLen; L++) {
        atomic<int> next{0}; atomic<bool> found{false}; string ans; mutex mu;
        vector<thread> th;
        for (int t = 0; t < threads; t++) th.emplace_back([&, t] {
            MinSearch& M = ms[t]; M.S.deadline = chrono::steady_clock::time_point::max();
            int i;
            while ((i = next++) < (int)roots.size() && !found) {
                Frontier f = step(Frontier{start}, roots[i]);
                M.path = string(1, PN[roots[i]]);
                if (f.empty() || M.dfs(f, L - 1)) { lock_guard<mutex> g(mu); if (!found) { found = true; ans = M.path; } }
            }
        });
        for (auto& t : th) t.join();
        if (found) { printf("MIN FIXED-SEQUENCE LENGTH = %d : %s  [%.1fs]\n", L, ans.c_str(), el()); return L; }
        printf("no forcing sequence of length %d  [%.1fs]\n", L, el()); fflush(stdout);
    }
    return -1;
}

static int cmdCycle(const string& pat) {
    Frontier f{Board{}}; map<Frontier, long> seen;
    for (long k = 0;; k++) {
        if (k % pat.size() == 0) {
            auto it = seen.find(f);
            if (it != seen.end()) { printf("SURVIVES FOREVER: frontier repeats (pieces %ld and %ld, %zu boards)\n", it->second, k, f.size()); return 1; }
            seen[f] = k;
        }
        f = step(f, pidx(pat[k % pat.size()]));
        if (k % 10 == 9) { printf("  %ld pieces: %zu boards\n", k + 1, f.size()); fflush(stdout); }
        if (f.empty()) { printf("FORCED LOSS after %ld pieces of repeated '%s'\n", k + 1, pat.c_str()); return 0; }
    }
}

int main(int argc, char** argv) {
    if (argc < 5) { fprintf(stderr, "see header for usage\n"); return 2; }
    string cmd = argv[1]; W = atoi(argv[2]); H = atoi(argv[3]); string m = argv[4];
    mode = m == "drop" ? DROP : m == "reach" ? REACH : ANY;
    if (W < 2 || W > 16 || H < 2 || H > 24) { fprintf(stderr, "need 2<=W<=16, 2<=H<=24\n"); return 2; }
    FULL = (1u << W) - 1;
    initPieces();
    if (getenv("MEMO_MAX")) MEMO_MAX = atol(getenv("MEMO_MAX"));
    if (getenv("MAXLANE")) MAXLANE = atoi(getenv("MAXLANE"));
    { auto t = chrono::steady_clock::now(); initLanes(); fprintf(stderr, "lane tables: %.1fs\n", chrono::duration<double>(chrono::steady_clock::now() - t).count()); }
    int hw = max(1u, thread::hardware_concurrency());
    if (cmd == "check") return cmdCheck(argv[5]);
    if (cmd == "witness") return cmdWitness(argv[5], argc > 6 ? atoi(argv[6]) : 1000);
    if (cmd == "lb") return cmdLB(argc > 5 ? atoi(argv[5]) : 200, argc > 6 ? atof(argv[6]) : 600, argc > 7 ? atoi(argv[7]) : min(hw, 5)) < 0;
    if (getenv("PIECES")) { for (int p = 0; p < 7; p++) allowed[p] = strchr(getenv("PIECES"), PN[p]) != nullptr; }
    if (cmd == "min") { if (getenv("WITNESSES")) WIT = atoi(getenv("WITNESSES")); return cmdMin(argc > 5 ? atoi(argv[5]) : 60, argc > 6 ? atoi(argv[6]) : min(hw, 5)) < 0; }
    if (getenv("SKY_BUDGET")) SKY_BUDGET = atol(getenv("SKY_BUDGET"));
    if (cmd == "sky") return cmdSky(argc > 5 ? atoi(argv[5]) : 60, argc > 6 ? atof(argv[6]) : 600);
    if (cmd == "hf") return cmdHF(atoi(argv[5]), argc > 6 ? atoi(argv[6]) : min(hw, 4)) < 0;
    if (cmd == "band") return cmdBand(atoi(argv[5]), argc > 6 ? atoi(argv[6]) : min(hw, 4)) < 0;
    if (cmd == "cycle") return cmdCycle(argv[5]);
    fprintf(stderr, "unknown command\n"); return 2;
}
