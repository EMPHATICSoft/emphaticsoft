#!/usr/bin/env python
"""Check SSD sensor orientations using a Mille binary written by SingleTrackAlignment.

For every hit SingleTrackAlignment stores, in the x-flipped alignment frame,
    residual r = n.t_ref - n.p    (t_ref: reference track, p: measured hit)
    local derivatives  (n_x, n_x*z, n_y, n_y*z)
    global derivatives (n_x, n_y, dz, -(along-strip coordinate of t_ref))
so the reference track, and from it each hit's measured coordinate m = n.p, can be
reconstructed. Per event, a straight line is drawn through the X and Y measurements of
two reference stations, and for every sensor the measured coordinate is regressed
against that line's prediction:
    slope ~ +1  orientation OK (the intercept is the misalignment)
    slope ~ -1  strip numbering runs the wrong way
    slope ~  0  sensor measures a different direction than the geometry says

Usage:  python checkMilleOrientation.py m004.bin [--max N] [--dump N]
"""
from __future__ import print_function, division
import math
import struct
import sys


def records(fname):
    with open(fname, "rb") as f:
        while True:
            head = f.read(4)
            if len(head) < 4:
                return
            length = struct.unpack("i", head)[0]
            nr = abs(length) // 2
            ftype = "d" if length < 0 else "f"
            fsize = 8 if length < 0 else 4
            floats = struct.unpack(ftype * nr, f.read(fsize * nr))
            ints = struct.unpack("i" * nr, f.read(4 * nr))
            yield floats, ints


def solve(a, b):
    """Gaussian elimination for a small dense system a x = b."""
    n = len(b)
    m = [list(a[i]) + [b[i]] for i in range(n)]
    for c in range(n):
        p = max(range(c, n), key=lambda r: abs(m[r][c]))
        if not abs(m[p][c]) > 1e-12:
            return None
        m[c], m[p] = m[p], m[c]
        for r in range(n):
            if r != c:
                f = m[r][c] / m[c][c]
                for k in range(c, n + 1):
                    m[r][k] -= f * m[c][k]
    return [m[i][n] / m[i][i] for i in range(n)]


def measurements(floats, ints):
    """Split a record into measurements: (r, locals{idx: val}, sigma, globals{label: val})."""
    out = []
    nr = len(ints)
    i = 1
    while i < nr:
        r = floats[i]
        i += 1
        loc = {}
        while i < nr and ints[i] != 0:
            loc[ints[i]] = floats[i]
            i += 1
        if i >= nr:
            break
        sigma = floats[i]
        i += 1
        glo = {}
        while i < nr and ints[i] != 0:
            glo[ints[i]] = floats[i]
            i += 1
        out.append((r, loc, sigma, glo))
    return out


def hits_of(floats, ints, why):
    hits = []
    for r, loc, sigma, glo in measurements(floats, ints):
        if not glo:
            why["no global labels"] = why.get("no global labels", 0) + 1
            continue
        nx, ny = loc.get(1, 0.), loc.get(3, 0.)
        norm = math.hypot(nx, ny)
        if norm < 0.5:
            why["bad local derivatives"] = why.get("bad local derivatives", 0) + 1
            continue
        z = (nx * loc.get(2, 0.) + ny * loc.get(4, 0.)) / (norm * norm)
        label = min(glo)
        along = -glo.get(label - label % 10 + 4, 0.)
        hits.append({"sensor": label // 10, "r": r, "nx": nx / norm, "ny": ny / norm,
                     "z": z, "along": along})
    if len(hits) < 4:
        why["fewer than 4 hits"] = why.get("fewer than 4 hits", 0) + 1
        return None
    # reference track t_ref(z) = (a + b z, c + d z) from the along-strip coordinates
    ata = [[0.0] * 4 for _ in range(4)]
    atb = [0.0] * 4
    for h in hits:
        row = (h["ny"], h["ny"] * h["z"], -h["nx"], -h["nx"] * h["z"])
        for j in range(4):
            atb[j] += row[j] * h["along"]
            for k in range(4):
                ata[j][k] += row[j] * row[k]
    ref = solve(ata, atb)
    if ref is None:
        why["reference track not solvable"] = why.get("reference track not solvable", 0) + 1
        return None
    a, b, c, d = ref
    for h in hits:
        tx, ty = a + b * h["z"], c + d * h["z"]
        h["m"] = h["nx"] * tx + h["ny"] * ty - h["r"]
    return hits


