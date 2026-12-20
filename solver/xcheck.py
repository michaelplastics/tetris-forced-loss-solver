# independent brute-force checker for 'any' mode (all resting positions)
import sys, itertools, functools
W,H=int(sys.argv[1]),int(sys.argv[2])
base={'I':[(0,0),(1,0),(2,0),(3,0)],'O':[(0,0),(1,0),(0,1),(1,1)],'T':[(0,0),(1,0),(2,0),(1,1)],
'S':[(0,0),(1,0),(1,1),(2,1)],'Z':[(1,0),(2,0),(0,1),(1,1)],'J':[(0,0),(1,0),(2,0),(0,1)],'L':[(0,0),(1,0),(2,0),(2,1)]}
def orients(c):
    out=set()
    for k in range(4):
        mx=min(x for x,y in c); my=min(y for x,y in c)
        out.add(frozenset((x-mx,y-my) for x,y in c))
        c=[(y,-x) for x,y in c]
    return out
O={p:orients(c) for p,c in base.items()}
def place(board,p):  # board: frozenset of cells
    res=set()
    for o in O[p]:
        for dx in range(W):
            for dy in range(H):
                cells={(x+dx,y+dy) for x,y in o}
                if any(x>=W or y>=H or (x,y) in board for x,y in cells): continue
                if not any(y==0 or (x,y-1) in board for x,y in cells): continue
                nb=set(board)|cells
                rows=[y for y in range(H) if all((x,y) in nb for x in range(W))]
                b2=set()
                for x,y in nb:
                    if y in rows: continue
                    b2.add((x,y-sum(1 for r in rows if r<y)))
                res.add(frozenset(b2))
    return res
@functools.lru_cache(None)
def survives(board,seq):
    if not seq: return True
    return any(survives(b,seq[1:]) for b in place(board,seq[0]))
mode=sys.argv[3]
if mode=='seq': print(sys.argv[4], 'SURVIVE' if survives(frozenset(),sys.argv[4]) else 'FORCED LOSS')
else:
    n=int(sys.argv[4]); found=[]
    for s in itertools.product('IOTSZJL',repeat=n):
        if not survives(frozenset(),''.join(s)): found.append(''.join(s))
    print(n,len(found),found[:10])
