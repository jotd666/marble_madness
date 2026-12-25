"""level of each MOD channel compared to the arcade channels it plays: usage balance.py song.json
dB difference (median, 10%..90%) over 0.1 s blocks, 0 = average of the module"""
import sys, os, json, numpy as np, scipy.io.wavfile as w
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vgm, render_ref, check, mod as M, copy
def rms(x, n=4410):
    x = x[:len(x) // n * n].reshape(-1, n).astype(float)
    return 20 * np.log10(np.sqrt((x ** 2).mean(1)) + 1e-1)
base = os.path.dirname(os.path.abspath(sys.argv[1])); cfg = json.load(open(sys.argv[1]))
v = vgm.VGM(os.path.join(base, cfg["vgm"])); m = check.load(os.path.join(base, cfg["out"]))
g = {}
for i, ch in enumerate(cfg["channels"]): g.setdefault(ch.get("mod", i), set()).update(ch["src"])
t0 = cfg["tempo"][0][0] if cfg.get("tempo") else 0
res = {}; allr = 0
for mc, src in g.items():
    if not src: continue
    mask = sum(1 << c for c in src)
    render_ref.render(v, "/tmp/bal.wav", mask, length=cfg.get("length", v.end_time / 44100) * 44100)
    r = w.read("/tmp/bal.wav")[1].astype(float)[int(t0 * 44100):]
    m2 = copy.deepcopy(m)
    for p in m2.patterns:
        for row in p:
            for c in range(4):
                if c != mc:
                    cell = row[c]; row[c] = M.Cell(None, 0, cell.effect if cell.effect in (0xF, 0xB, 0xD) else 0, cell.param if cell.effect in (0xF, 0xB, 0xD) else 0)
    o = M.play(m2, 44100, cfg.get("length", 600)).sum(1) * 100
    a, b = rms(r), rms(o); n = min(len(a), len(b)); a, b = a[:n], b[:n]
    ok = a > a.max() - 30
    d = (b - a)[ok]; e = (10 ** (a[ok] / 20)).sum(); res[mc] = (sorted(src), np.percentile(d, [10, 50, 90]), a.max(), len(d))
ref = np.average([x[1][1] for x in res.values()], weights=[10 ** (x[2] / 20) for x in res.values()])
print(os.path.basename(sys.argv[1]), " | ".join("%d%s peak %.0f: %+.0f (%+.0f..%+.0f)" % (k, x[0], x[2], x[1][1] - ref, x[1][0] - ref, x[1][2] - ref) for k, x in sorted(res.items())))
