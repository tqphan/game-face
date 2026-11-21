"""Does self-consistency predict wrong blendshapes? (standard library only)

    python analyze_consistency.py --cons p1_c.csv ... [--methods p1.csv ...]

--cons: occlusion-lab --sweep ... --consistency output, one row per region
blendshape per covered image: its error against the uncovered image and how
far it moves when the image is mirrored, rotated +-5 degrees, shifted or
zoomed. --methods: optionally, an earlier --sweep CSV with the occlusion
methods' scores, joined on the covered image, for comparison.

A blendshape is "broken" when its error exceeds BROKEN. "Flips" are what a
binding notices: the covered value is on the other side of TRIGGER from the
uncovered one (a false fire or a missed one).
"""

import bisect
import csv
import sys
from collections import defaultdict

BROKEN = 0.15
TRIGGER = 0.5
VARIANTS = ["mirror", "rot_plus", "rot_minus", "shift", "zoom"]
KEY = ("person", "base", "region", "direction", "texture", "target")


def auc(pos, neg):
    """P(a broken sample scores higher than a fine one); scores: higher = more suspect."""
    if not pos or not neg:
        return float("nan")
    neg = sorted(neg)
    wins = 0.0
    for p in pos:
        lo = bisect.bisect_left(neg, p)
        hi = bisect.bisect_right(neg, p)
        wins += lo + 0.5 * (hi - lo)
    return wins / (len(pos) * len(neg))


def flt(x):
    return float(x) if x not in ("", None) else None


def load_cons(paths):
    rows = []
    for p in paths:
        with open(p, newline="") as f:
            for r in csv.DictReader(f):
                d = {v: flt(r["d_" + v]) for v in VARIANTS}
                if any(x is None for x in d.values()):
                    continue  # a variant lost the face; rare
                r["d"] = d
                for k in ("coverage", "base_value", "value", "err"):
                    r[k] = float(r[k])
                rows.append(r)
    return rows


def load_methods(paths):
    out = {}
    for p in paths:
        with open(p, newline="") as f:
            for r in csv.DictReader(f):
                if r["face"] == "1" and r["seg"]:
                    out[tuple(r[k] for k in KEY)] = {m: float(r[m]) for m in ("skin", "seg", "ref")}
    return out


def signals(rows, methods):
    """Name -> function(row) giving a 'suspect' score (higher = less trustworthy)."""
    s = {f"d_{v}": (lambda r, v=v: r["d"][v]) for v in VARIANTS}
    s["d_max (all five)"] = lambda r: max(r["d"].values())
    s["d_max (no mirror)"] = lambda r: max(r["d"][v] for v in VARIANTS if v != "mirror")
    s["d_mean (no mirror)"] = lambda r: sum(r["d"][v] for v in VARIANTS if v != "mirror") / 4
    s["coverage (oracle)"] = lambda r: r["coverage"]
    if methods:
        s["seg (1 - score)"] = lambda r: 1 - methods[tuple(r[k] for k in KEY)]["seg"]
        s["ref (1 - score)"] = lambda r: 1 - methods[tuple(r[k] for k in KEY)]["ref"]
    return s


def gate_report(rows, f, fine_keep=0.9):
    """Threshold that keeps `fine_keep` of the fine uncovered blendshapes; what it catches."""
    clean = sorted(f(r) for r in rows if r["coverage"] == 0)
    if not clean:
        return None
    t = clean[min(len(clean) - 1, int(fine_keep * len(clean)))]
    broken = [r for r in rows if r["err"] > BROKEN]
    fine = [r for r in rows if r["err"] <= BROKEN]
    flips = [r for r in rows if (r["value"] >= TRIGGER) != (r["base_value"] >= TRIGGER)]
    false_fires = [r for r in flips if r["value"] >= TRIGGER]
    caught = lambda xs: sum(1 for r in xs if f(r) > t) / len(xs) if xs else float("nan")
    return t, caught(broken), 1 - caught(fine), caught(flips), caught(false_fires), len(flips), len(false_fires)


def main(argv):
    cons_paths, method_paths, cur = [], [], None
    for a in argv:
        if a in ("--cons", "--methods"):
            cur = a
        elif cur == "--cons":
            cons_paths.append(a)
        elif cur == "--methods":
            method_paths.append(a)
    rows = load_cons(cons_paths)
    methods = load_methods(method_paths) if method_paths else {}
    if methods:
        rows = [r for r in rows if tuple(r[k] for k in KEY) in methods]
    sig = signals(rows, methods)

    covered = [r for r in rows if r["coverage"] > 0]
    print(f"{len(rows)} blendshape readings ({len(covered)} on covered images); "
          f"{sum(r['err'] > BROKEN for r in rows)} broken (error > {BROKEN})")
    clean = [r for r in rows if r["coverage"] == 0]
    print("Disagreement on uncovered images (noise floor), median / 90th percentile:")
    for v in VARIANTS:
        xs = sorted(r["d"][v] for r in clean)
        print(f"   {v:<10} {xs[len(xs) // 2]:.3f} / {xs[int(0.9 * len(xs))]:.3f}")
    print()

    print(f"AUC for telling broken from fine blendshapes (all covered images, plus the uncovered ones)")
    regions = ["brow.right", "brow.left", "eye.right", "eye.left", "mouth"]
    print("   " + "signal".ljust(22) + "   all" + "".join(f"{g:>11}" for g in regions))
    for name, f in sig.items():
        line = "   " + name.ljust(22) + f"  {auc([f(r) for r in rows if r['err'] > BROKEN], [f(r) for r in rows if r['err'] <= BROKEN]):.2f}"
        for g in regions:
            rr = [r for r in rows if r["region"] == g]
            line += f"{auc([f(r) for r in rr if r['err'] > BROKEN], [f(r) for r in rr if r['err'] <= BROKEN]):>11.2f}"
        print(line)
    print()

    print(f"Gating at a threshold that keeps 90% of uncovered readings: what it catches")
    print("   " + "signal".ljust(22) + " threshold  broken caught  fine kept  flips caught  false fires caught")
    for name, f in sig.items():
        if name.startswith("coverage"):
            continue
        g = gate_report(rows, f)
        if g:
            t, cb, fk, cf, cff, nf, nff = g
            print(f"   {name:<22} {t:>9.3f}  {cb:>13.0%}  {fk:>9.0%}  {cf:>12.0%}  {cff:>17.0%}")
    print(f"   ({nf} flips across {TRIGGER}, {nff} of them false fires)")
    print()

    print("By starting image, d_max (no mirror) AUC:")
    f = sig["d_max (no mirror)"]
    for base in ["clean", "smile", "surprised", "eyes_closed"]:
        rr = [r for r in rows if r["base"] == base]
        print(f"   {base:<12} {auc([f(r) for r in rr if r['err'] > BROKEN], [f(r) for r in rr if r['err'] <= BROKEN]):.2f}")


if __name__ == "__main__":
    main(sys.argv[1:])
