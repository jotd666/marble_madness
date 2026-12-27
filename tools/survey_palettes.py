"""
Marble Madness: palette survey => assets/amiga/palettes.npz

input: record file made by tools/harness/pens_mm from arcsim dumps:
  map scroll (word), context (word), attract phase (word), 128 bytes: visible
  entries, 128 bytes: entries of the objects, 128 bytes: entries of the
  playfield, 1024 words: palette

output, for each context (0-5: races, 6: title, scores, initials):
  weight_N: number of states where each entry 0x100-0x2FF is used
  palette_N: contents of these entries (different states only)

usage: survey_palettes.py pens.bin
"""
import os, sys
import numpy as np
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), os.pardir)
R = np.fromfile(sys.argv[1], np.uint8).reshape(-1, 6 + 384 + 2048)
ctx = R[:, 3]
bits = lambda a: np.unpackbits(a, axis=1, bitorder="little").astype(bool)
used = bits(R[:, 134:262]) | bits(R[:, 262:390])
pal = R[:, 390:].copy().view(">u2").astype(np.uint16)
pal[((pal & 0xF000) == 0) | ((pal & 0xFFF) == 0)] = 0
out = {}
for c in range(7):
    # (states with a black palette: between 2 screens)
    s = (ctx == c) & (pal[:, 0x200:0x280] != 0).any(1) if c < 6 else (ctx == c) & (pal[:, 0x100:0x280] != 0).any(1)
    U = used[s][:, 0x100:0x300]
    P = np.unique(pal[s][:, 0x100:0x300], axis=0)
    w = U.sum(0).astype(np.int32)
    w[0x200:] = 0                       # translucency: not shown
    P = P[np.linspace(0, len(P) - 1, min(len(P), 150)).astype(int)]
    out["weight_%d" % c], out["palette_%d" % c] = w, P
    print("context %d: %d states, %d entries, %d different palettes" % (c, s.sum(), (w > 0).sum(), len(P)))
np.savez_compressed(os.path.join(root, "assets", "amiga", "palettes.npz"), **out)
