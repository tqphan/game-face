"""Summarises occlusion-lab --sweep CSVs (standard library only).

    python analyze_sweep.py sweep1.csv [sweep2.csv ...]

1. How far each region's blendshapes move from their uncovered values as
   coverage grows (err_group: the largest change of any blendshape in the
   region's group, 0..1).
2. Each method's score as coverage grows, per texture.
3. How well each method predicts that the blendshapes have gone wrong
   (err_group > BROKEN), which is what zeroing them should follow.
4. One-sided coverage: whether covering the image-left or image-right half
   moves the Left or the Right blendshapes.
"""

import csv
import statistics
import sys
from collections import defaultdict

BROKEN = 0.15
METHODS = ["skin", "seg", "ref"]
REGIONS = ["brow.right", "brow.left", "eye.right", "eye.left", "mouth"]


def load(paths):
    rows = []
    for p in paths:
        with open(p, newline="") as f:
            for r in csv.DictReader(f):
                if r["face"] != "1":
                    r["face"] = 0
                    rows.append(r)
                    continue
                r["face"] = 1
                for k in ["coverage", "err_group", "err_left", "err_right", "err_center", *METHODS]:
                    r[k] = float(r[k])
                r["bin"] = int(round(r["coverage"] * 10)) * 10
                rows.append(r)
    return rows


def pct(values, q):
    if not values:
        return float("nan")
    v = sorted(values)
    return v[min(len(v) - 1, int(q * len(v)))]


def auc(pos, neg):
    """P(score of a not-broken sample > score of a broken one)."""
    if not pos or not neg:
        return float("nan")
    neg_sorted = sorted(neg)
    import bisect
    wins = 0.0
    for p in pos:
        lo = bisect.bisect_left(neg_sorted, p)
        hi = bisect.bisect_right(neg_sorted, p)
        wins += lo + 0.5 * (hi - lo)
    return wins / (len(pos) * len(neg))


def best_threshold(ok, broken):
    cands = sorted(set(ok + broken))
    best = (0, 0.5, 0, 0)
    for i in range(len(cands)):
        t = cands[i] if i == 0 else (cands[i - 1] + cands[i]) / 2
        caught = sum(1 for b in broken if b < t) / len(broken)
        kept = sum(1 for o in ok if o >= t) / len(ok)
        bal = (caught + kept) / 2
        if bal > best[0]:
            best = (bal, t, caught, kept)
    return best


def main(paths):
    rows = load(paths)
    tracked = [r for r in rows if r["face"]]
    lost = len(rows) - len(tracked)
    print(f"{len(rows)} covered images, face lost in {lost}")
    by_bin_lost = defaultdict(lambda: [0, 0])
    for r in rows:
        if r["face"]:
            by_bin_lost[r["bin"]][0] += 1
    print()

    print("1. Blendshape error (largest change in the region's group) by coverage: median / 90th percentile")
    print("   " + "region".ljust(11) + "".join(f"{b:>11}%" for b in range(0, 101, 10)))
    for reg in REGIONS:
        line = "   " + reg.ljust(11)
        for b in range(0, 101, 10):
            v = [r["err_group"] for r in tracked if r["region"] == reg and r["bin"] == b]
            line += f"  {statistics.median(v):.2f}/{pct(v, 0.9):.2f}" if v else "           -"
        print(line)
    print()
    print("   ... split by the uncovered starting image (median error at 30% / 50% / 100% coverage)")
    for reg in REGIONS:
        parts = []
        for base in ["clean", "smile", "surprised", "eyes_closed"]:
            vals = []
            for b in (30, 50, 100):
                v = [r["err_group"] for r in tracked if r["region"] == reg and r["base"] == base and r["bin"] == b]
                vals.append(f"{statistics.median(v):.2f}" if v else " -  ")
            parts.append(f"{base} {'/'.join(vals)}")
        print("   " + reg.ljust(11) + "   ".join(parts))
    print()

    print("2. Method scores by coverage (median), per texture")
    for m in METHODS:
        print(f"   {m}")
        for tex in ["hand", "fabric", "flat"]:
            line = f"     {tex:<7}"
            for b in range(0, 101, 10):
                v = [r[m] for r in tracked if (r["texture"] == tex or r["bin"] == 0) and r["bin"] == b]
                line += f" {statistics.median(v):.2f}" if v else "    -"
            print(line)
    print("     (columns: 0%, 10%, ... 100% covered)")
    print()

    print(f"3. Predicting broken blendshapes (err_group > {BROKEN}) from each method's score")
    for m in METHODS:
        ok = [r[m] for r in tracked if r["err_group"] <= BROKEN]
        broken = [r[m] for r in tracked if r["err_group"] > BROKEN]
        bal, t, caught, kept = best_threshold(ok, broken)
        print(f"   {m:<5} AUC {auc(ok, broken):.2f}  best threshold {t:.2f}: broken caught {caught:.0%}, "
              f"fine kept {kept:.0%} ({len(broken)} broken, {len(ok)} fine)")
        for reg in REGIONS:
            okr = [r[m] for r in tracked if r["region"] == reg and r["err_group"] <= BROKEN]
            brr = [r[m] for r in tracked if r["region"] == reg and r["err_group"] > BROKEN]
            print(f"         {reg:<11} AUC {auc(okr, brr):.2f}  ({len(brr)} broken)")
    print()

    print("4. One-sided coverage at 50%: median change of the Left / Right blendshapes")
    for reg in REGIONS:
        for d in ["imgleft", "imgright"]:
            v = [r for r in tracked if r["region"] == reg and r["direction"] == d and r["bin"] == 50]
            if v:
                print(f"   {reg:<11} from {d:<8} Left {statistics.median(x['err_left'] for x in v):.2f}"
                      f"  Right {statistics.median(x['err_right'] for x in v):.2f}"
                      f"  other {statistics.median(x['err_center'] for x in v):.2f}")
    print()

    print("Most broken blendshapes (count of rows where it was the worst and err > BROKEN):")
    worst = defaultdict(int)
    for r in tracked:
        if r["err_group"] > BROKEN:
            worst[r["worst"]] += 1
    for name, n in sorted(worst.items(), key=lambda x: -x[1])[:12]:
        print(f"   {name:<20} {n}")


if __name__ == "__main__":
    main(sys.argv[1:])
