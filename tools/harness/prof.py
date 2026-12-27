"""profile by routine: prof.py frames [n] (after amigasim -pchist from to)"""
import sys,bisect,collections
S=[]
for l in open("amiga.sym"):
    a,t,n=l.split()
    if t in "tT" and not n.startswith("."): S.append((int(a,16),n))
for l in open("../../src/marble.s"):
    if l.startswith("lb_") and l.rstrip().endswith(":"): S.append((int(l[3:8],16),l.strip()[:-1]))
S.sort(); K=[a for a,_ in S]; C=collections.Counter(); T=0; G=collections.Counter()
for l in open("pchist.txt"):
    a,c=l.split(); a=int(a,16); c=int(c); T+=c
    i=bisect.bisect(K,a)-1; C[S[i][1]]+=c; G["ROM" if a<0x88000 else "port"]+=c
f=int(sys.argv[1]); print("cycles/frame",T//f,{k:v//f for k,v in G.items()})
for n,c in C.most_common(int(sys.argv[2]) if len(sys.argv)>2 else 30): print("%-28s %7d %5.1f%%"%(n,c//f,100*c/T))
