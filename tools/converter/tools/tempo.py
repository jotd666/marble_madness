"""finds the tempo segments of a VGM: list of [start time (s), row length (44.1 kHz samples)]
usage: tempo.py file.vgz min_row max_row [start end] [penalty]
The driver keeps a constant tempo between two changes, a change happens on a row:
best piecewise constant grid (dynamic programming), 1 segment = `penalty`"""
import sys, os, numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vgm, opm_analyze as A

def note_groups(v, end=None):
    ts = sorted({n["t0"] for n in A.extract(v) if end is None or n["t0"] < end})
    g = []
    for t in ts:
        if not g or t - g[-1] > 500: g.append(t)
    return np.array(g, float)

def segments(g, rmin, rmax, penalty=8.0, tol=300.0):
    n = len(g)
    R = np.arange(rmin, rmax + .5, 1.0)[:, None]
    best = np.full(n + 1, 1e18); best[0] = 0; back = [None] * (n + 1)
    for i in range(n):
        d = g[i:][None, :] - g[i]
        q = d / R
        dev = np.minimum(np.abs(q - np.round(q)) * R, 2 * tol) / tol
        c = np.cumsum(dev ** 2, axis=1)
        k = np.argmin(c, axis=0); m = c[k, np.arange(c.shape[1])]
        for j in range(len(m)):
            # segment i..i+j (included), next one starts at i+j+1: gap rounded to this tempo
            s = best[i] + m[j] + penalty
            if s < best[i + j + 1]:
                best[i + j + 1] = s; back[i + j + 1] = (i, float(R[k[j], 0]))
    out = []; j = n
    while j > 0:
        i, r = back[j]; out.append((i, j, r)); j = i
    return best[n], out[::-1]

if __name__ == "__main__":
    a = sys.argv
    v = vgm.VGM(a[1])
    end = float(a[4]) * 44100 if len(a) > 4 else None
    g = note_groups(v, end)
    cost, s = segments(g, float(a[2]), float(a[3]), float(a[5]) if len(a) > 5 else 8.0)
    print("%s: %d note groups, cost %.1f" % (os.path.basename(a[1]), len(g), cost))
    for i, j, r in s:
        q = (g[i:j] - g[i]) / r; dev = np.abs(q - np.round(q)) * r / 44.1
        nx = (g[j] - g[i]) / r if j < len(g) else float("nan")
        print("  %8.3f s: row %6.0f, %3d groups, dev mean %.1f ms max %.1f ms, rows to next %.2f" % (g[i] / 44100, r, j - i, dev.mean(), dev.max(), nx))
