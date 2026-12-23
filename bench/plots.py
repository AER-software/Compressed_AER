"""Two plots from raw rows. Usage: uv run --with matplotlib python -I bench/plots.py REFDIR AERDIR TITLE OUTDIR"""
import csv, glob, sys
from collections import defaultdict
import matplotlib
matplotlib.use("svg")
import matplotlib.pyplot as plt

ref, aer, title, out = sys.argv[1:]
rows = [r for d in (ref, aer) for f in sorted(glob.glob(d + "/*.csv")) for r in csv.DictReader(open(f))]
seen, tot, fam = {}, defaultdict(lambda: [0, 0.0, 0.0, 0, 0]), defaultdict(int)
for r in rows:
    seen[r["codec"], r["file"]] = r            # the aerc directory comes last and wins
for (c, _), r in seen.items():
    assert r["ok"] == "1", (c, r["file"])
    t, n = tot[c], int(r["bytes"])
    t[0] += int(r["compressed"]); t[1] += float(r["dec_cpu"]); t[2] += 0.25 + 10 * n / (100 << 20)
    t[3] = max(t[3], int(r["dec_rss"])); t[4] = max(t[4], int(r["enc_rss"]))
    fam[c, r["family"]] += int(r["compressed"])

INK, MUTED, GRID, BLUE, GRAY, BG = "#191919", "#666666", "#e7e7e7", "#257de0", "#8a8a8a", "#ffffff"
plt.rcParams.update({"font.family": "sans-serif", "font.size": 9, "text.color": INK, "axes.labelcolor": MUTED, "xtick.color": MUTED,
                     "ytick.color": MUTED, "axes.edgecolor": GRID, "figure.facecolor": BG, "axes.facecolor": BG, "svg.fonttype": "none",
                     "svg.hashsalt": "aer"})
def clean(ax):
    for s in ("top", "right", "left"): ax.spines[s].set_visible(False)
    ax.tick_params(length=0); ax.set_axisbelow(True)

# 1. size against decode time
fig, ax = plt.subplots(figsize=(8, 4.8)); clean(ax); ax.grid(color=GRID, lw=.6)
limit = tot["aerc-10"][2]
for c, t in tot.items():
    if t[0] > 10e6: continue
    mine = c.startswith("aerc"); fits = t[1] <= limit and t[3] <= 256 << 20
    ax.scatter(t[1], t[0] / 1e6, s=52, color=BLUE if mine else GRAY if fits else BG, edgecolor=BLUE if mine else GRAY, lw=1.4, zorder=3)
    if c in ("aerc-10", "aerc-11", "xz-lc4-d64m", "zpaq-m5", "lpaq8-7", "kanzi-l8", "bzip3-b48", "brotli-11"):
        ax.annotate(c, (t[1], t[0] / 1e6), xytext=(4 if c == "aerc-10" else 0, -15), textcoords="offset points", ha="right" if c == "aerc-10" else "center", color=INK if mine else MUTED, fontsize=8)
ax.axvline(limit, color=MUTED, lw=1, ls=(0, (4, 3)))
ax.text(limit * 1.05, 9.9, "decode CPU limit", color=MUTED, fontsize=8, va="top")
ax.set_xscale("log"); ax.set_ylim(5, 10); ax.set_xlabel("decode CPU, seconds (log scale)"); ax.set_ylabel("complete compressed size, MB (axis starts at 5)")
for col, face, lab in ((BLUE, BLUE, "aerc"), (GRAY, GRAY, "rival within the archive budget (decode)"), (GRAY, BG, "rival over the CPU or RAM limit")):
    ax.scatter([], [], s=52, color=face, edgecolor=col, lw=1.4, label=lab)
ax.legend(frameon=False, loc="upper right", bbox_to_anchor=(1, 1.13), ncol=3, fontsize=8)
ax.set_title(title + ": size against decode time (codecs above 10 MB not shown)", loc="left", fontsize=10, pad=34)
fig.savefig(out + "/size-time.svg", bbox_inches="tight", metadata={"Date": None})

# 2. change per family against the baseline
base = "xz-lc4-d64m"
d = sorted((100 * (fam["aerc-10", f] / fam[base, f] - 1), f) for c, f in list(fam) if c == base)
fig, ax = plt.subplots(figsize=(8, 3.2)); clean(ax)
ax.barh([f for _, f in d][::-1], [v for v, _ in d][::-1], height=.55, color=BLUE)
for i, (v, _) in enumerate(d[::-1]): ax.text(v, i, f"{v:+.1f}% ", ha="right" if v < 0 else "left", va="center", fontsize=8)
ax.axvline(0, color=MUTED, lw=1); ax.margins(x=.12); ax.set_xticks([])
ax.spines["bottom"].set_visible(False)
ax.set_title(f"{title}: aerc-10 bytes against {base}, by data family", loc="left", fontsize=10)
fig.savefig(out + "/families.svg", bbox_inches="tight", metadata={"Date": None})
