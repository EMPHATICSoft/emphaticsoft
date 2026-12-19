#!/usr/bin/env python3
"""Plot SSD hits against their track before and after alignment.

Reads two Mille binaries written by SingleTrackAlignment for the same run:
    BEFORE  the first pass of atonce.sh, shift0/m<run>_s0.bin. It was made with the
            blank template, so every hit sits at its sensor's nominal position.
    AFTER   the last pass, shift<N>/m<run>_s<N>.bin, made with the converged constants.
Each record is one track. checkMilleOrientation.py recovers every hit's sensor, z and
measured coordinate; a straight line is then fitted to the track's hits, and each hit's
residual is its distance from that line along the sensor's measured direction (taken
along +x for X, U and W sensors and along +y for Y sensors, in the detector frame).

The same tracks are compared before and after: records are matched between the files by
their hits' sensors and uncertainties, which come from the cluster widths and do not
depend on the alignment, and by the hit on sensor 0_0_0, which is fixed in every pass.

Writes four PNG files:
    <out>_track.png      one track before and after: its hits and fitted line in the
                         x-z and y-z views, and every hit's residual against z
    <out>_average.png    the same views averaged over all the tracks: the median of their
                         fitted lines with the middle 68% of tracks shaded, every sensor's
                         median hit drawn relative to that line, and every sensor's median
                         residual against z (bars: the spread of its residuals)
    <out>_sensors.png    median residual and spread of every sensor, before and after
    <out>_residuals.png  all residuals before and after, upstream and downstream of the magnet

Usage:  python3 plotAlignmentHits.py BEFORE.bin AFTER.bin [--out PREFIX] [--track N]
                                     [--fit all|upstream] [--magnet ZMIN ZMAX] [--max N]
    --track N   show the N-th matched track (default: a typical track that hits every station)
    --fit       fit the line to all hits (default), or to the stations upstream of the magnet
                only and extrapolate it downstream
    --magnet    z range of the magnet in mm (default 677.7 837.7, phase 1b)
"""
from __future__ import print_function, division
import argparse
import math
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from checkMilleOrientation import records, measurements, hits_of, solve, name, view  # noqa: E402

import matplotlib  # noqa: E402
matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402

BEFORE_COLOR = "#E08A3C"
AFTER_COLOR = "#2563A8"
LINE_COLOR = "#16202E"
MARKERS = {"X": "o", "Y": "s", "U": "^", "W": "v"}


def kind(h):
    """X, Y, U or W, from the measured direction in the detector frame (x not flipped)."""
    v = view(h)
    if v != "D":
        return v
    nx, ny = -h["nx"] * h["sgn"], h["ny"] * h["sgn"]
    return "U" if nx * ny > 0 else "W"


