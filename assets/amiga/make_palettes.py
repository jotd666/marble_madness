"""
Marble Madness: arcade palette -> Amiga colours mapping

The Amiga palette is DYNAMIC (same method as Marble Madness 2 & Gauntlet): each
colour register shows, at each frame, the current colour of an arcade palette
entry. Fades, flashes & colour cycling work like on the arcade. The graphics
are converted at runtime from the original ROMs with the "arcade entry =>
register" table.

There's one mapping per screen type (context): each race has its own
palette set in the game ROM. The entries which always have the same colour in
a race share a register: 51 to 84 different colours. When that's too many for
the number of registers, the closest ones are merged

input: palettes.npz (tools/survey_palettes.py)
outputs:
- data/palettes_N.bin (N: number of bitplanes), for each context:
    128 bytes: register of the objects' entries 0x100-0x17F
    128 bytes: register of the playfield's entries 0x200-0x27F
    2^N words: arcade entry shown by each register (offset in the palette RAM)
- src/amiga/gfx_planes.inc

usage: make_palettes.py [number of bitplanes: 5, 6 or 7, default 6]
"""
import os, sys
import numpy as np
this_dir = os.path.dirname(os.path.abspath(__file__))
root = os.path.join(this_dir, os.pardir, os.pardir)
NB_CONTEXTS = 7
NAMES = ["practice", "beginner", "intermediate", "aerial", "silly", "ultimate", "title & scores"]
# filling of the unused entries of the game's palette sets
UNUSED = 0xABCD
# entry 0x200: always black (sky), register 0: background & border
BLACK_ENTRY = 0x200
# merged colours: largest difference (/255) if there's a choice
MAX_DIFFERENCE = 25

# colours the game changes when a marble reaches the goal (races 2 to 6):
# entries 0x250-0x257, player 1 & player 2 (records 0x209A4 & 0x209B6 of the
# program ROM). The ones of the 1st race are in palettes.npz
GOAL_ENTRY = 0x250
GOAL_COLORS = [
    [0x444F, 0x444F, 0x644F, 0x844F, 0xF44F, 0xCBBF, 0xFBBF, 0xFFFF],
    [0x4F00, 0x4F00, 0x6F00, 0x8F00, 0xFF00, 0xCFBB, 0xFFBB, 0xFFFF],
]

LEVELS = np.array([0, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17])
def rgb(w):
    """IRGB 4444 (intensity * component) => 8 bits per component"""
    w = w.astype(int)
    i = LEVELS[w >> 12]
    return np.stack([((w >> 8) & 15) * i, ((w >> 4) & 15) * i, (w & 15) * i], -1).astype(float)

def make(c, z, nb):
    w, P = z["weight_%d" % c].astype(float), z["palette_%d" % c]
    if 1 <= c <= 5:
        # same states, with the goal reached
        states = [P]
        for colors in GOAL_COLORS:
            g = P.copy()
            g[:, GOAL_ENTRY - 0x100:GOAL_ENTRY - 0x100 + 8] = colors
            states.append(g)
        P = np.concatenate(states)
    # perceptual-ish: green counts more
    C = rgb(P) * np.array([0.9, 1.2, 0.7])          # palettes x entries x 3
    entries = list(range(0x000, 0x080)) + list(range(0x100, 0x180))     # (+0x100)
    used = [e for e in entries if w[e] > 0 and not (P[:, e] == UNUSED).all()]
    # same colour in all the states: same register
    groups = {}
    for e in sorted(used, key=lambda e: -w[e]):
        groups.setdefault(P[:, e].tobytes(), []).append(e)
    black = [g for g in groups.values() if (P[:, g[0]] == 0).all()]
    groups = [g for g in groups.values() if (P[:, g[0]] != 0).any()]
    nb_exact = len(groups) + 1
    # distance: worst case
    def dist(a, b):
        return np.sqrt(((C[:, a[0]] - C[:, b[0]]) ** 2).sum(1)).max()
    # merge cost: distance * sqrt(pixels of the least visible one): the big
    # surfaces keep their exact colour. No large difference if it can be avoided
    pixels = z["pixels_%d" % c].astype(float) if "pixels_%d" % c in z else w
    area = [sum(max(pixels[e], w[e]) for e in g) for g in groups]
    def cost(D):
        a = np.sqrt(np.array(area))
        return D * np.minimum(a[:, None], a[None, :]) + np.where(D > MAX_DIFFERENCE, 1e6 * D, 0)
    n = len(groups)
    D = np.full((n, n), np.inf)
    for i in range(n):
        for j in range(i):
            D[i, j] = D[j, i] = dist(groups[i], groups[j])
    worst = 0
    while len(groups) > nb - 1:
        i, j = np.unravel_index(cost(D).argmin(), D.shape)
        if area[i] < area[j]:
            i, j = j, i             # i: most visible, keeps its colour
        worst = max(worst, D[i, j])
        groups[i] = groups[i] + groups[j]
        area[i] += area[j]
        del groups[j], area[j]
        m = np.maximum(D[i], D[j])
        D[i], D[:, i] = m, m
        D[i, i] = np.inf
        D = np.delete(np.delete(D, j, 0), j, 1)
    registers = [BLACK_ENTRY] + [g[0] + 0x100 for g in groups]
    mapping = np.zeros(512, np.uint8)
    for k, g in enumerate(groups):
        mapping[g] = k + 1
    for g in black:
        mapping[g] = 0
    # entries never seen: closest colour, among all the registers
    reg = np.stack([C[:, r - 0x100] for r in registers], 1)
    for e in entries:
        if e not in used:
            mapping[e] = int(((reg - C[:, [e]]) ** 2).sum(2).max(0).argmin())
    registers += [BLACK_ENTRY] * (nb - len(registers))
    print("%-15s %3d entries, %2d colours%s" % (NAMES[c], len(used), nb_exact,
          "" if nb_exact <= nb else " -> %d registers (largest difference: %d/255)" % (nb, round(worst))))
    return mapping[0x000:0x080].tobytes() + mapping[0x100:0x180].tobytes() + \
        np.array([2 * r for r in registers], ">u2").tobytes()

if __name__ == "__main__":
    nb_planes = int(sys.argv[1]) if len(sys.argv) > 1 else 6
    if not 5 <= nb_planes <= 7:
        raise SystemExit("5, 6 or 7 bitplanes")
    z = np.load(os.path.join(this_dir, "palettes.npz"))
    os.makedirs(os.path.join(root, "data"), exist_ok=True)
    with open(os.path.join(root, "data", "palettes_%d.bin" % nb_planes), "wb") as f:
        for c in range(NB_CONTEXTS):
            f.write(make(c, z, 1 << nb_planes))
    with open(os.path.join(root, "src", "amiga", "gfx_planes.inc"), "w") as f:
        f.write("* generated by assets/amiga/make_palettes.py\nGFX_NB_PLANES = %d\n" % nb_planes)
