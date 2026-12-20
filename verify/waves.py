import sys
k=int(sys.argv[1]); H=20
rows=[]
for i in range(k):
    a='.#'*5 if i%2==0 else '#.'*5
    b='#.'*5 if i%2==0 else '.#'*5
    rows=[b,a]+rows
print('/'.join(['.'*10]*(H-2*k)+rows))