def load(fname, nmax):
    """Tracks of one Mille file: hits plus a key that identifies the event in any pass."""
    tracks, why = [], {}
    for k, (floats, ints) in enumerate(records(fname)):
        if k >= nmax:
            break
        hits = hits_of(floats, ints, why)
        if not hits:
            continue
        for h in hits:
            # measured direction in the detector frame is (-nx, ny); point it along +x, or +y for Y sensors
            nx, ny = -h["nx"], h["ny"]
            h["sgn"] = 1 if (nx > 0.3 or (abs(nx) <= 0.3 and ny > 0)) else -1
        key = tuple((min(glo) // 10, sigma) for r, loc, sigma, glo in measurements(floats, ints) if glo)
        m000 = [h["m"] for h in hits if h["sensor"] == 0]
        tracks.append({"record": k, "hits": hits, "key": key, "m000": m000[0] if m000 else None})
    for w in sorted(why):
        print("  %s: skipped %d records (%s)" % (os.path.basename(fname), why[w], w))
    return tracks


def fit(track, zmax):
    """Least-squares line x(z) = a + b z, y(z) = c + d z (Mille frame) through the hits with z < zmax."""
    ata = [[0.0] * 4 for _ in range(4)]
    atb = [0.0] * 4
    for h in track["hits"]:
        if h["z"] >= zmax:
            continue
        row = (h["nx"], h["nx"] * h["z"], h["ny"], h["ny"] * h["z"])
        for j in range(4):
            atb[j] += row[j] * h["m"]
            for i in range(4):
                ata[j][i] += row[j] * row[i]
    line = solve(ata, atb)
    if line is None:
        return False
    a, b, c, d = line
    track["line"] = line
    for h in track["hits"]:
        pred = h["nx"] * (a + b * h["z"]) + h["ny"] * (c + d * h["z"])
        h["res"] = h["sgn"] * (h["m"] - pred)
    track["rms"] = math.sqrt(sum(h["res"] ** 2 for h in track["hits"]) / len(track["hits"]))
    return True


def match(before, after):
    """Pairs (before, after) of the same event."""
    index = {}
    for t in after:
        index.setdefault(t["key"], []).append(t)
    pairs, used = [], set()
    for t in before:
        cands = [a for a in index.get(t["key"], []) if id(a) not in used]
        if t["m000"] is not None:
            cands = [a for a in cands if a["m000"] is not None and abs(a["m000"] - t["m000"]) < 0.01]
        if len(cands) == 1:
            used.add(id(cands[0]))
            pairs.append((t, cands[0]))
    return pairs


def complete(track):
    """True if every station has an X and a Y hit."""
    seen = set((h["sensor"] // 100, kind(h)) for h in track["hits"])
    stations = set(st for st, k in seen)
    return all((st, "X") in seen and (st, "Y") in seen for st in stations) and len(stations) >= 4


def robust(values):
    """Median and 1.4826 * median absolute deviation (a spread that ignores outliers)."""
    v = np.asarray(values)
    med = float(np.median(v))
    return med, 1.4826 * float(np.median(np.abs(v - med)))


def label(sensor, k):
    return "%s %s" % (name(sensor), k)


def draw_track(pair, same, magnet, fitlabel, title, out):
    fig, axes = plt.subplots(3, 2, figsize=(14, 11), sharex=True)
    zs = [h["z"] for t in pair for h in t["hits"]]
    zgrid = np.linspace(min(zs) - 30, max(zs) + 30, 2)
    limits = {}
    for row, coord in ((0, "X"), (1, "Y")):
        vals = []
        for t in pair:
            a, b, c, d = t["line"]
            for h in t["hits"]:
                if kind(h) == coord:
                    vals.append(h["m"] / (-h["nx"] if coord == "X" else h["ny"]))
            vals += list(-(a + b * zgrid) if coord == "X" else (c + d * zgrid))
        lo, hi = min(vals), max(vals)
        pad = 0.12 * (hi - lo) + 0.5
        limits[row] = (lo - pad, hi + pad)
    rmax = max(abs(h["res"]) for t in pair for h in t["hits"])
    limits[2] = (-1.2 * rmax - 0.01, 1.2 * rmax + 0.01)
    for col, (t, when, color) in enumerate(((pair[0], "Before alignment (first pass)", BEFORE_COLOR),
                                             (pair[1], "After alignment (last pass)", AFTER_COLOR))):
        a, b, c, d = t["line"]
        for row in range(3):
            ax = axes[row][col]
            ax.axvspan(magnet[0], magnet[1], color="#D9DEE5", alpha=0.6, lw=0)
            ax.set_ylim(*limits[row])
            ax.grid(alpha=0.3)
        ax = axes[0][col]
        ax.plot(zgrid, -(a + b * zgrid), color=LINE_COLOR, lw=1.2, label=fitlabel)
        ax = axes[1][col]
        ax.plot(zgrid, c + d * zgrid, color=LINE_COLOR, lw=1.2, label=fitlabel)
        axes[2][col].axhline(0, color=LINE_COLOR, lw=1.2)
        handles = {}
        for h in t["hits"]:
            k = kind(h)
            if k == "X":
                axes[0][col].plot(h["z"], h["m"] / -h["nx"], MARKERS[k], color=color, ms=8, mfc="none", mew=2)
            elif k == "Y":
                axes[1][col].plot(h["z"], h["m"] / h["ny"], MARKERS[k], color=color, ms=8, mfc="none", mew=2)
            handles[k], = axes[2][col].plot(h["z"], h["res"], MARKERS[k], color=color, ms=8, mfc="none", mew=2)
        order = [k for k in ("X", "Y", "U", "W") if k in handles]
        axes[2][col].legend([handles[k] for k in order], [k + " sensors" for k in order],
                            loc="upper left", fontsize=9, ncol=4)
        axes[0][col].set_title("%s\nx-z view: X sensors" % when, fontsize=12)
        axes[1][col].set_title("y-z view: Y sensors", fontsize=11)
        axes[2][col].set_title("Residual of every hit (RMS %.3f mm)" % t["rms"], fontsize=11)
        axes[2][col].set_xlabel("z (mm)")
        # station names along the top of the x-z view, the magnet along its bottom
        top = axes[0][col].get_xaxis_transform()
        for st in sorted(set(h["sensor"] // 100 for h in t["hits"])):
            zst = min(h["z"] for h in t["hits"] if h["sensor"] // 100 == st)
            axes[0][col].text(zst, 0.97, "St %d" % st, transform=top, ha="center", va="top", fontsize=9, color="#5F6B7A")
        axes[0][col].text(0.5 * (magnet[0] + magnet[1]), 0.03, "magnet", transform=top, ha="center", va="bottom",
                          fontsize=9, color="#5F6B7A")
    axes[0][0].set_ylabel("x (mm)")
    axes[1][0].set_ylabel("y (mm)")
    axes[2][0].set_ylabel("hit - track (mm)")
    axes[0][1].legend(loc="lower right", fontsize=9)
    note = "same track in both passes" if same else "no matching record found: two different tracks"
    fig.suptitle("%s: %s (records %d and %d)" % (title, note, pair[0]["record"], pair[1]["record"]), fontsize=13)
    fig.tight_layout(rect=(0, 0, 1, 0.96))
    fig.savefig(out, dpi=120)
    plt.close(fig)


def per_sensor(tracks):
    out = {}
    for t in tracks:
        for h in t["hits"]:
            out.setdefault(h["sensor"], {"kind": kind(h), "z": h["z"], "res": []})["res"].append(h["res"])
    return out


def draw_average(sets, same, magnet, fitlabel, title, out):
    """Like draw_track, but for all the tracks of each pass at once.

    The average track is the median of the fitted lines' four parameters. Each sensor's
    point is that line plus the sensor's median residual, so it shows where the sensor's
    hits sit on average relative to their own tracks; averaging the hit positions
    themselves would instead depend on which part of the beam each sensor covers.
    """
    fig, axes = plt.subplots(3, 2, figsize=(14, 11), sharex=True)
    prepared = []
    for tracks, when, color in sets:
        lines = np.array([t["line"] for t in tracks])
        sensors = dict((s, v) for s, v in per_sensor(tracks).items() if len(v["res"]) >= 5)
        for v in sensors.values():
            v["med"], v["spread"] = robust(v["res"])
        prepared.append([tracks, when, color, np.median(lines, axis=0), lines, sensors])
    zs = [v["z"] for p in prepared for v in p[5].values()]
    zgrid = np.linspace(min(zs) - 30, max(zs) + 30, 61)
    lo = {0: [], 1: [], 2: []}
    for p in prepared:
        a, b, c, d = p[3]
        lines = p[4]
        # every track's x and y along z (detector frame: x is flipped), and the middle 68% of them
        bx = np.percentile(-(lines[:, 0:1] + lines[:, 1:2] * zgrid), (16, 84), axis=0)
        by = np.percentile(lines[:, 2:3] + lines[:, 3:4] * zgrid, (16, 84), axis=0)
        p += [bx, by]
        lo[0] += list(bx.ravel())
        lo[1] += list(by.ravel())
        for v in p[5].values():
            if v["kind"] == "X":
                lo[0] += [-(a + b * v["z"]) + v["med"] + sg * v["spread"] for sg in (-1, 1)]
            elif v["kind"] == "Y":
                lo[1] += [c + d * v["z"] + v["med"] + sg * v["spread"] for sg in (-1, 1)]
            lo[2] += [v["med"] + sg * v["spread"] for sg in (-1, 1)]
    limits = {}
    for row in (0, 1):
        pad = 0.12 * (max(lo[row]) - min(lo[row])) + 0.5
        limits[row] = (min(lo[row]) - pad, max(lo[row]) + pad)
    rmax = max(abs(v) for v in lo[2])
    limits[2] = (-1.2 * rmax - 0.01, 1.2 * rmax + 0.01)
    for col, (tracks, when, color, (a, b, c, d), lines, sensors, bx, by) in enumerate(prepared):
        for row in range(3):
            ax = axes[row][col]
            ax.axvspan(magnet[0], magnet[1], color="#D9DEE5", alpha=0.6, lw=0)
            ax.set_ylim(*limits[row])
            ax.grid(alpha=0.3)
        axes[0][col].fill_between(zgrid, bx[0], bx[1], color=color, alpha=0.15, lw=0, label="middle 68% of tracks")
        axes[1][col].fill_between(zgrid, by[0], by[1], color=color, alpha=0.15, lw=0, label="middle 68% of tracks")
        axes[0][col].plot(zgrid, -(a + b * zgrid), color=LINE_COLOR, lw=1.2, label="median " + fitlabel)
        axes[1][col].plot(zgrid, c + d * zgrid, color=LINE_COLOR, lw=1.2, label="median " + fitlabel)
        axes[2][col].axhline(0, color=LINE_COLOR, lw=1.2)
        handles = {}
        for s in sorted(sensors):
            v = sensors[s]
            k, z = v["kind"], v["z"]
            style = dict(fmt=MARKERS[k], color=color, ms=8, mfc="none", mew=2, capsize=3, elinewidth=1)
            if k == "X":
                axes[0][col].errorbar(z, -(a + b * z) + v["med"], yerr=v["spread"], **style)
            elif k == "Y":
                axes[1][col].errorbar(z, c + d * z + v["med"], yerr=v["spread"], **style)
            handles[k] = axes[2][col].errorbar(z, v["med"], yerr=v["spread"], **style)
        order = [k for k in ("X", "Y", "U", "W") if k in handles]
        axes[2][col].legend([handles[k] for k in order], [k + " sensors" for k in order],
                            loc="upper left", fontsize=9, ncol=4)
        rms = math.sqrt(sum(v["med"] ** 2 for v in sensors.values()) / len(sensors))
        axes[0][col].set_title("%s, %d tracks\nx-z view: X sensors' median hit" % (when, len(tracks)), fontsize=12)
        axes[1][col].set_title("y-z view: Y sensors' median hit", fontsize=11)
        axes[2][col].set_title("Median residual of each sensor, bars: spread (RMS of the medians %.3f mm)" % rms,
                               fontsize=11)
        axes[2][col].set_xlabel("z (mm)")
        top = axes[0][col].get_xaxis_transform()
        for st in sorted(set(s // 100 for s in sensors)):
            zst = min(sensors[s]["z"] for s in sensors if s // 100 == st)
            axes[0][col].text(zst, 0.97, "St %d" % st, transform=top, ha="center", va="top", fontsize=9, color="#5F6B7A")
        axes[0][col].text(0.5 * (magnet[0] + magnet[1]), 0.03, "magnet", transform=top, ha="center", va="bottom",
                          fontsize=9, color="#5F6B7A")
    axes[0][0].set_ylabel("x (mm)")
    axes[1][0].set_ylabel("y (mm)")
    axes[2][0].set_ylabel("hit - track (mm)")
    axes[0][1].legend(loc="lower right", fontsize=9)
    note = "the same tracks in both passes" if same else "all tracks of each pass (too few could be matched)"
    fig.suptitle("%s: average of %s" % (title, note), fontsize=13)
    fig.tight_layout(rect=(0, 0, 1, 0.96))
    fig.savefig(out, dpi=120)
    plt.close(fig)


def draw_sensors(sb, sa, magnet, title, out):
    sensors = sorted(set(sb) | set(sa))
    xs = np.arange(len(sensors))
    fig, axes = plt.subplots(2, 1, figsize=(14, 9), sharex=True)
    for s_, color, dx, when in ((sb, BEFORE_COLOR, -0.15, "before"), (sa, AFTER_COLOR, 0.15, "after")):
        meds, wids, xx = [], [], []
        for i, s in enumerate(sensors):
            if s in s_ and len(s_[s]["res"]) >= 5:
                m, w = robust(s_[s]["res"])
                meds.append(m)
                wids.append(w)
                xx.append(i + dx)
        axes[0].errorbar(xx, meds, yerr=wids, fmt="o", color=color, ms=6, capsize=3, label=when + " alignment")
        axes[1].plot(xx, wids, "o", color=color, ms=7, label=when + " alignment")
    axes[0].axhline(0, color=LINE_COLOR, lw=1)
    axes[0].set_ylabel("median residual (mm)\nbars: spread")
    axes[0].set_title("%s: residual of each sensor's hits from the fitted track" % title, fontsize=13)
    axes[1].set_yscale("log")
    axes[1].set_ylabel("spread of residuals (mm)\n1.4826 x median abs. deviation")
    kinds = dict((s, (sb.get(s) or sa.get(s))["kind"]) for s in sensors)
    axes[1].set_xticks(xs)
    axes[1].set_xticklabels([label(s, kinds[s]) for s in sensors], rotation=60, ha="right", fontsize=10)
    downstream = [i for i, s in enumerate(sensors) if (sb.get(s) or sa.get(s))["z"] > magnet[0]]
    for ax in axes:
        ax.grid(alpha=0.3)
        ax.legend(fontsize=10)
        if downstream and downstream[0] > 0:
            ax.axvline(downstream[0] - 0.5, color="#5F6B7A", lw=1, ls="--")
    if downstream and downstream[0] > 0:
        axes[0].text(downstream[0] - 0.4, 0.03, "behind the magnet", transform=axes[0].get_xaxis_transform(),
                     fontsize=9, color="#5F6B7A")
    fig.tight_layout()
    fig.savefig(out, dpi=120)
    plt.close(fig)


def draw_hists(before, after, zsplit, title, out):
    fig, axes = plt.subplots(1, 2, figsize=(14, 5.5))
    for ax, region, sel in ((axes[0], "upstream of the magnet", lambda z: z < zsplit),
                            (axes[1], "downstream of the magnet", lambda z: z >= zsplit)):
        rb = [h["res"] for t in before for h in t["hits"] if sel(h["z"])]
        ra = [h["res"] for t in after for h in t["hits"] if sel(h["z"])]
        if not rb and not ra:
            continue
        span = float(np.percentile(np.abs(rb + ra), 99.5)) * 1.1 + 0.01
        bins = np.linspace(-span, span, 201)
        for r, color, when in ((rb, BEFORE_COLOR, "before"), (ra, AFTER_COLOR, "after")):
            if r:
                med, wid = robust(r)
                ax.hist(r, bins=bins, histtype="step", lw=2, color=color,
                        label="%s: median %.3f mm, spread %.3f mm" % (when, med, wid))
        ax.set_yscale("log")
        ax.set_xlabel("hit - track (mm)")
        ax.set_ylabel("hits")
        ax.set_title("%s, %s" % (title, region), fontsize=12)
        ax.legend(fontsize=9, loc="upper left")
        ax.grid(alpha=0.3)
    fig.tight_layout()
    fig.savefig(out, dpi=120)
    plt.close(fig)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("before")
    ap.add_argument("after")
    ap.add_argument("--out", help="prefix of the PNG files (default: hits_<run>)")
    ap.add_argument("--track", type=int, default=-1, help="show the N-th matched track")
    ap.add_argument("--fit", choices=("all", "upstream"), default="all")
    ap.add_argument("--magnet", type=float, nargs=2, default=(677.7, 837.7), metavar=("ZMIN", "ZMAX"))
    ap.add_argument("--max", type=int, default=10 ** 9, help="read at most this many records per file")
    args = ap.parse_args()

    run = re.search(r"m(\d+)_s(\d+)\.bin$", os.path.basename(args.after))
    title = "Run %s" % run.group(1) if run else os.path.basename(args.after)
    out = args.out or ("hits_%s" % run.group(1) if run else "hits")
    zmax = args.magnet[0] if args.fit == "upstream" else 1e9

    print("Reading %s" % args.before)
    before = [t for t in load(args.before, args.max) if fit(t, zmax)]
    print("Reading %s" % args.after)
    after = [t for t in load(args.after, args.max) if fit(t, zmax)]
    print("tracks with a fitted line: %d before, %d after" % (len(before), len(after)))
    if not before or not after:
        sys.exit("nothing to plot")

    pairs = match(before, after)
    print("matched %d tracks between the two passes" % len(pairs))
    if pairs:
        if args.track >= 0:
            pair = pairs[min(args.track, len(pairs) - 1)]
        else:
            good = [p for p in pairs if complete(p[0]) and complete(p[1])] or pairs
            typical = float(np.median([p[1]["rms"] for p in good]))
            pair = min(good, key=lambda p: abs(p[1]["rms"] - typical))
        same = True
    else:
        pick = lambda ts: min(ts, key=lambda t: abs(t["rms"] - float(np.median([u["rms"] for u in ts]))))
        pair, same = (pick(before), pick(after)), False
    print("track shown: record %d before, record %d after; residual RMS %.3f -> %.3f mm"
          % (pair[0]["record"], pair[1]["record"], pair[0]["rms"], pair[1]["rms"]))

    # compare the same tracks when they could be matched
    tb, ta = ([p[0] for p in pairs], [p[1] for p in pairs]) if len(pairs) >= 100 else (before, after)
    sb, sa = per_sensor(tb), per_sensor(ta)
    print("\n  sensor  view  hits   before: median  spread    after: median  spread   (mm)")
    for s in sorted(set(sb) | set(sa)):
        k = (sb.get(s) or sa.get(s))["kind"]
        mb, wb = robust(sb[s]["res"]) if s in sb else (float("nan"),) * 2
        ma, wa = robust(sa[s]["res"]) if s in sa else (float("nan"),) * 2
        n = len(sa[s]["res"]) if s in sa else 0
        print("  %-6s   %s  %6d   %13.3f %7.3f   %13.3f %7.3f" % (name(s), k, n, mb, wb, ma, wa))

    fitlabel = "track fitted to all hits" if args.fit == "all" else "track fitted upstream of the magnet"
    draw_track(pair, same, args.magnet, fitlabel, title, out + "_track.png")
    draw_average(((tb, "Before alignment (first pass)", BEFORE_COLOR), (ta, "After alignment (last pass)", AFTER_COLOR)),
                 len(pairs) >= 100, args.magnet, fitlabel, title, out + "_average.png")
    draw_sensors(sb, sa, args.magnet, title, out + "_sensors.png")
    draw_hists(tb, ta, 0.5 * (args.magnet[0] + args.magnet[1]), title, out + "_residuals.png")
    print("\nwrote %s_track.png, %s_average.png, %s_sensors.png and %s_residuals.png" % (out, out, out, out))


if __name__ == "__main__":
    main()
