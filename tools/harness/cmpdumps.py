"""compare dumps of 2 gsim runs (-ident vs relocated): longs that differ
only by a region delta (relocated pointers) are ignored
usage: cmpdumps.py dir_ident dir_reloc"""
import sys, glob, os, struct
a, b = sys.argv[1], sys.argv[2]
# gsim layout: region r at 0x1800000 + r*0x10000 + low word of its address
STARTS = [0x400000, 0xA00000, 0xB00000, 0xF00000, 0x800000, 0x820000, 0x840000, 0x860000, 0x880000, 0x8A0000, 0x8C0000, 0xF20000, 0xF40000, 0xF60000, 0xFC0000, 0xFE0000]
deltas = {(s - (0x1800000 + r * 0x10000 + (s & 0xFFFF))) & 0xFFFFFFFF for r, s in enumerate(STARTS)}
def addr(o): return 0x400000 + o if o < 0x2000 else 0xA00000 + o - 0x2000 if o < 0x4000 else 0xA02000 + o - 0x4000 if o < 0x5000 else 0xA03000 + o - 0x5000 if o < 0x6000 else 0xB00000 + o - 0x6000
tot = 0
for fa in sorted(glob.glob(a + "/*.bin")):
    fb = os.path.join(b, os.path.basename(fa))
    if not os.path.exists(fb):
        continue
    da, db = open(fa, "rb").read(), open(fb, "rb").read()
    diffs = []; i = 0; np = 0
    while i < len(da) - 1:
        if da[i:i + 2] != db[i:i + 2]:
            for o in (i - 2, i):
                if 0 <= o <= len(da) - 4 and ((struct.unpack(">I", da[o:o + 4])[0] - struct.unpack(">I", db[o:o + 4])[0]) & 0xFFFFFFFF) in deltas:
                    i = o + 4; np += 1
                    break
            else:
                diffs.append(addr(i)); i += 2
        else:
            i += 2
    tot += len(diffs)
    print(os.path.basename(fa), "%d pointers, %d differences" % (np, len(diffs)), " ".join("%06x" % d for d in diffs[:12]))
print("total differences: %d" % tot)
