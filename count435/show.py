import sys
sys.path.insert(0,'/mnt/project-files/tetris-solver/verify')
W,H=10,20
SH={'S':[(0,0),(1,0),(1,1),(2,1)],'Z':[(1,0),(2,0),(0,1),(1,1)]}
def ors(c):
    out=[]
    for _ in range(4):
        mx=min(x for x,y in c);my=min(y for x,y in c)
        o=tuple(sorted((x-mx,y-my) for x,y in c))
        if o not in out: out.append(o)
        c=[(y,-x) for x,y in c]
    return out
OR={p:ors(c) for p,c in SH.items()}
def drop(b,p,oi,x):
    o=OR[p][oi];y=H+4
    while y>0 and not any((a+x,c+y-1) in b for a,c in o): y-=1
    cells={(a+x,c+y) for a,c in o}
    assert all(c<H for a,c in cells)
    nb=set(b)|cells
    full=[r for r in range(H) if all((cc,r) in nb for cc in range(W))]
    return frozenset((a,c-sum(1 for r in full if r<c)) for a,c in nb if c not in full)
def show(b): return "\n".join("|"+"".join('#' if (x,y) in b else '.' for x in range(W))+"|" for y in range(H-1,-1,-1))
b=frozenset();marks={40,110,175,240,300,355,385,415,435}
for i,l in enumerate(open(sys.argv[1])):
    p,oi,x=l.split();b=drop(b,p,int(oi),int(x))
    if i+1 in marks: print(i+1, "height", max([c+1 for a,c in b],default=0)); 
    if i+1 in marks and len(sys.argv)>2: print(show(b))
