"""Independent hard-drop simulator for the 435-piece S/Z sequence of Gehnen et al.

Model: W x H well, piece chooses orientation + column and drops straight down
(no sliding while falling); placing any cell above row H-1 loses; full rows clear.
1. Plays iterations a1..a8 with a simple "vertical piece into the lowest lane" rule
   and checks that the board after each iteration is the padded board with i waves.
2. From the 8-wave board, searches (exhaustively, breadth-first) for a line that
   survives the remaining S^15 Z^5.
3. Writes the full placement list and re-verifies it by replay.
"""
import sys, json
W, H = 10, 20
SHAPES = {'S': [(0,0),(1,0),(1,1),(2,1)], 'Z': [(1,0),(2,0),(0,1),(1,1)]}
def orients(c):
    out = []
    for _ in range(4):
        mx = min(x for x, y in c); my = min(y for x, y in c)
        o = tuple(sorted((x-mx, y-my) for x, y in c))
        if o not in out: out.append(o)
        c = [(y, -x) for x, y in c]
    return out
OR = {p: orients(c) for p, c in SHAPES.items()}

def drop(board, p, oi, x):
    """board: frozenset of (x,y). Returns new board or None if illegal/top-out."""
    o = OR[p][oi]; w = max(a for a, b in o) + 1
    if x < 0 or x + w > W: return None
    y = H + 4
    while y > 0 and not any((a+x, b+y-1) in board for a, b in o): y -= 1
    cells = {(a+x, b+y) for a, b in o}
    if any(b >= H for a, b in cells): return None
    nb = set(board) | cells
    full = [r for r in range(H) if all((c, r) in nb for c in range(W))]
    return frozenset((a, b - sum(1 for r in full if r < b)) for a, b in nb if b not in full)

def waves(k):
    rows = []
    for i in range(k):
        a = '.#'*5 if i % 2 == 0 else '#.'*5   # lower row
        b = '#.'*5 if i % 2 == 0 else '.#'*5   # upper row
        rows = [b, a] + rows
    rows = ['.'*W]*(H-2*k) + rows
    return frozenset((x, H-1-i) for i, r in enumerate(rows) for x, ch in enumerate(r) if ch == '#')

def show(b):
    return "\n".join("|" + "".join('#' if (x, y) in b else '.' for x in range(W)) + "|" for y in range(H-1, -1, -1))

SEQ = [('S',40),('Z',70),('S',65),('Z',65),('S',60),('Z',55),('S',30),('Z',30),('S',15),('Z',5)]
vert = {p: next(i for i, o in enumerate(OR[p]) if max(a for a, b in o) == 1) for p in OR}

def lane_top(b, j):
    return max([y+1 for (x, y) in b if x in (2*j, 2*j+1)], default=0)

moves = []; board = frozenset()
for it, (p, n) in enumerate(SEQ[:8]):
    for _ in range(n):
        best = None
        for j in sorted(range(5), key=lambda j: (lane_top(board, j), j)):
            nb = drop(board, p, vert[p], 2*j)
            if nb is not None: best = (j, nb); break
        if best is None: sys.exit(f"stuck in iteration {it+1}")
        moves.append((p, vert[p], 2*best[0])); board = best[1]
    ok = board == waves(it + 1)
    print(f"after iteration {it+1} ({p}^{n}): padded with {it+1} waves: {ok}")
    if not ok: print(show(board)); sys.exit(1)

# exhaustive BFS over the last 20 pieces, keeping one parent per board
rest = [p for p, n in SEQ[8:] for _ in range(n)]
layer = {board: None}; parents = []
for k, p in enumerate(rest):
    nxt = {}
    for b in layer:
        for oi in range(len(OR[p])):
            for x in range(W):
                nb = drop(b, p, oi, x)
                if nb is not None and nb not in nxt: nxt[nb] = (b, (p, oi, x))
    parents.append(nxt); layer = nxt
    print(f"piece {416+k} ({p}): {len(layer)} reachable boards")
    if not layer: print("FORCED LOSS from the 8-wave board"); sys.exit(0)
# reconstruct one surviving line
b = next(iter(layer)); tail = []
for k in range(len(rest)-1, -1, -1):
    prev, mv = parents[k][b]; tail.append(mv); b = prev
moves += tail[::-1]

# replay from empty as an independent final check
b = frozenset(); seq = "".join(p*n for p, n in SEQ)
assert len(moves) == 435 and "".join(m[0] for m in moves) == seq
for i, (p, oi, x) in enumerate(moves):
    b = drop(b, p, oi, x)
    assert b is not None, f"move {i+1} illegal"
print("REPLAY OK: all 435 pieces placed without topping out. Final board:")
print(show(b))
json.dump([{"piece": p, "orientation": OR[p][oi], "column": x} for p, oi, x in moves], open(sys.argv[1] if len(sys.argv) > 1 else "line435.json", "w"))