def name(sensor):
    return "%d_%d_%d" % (sensor // 100, (sensor // 10) % 10, sensor % 10)


def view(h):
    if abs(h["nx"]) > 0.9:
        return "X"
    if abs(h["ny"]) > 0.9:
        return "Y"
    return "D"   # diagonal (U or W)


def station_xy(hits, st):
    """x (with z) and y (with z) of a station from its X and Y planes."""
    x = y = None
    for h in hits:
        if h["sensor"] // 100 != st:
            continue
        v = view(h)
        if v == "X":
            x = (h["m"] / h["nx"], h["z"])
        elif v == "Y":
            y = (h["m"] / h["ny"], h["z"])
    return x, y


def main():
    args = sys.argv[1:]
    nmax, ndump = 10 ** 9, 0
    if "--max" in args:
        nmax = int(args[args.index("--max") + 1])
    if "--dump" in args:
        ndump = int(args[args.index("--dump") + 1])
    fname = args[0]
    refpairs = [(0, 3), (1, 2)]
    stats = dict((p, {}) for p in refpairs)
    why = {}
    nrec = 0
    for floats, ints in records(fname):
        nrec += 1
        if nrec > nmax:
            nrec -= 1
            break
        if nrec <= ndump:
            print("=== record %d: %d words, %d measurements" % (nrec, len(ints), len(measurements(floats, ints))))
            for r, loc, sigma, glo in measurements(floats, ints):
                print("  r=%10.4f sigma=%7.4f local=%s global=%s"
                      % (r, sigma, dict((k, round(v, 4)) for k, v in loc.items()),
                         dict((k, round(v, 4)) for k, v in glo.items())))
        hits = hits_of(floats, ints, why)
        if not hits:
            continue
        if nrec <= ndump:
            for h in hits:
                print("  sensor %s view %s z=%8.2f n=(%6.3f,%6.3f) along=%9.3f m=%9.3f"
                      % (name(h["sensor"]), view(h), h["z"], h["nx"], h["ny"], h["along"], h["m"]))
        for (s1, s2) in refpairs:
            x1, y1 = station_xy(hits, s1)
            x2, y2 = station_xy(hits, s2)
            if x1 is None or y1 is None or x2 is None or y2 is None:
                key = "no X/Y planes found for reference stations %d,%d" % (s1, s2)
                why[key] = why.get(key, 0) + 1
                continue
            for h in hits:
                px = x1[0] + (x2[0] - x1[0]) * (h["z"] - x1[1]) / (x2[1] - x1[1])
                py = y1[0] + (y2[0] - y1[0]) * (h["z"] - y1[1]) / (y2[1] - y1[1])
                pred = h["nx"] * px + h["ny"] * py
                s = stats[(s1, s2)].setdefault(h["sensor"], [0, 0., 0., 0., 0., 0., view(h)])
                s[0] += 1
                s[1] += pred
                s[2] += h["m"]
                s[3] += pred * pred
                s[4] += pred * h["m"]
                s[5] += h["m"] * h["m"]
    print("records read: %d" % nrec)
    for k in sorted(why):
        print("  skipped (%s): %d" % (k, why[k]))
    for pair in refpairs:
        print("\nReference line through the X/Y planes of stations %d and %d" % pair)
        print("  sensor  view  entries   pred spread[mm]   slope   intercept[mm]   rms about fit[mm]   verdict")
        for sensor in sorted(stats[pair]):
            n, sp, sm, spp, spm, smm, v = stats[pair][sensor]
            if n < 10:
                continue
            mp, mm = sp / n, sm / n
            vpp = spp / n - mp * mp
            vpm = spm / n - mp * mm
            vmm = smm / n - mm * mm
            if not vpp > 1e-12:
                print("  %-6s   %s   %6d   no spread in prediction" % (name(sensor), v, n))
                continue
            slope = vpm / vpp
            icpt = mm - slope * mp
            rms = math.sqrt(max(vmm - slope * vpm, 0.))
            st = sensor // 100
            if st in pair and v in "XY":
                verdict = "(reference)"
            elif slope > 0.8:
                verdict = "ok"
            elif slope < -0.8:
                verdict = "MIRRORED?"
            else:
                verdict = "WRONG DIRECTION?"
            print("  %-6s   %s   %6d   %10.3f      %7.3f    %10.3f        %9.3f        %s"
                  % (name(sensor), v, n, math.sqrt(vpp), slope, icpt, rms, verdict))


if __name__ == "__main__":
    main()
