"""choice of the strike samples (see convert.py): n samples covering the most energy.
A strike: dict {(instrument, interval*4, length class, level class): energy}, a
sample can replace another one when it shares notes with it (missing notes are lost,
wrong ones count against it)"""
import numpy as np

def value(want, shift, have):
    """energy gained playing the shape `have` transposed by shift*4 for the strike `want`"""
    v = 0.0; used = set()
    names = {}
    for (i, m, d, l), e in want.items():
        names.setdefault((i, m), (d, l, e))
    for (i, m, d, l), e in have.items():
        w = names.get((i, m + shift))
        if w is None:
            v -= 1.0 * e
        else:
            q = 1.0 - (0.15 if w[0] != d else 0) - 0.1 * min(3, abs(w[1] - l))
            v += w[2] * q
    return v

def choose(wants, limit, transpose=True, max_up=18, max_down=17, fixed=()):
    """wants: list of (weight, strike). returns list of (index of the kept strike, shift in semitones)
    per want (None: nothing suitable), kept indexes, covered energy ratio"""
    n = len(wants)
    tot = sum(w * sum(s.values()) for w, s in wants)
    V = np.zeros((n, n)); S = np.zeros((n, n), int)
    for a, (w, s) in enumerate(wants):
        for b, (_, h) in enumerate(wants):
            shifts = {0}
            if transpose:
                hi = {(i): m for (i, m, d, l) in h}
                shifts = {m - m2 for (i, m, d, l) in s for (i2, m2, d2, l2) in h if i2 == i and (m - m2) % 4 == 0}
            best = (0.0, 0)
            for x in shifts:
                if -max_down * 4 <= x <= max_up * 4:
                    v = value(s, x, h)
                    if v > best[0]: best = (v, x)
            V[a, b], S[a, b] = best[0] * w, best[1]
    kept = []; cur = np.zeros(n)
    while len(kept) < min(limit, n):
        gain = np.maximum(V, cur[:, None]).sum(0) - cur.sum()
        b = int(np.argmax(gain))
        if gain[b] <= tot * 1e-6: break
        kept.append(b); cur = np.maximum(cur, V[:, b])
    # exchange pass
    for _ in range(3):
        changed = False
        for q in range(len(kept)):
            others = [k for k in kept if k != kept[q]]
            base = V[:, others].max(1) if others else np.zeros(n)
            g = np.maximum(V, base[:, None]).sum(0); b = int(np.argmax(g))
            if g[b] > np.maximum(V[:, kept[q]], base).sum() + tot * 1e-6:
                kept[q] = b; changed = True
        if not changed: break
    out = []
    for a in range(n):
        b = max(kept, key=lambda k: V[a, k])
        out.append((b, S[a, b] // 4) if V[a, b] > 0 else None)
    return out, kept, float(V[:, kept].max(1).sum() / tot)
