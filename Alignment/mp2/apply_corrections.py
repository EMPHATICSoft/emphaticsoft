#!/usr/bin/env python3
"""New SSD constants file = input constants + pede corrections (millepede.res).

Labels: station*1000 + plane*100 + sensor*10 + k, k = 1 dx, 2 dy, 3 dz (mm), 4 dphi (rad, written in degrees).
Every correction is added (the convention of the SingleTrackAlignment / SingleTrackAlignmentKalman modules of this
release). Sensors are matched by (station, plane, sensor), not by line order; sensors without a correction keep their
constants; labels >= 9000 (magnet 9001-9003, momentum scale 91xx) are ignored. Header/comment lines are kept.
Same result as mp2emph.sh + addalign.sh, but independent of the line order of the files.
Usage: apply_corrections.py <input constants> <millepede.res> <output constants>
"""
import math
import sys


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 1
    old, res, out = sys.argv[1:]
    corr = {}
    for line in open(res).read().splitlines()[1:]:
        f = line.split()
        if len(f) < 2 or not f[0].isdigit() or int(f[0]) >= 9000:
            continue
        label, value = int(f[0]), float(f[1])
        corr.setdefault((label // 1000, label // 100 % 10, label // 10 % 10), [0.] * 4)[label % 10 - 1] = value
    scale = (1., 1., 1., 180. / math.pi)
    lines = []
    for line in open(old).read().splitlines():
        f = line.split()
        if len(f) < 9 or line.lstrip().startswith("#"):
            lines.append(line)
            continue
        key = tuple(int(x) for x in f[:3])
        vals = [float(x) for x in f[3:9]]
        for k, c in enumerate(corr.get(key, [0.] * 4)):
            vals[k] += scale[k] * c
        lines.append("".join(f"{x:<15}" for x in f[:3]) + "".join(f"{v:<14.10f} " for v in vals))
    open(out, "w").write("\n".join(lines) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
