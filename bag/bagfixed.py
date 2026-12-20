# Is there a fixed 7-bag sequence that kills a W x H well (hard drop), i.e. a loss
# even for a player who knows the whole sequence (infinite preview, no hold)?
# BFS over (set of boards the player could be on, pieces left in bag).
import sys
W,H,MAXLEN=int(sys.argv[1]),int(sys.argv[2]),int(sys.argv[3])
base={'I':[(0,0),(1,0),(2,0),(3,0)],'O':[(0,0),(1,0),(0,1),(1,1)],'T':[(0,0),(1,0),(2,0),(1,1)],
'S':[(0,0),(1,0),(1,1),(2,1)],'Z':[(1,0),(2,0),(0,1),(1,1)],'J':[(0,0),(1,0),(2,0),(0,1)],'L':[(0,0),(1,0),(2,0),(2,1)]}
PN='IOTSZJL'; shapes={}
for p,c in base.items():
  seen=set();
  for r in range(4):
    mx=min(x for x,y in c); my=min(y for x,y in c); n=tuple(sorted((x-mx,y-my) for x,y in c)); seen.add(n); c=[(y,-x) for x,y in c]
  shapes[p]=list(seen)
FULL=(1<<W)-1
def place(b,p):
  ht=[0]*W
  for x in range(W):
    for y in range(H-1,-1,-1):
      if b>>(y*W+x)&1: ht[x]=y+1;break
  out=set()
  for s in shapes[p]:
    sw=max(x for x,y in s)
    for x0 in range(W-sw):
      y0=max(ht[x0+x]-y for x,y in s)
      if y0+max(y for x,y in s)>=H: continue
      nb=b
      for x,y in s: nb|=1<<((y0+y)*W+x0+x)
      r=0;k=0
      for y in range(H):
        row=nb>>(y*W)&FULL
        if row!=FULL: r|=row<<(k*W);k+=1
      out.add(r)
  return out
cache={}
def P(b,p):
  k=(b,p)
  if k not in cache: cache[k]=place(b,p)
  return cache[k]
layer={(frozenset([0]),127):''}
for n in range(1,MAXLEN+1):
  nxt={}
  for (F,mask),seq in layer.items():
    for i,p in enumerate(PN):
      if not mask>>i&1: continue
      nm=mask&~(1<<i) or 127
      NF=frozenset(x for b in F for x in P(b,p))
      if not NF: print(f"{W}x{H}: KILL with full knowledge, length {n}: {seq+p}"); sys.exit(0)
      key=(NF,nm)
      if key not in nxt: nxt[key]=seq+p
  layer=nxt
  print(f"len {n}: {len(layer)} distinct (frontier,bag) states",flush=True)
  if not layer: break
print("no kill up to length",MAXLEN)
