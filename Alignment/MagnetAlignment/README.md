# Aligning the SSDs and the magnet together

`align_ssds_and_magnet.sh` aligns the SSDs, the magnet (x, y, roll) and the beam-momentum scale in one fit.

## Why
At 120 GeV the tracks barely bend, so a 120 GeV alignment cannot see the magnet. Low-momentum runs (e.g. ±8 GeV)
bend through the magnet, and the two beam charges bend opposite ways. If the geometry is wrong, the magnet position
fitted from + runs differs from the one fitted from − runs: a **charge split**. The script uses 120 GeV runs (to pin
down the SSDs) and low-momentum runs of both charges (to see the magnet) in one fit, and checks the split at the end.

## Use
1. Copy `example.cfg` and fill in your runs, start constants, start magnet and the raw-data folder (`RAW_DIR`).
2. Run
   ```
   align_ssds_and_magnet.sh fit my.cfg       # the alignment; continues where it stopped if run again
   align_ssds_and_magnet.sh check my.cfg     # only the charge-split check, at START_CONSTANTS / START_MAGNET
   ```
   To change one setting for one run: `MAGNET_STEP=0.5 align_ssds_and_magnet.sh fit my.cfg`.
3. Results, in the folder named after the config:
   - `log.txt`: what happened; `passes.txt`: one line per pass (magnet corrections, momentum scale)
   - `result/constants.txt`, `result/magnet.txt`: the alignment
   - `result/charge_split.txt`: the magnet run by run, and + minus − (≈ 0 for a correct geometry)

All settings and their defaults are listed at the top of the script.

## What one pass does
1. Reconstruct the 120 GeV and the low-momentum runs with the current constants and magnet (`alignment_job.fcl`):
   one Mille record per track, with derivatives for the SSD offsets, the magnet and the momentum scale.
2. Fit all records in one pede job (`../mp2/steer_all.txt`, plus `FREE_LABELS` / `FIX_LABELS` and the twist
   constraint, see below).
3. Stop if every correction is smaller than its error; otherwise add the corrections to the constants
   (`../mp2/apply_corrections.py`), move the magnet by its step × its correction (each magnet parameter starts at `MAGNET_STEP` and halves its step
   when its correction changes sign), and do another pass.

Labels: station·1000 + plane·100 + sensor·10 + k (k = 1 dx, 2 dy, 3 dz, 4 dphi); magnet 9001 x, 9002 y, 9003 roll.
Every correction is added to the constants (global frame, since 2026-11).

## The twist weak mode
Rotating every station about the beam axis by an angle that grows linearly with z, and rolling the magnet to match,
leaves the tracks almost unchanged: the fit cannot determine this combination (a weak mode). One condition must remove
it. By default (`TWIST_CONSTRAINT=yes`) pede gets the constraint

    sum over sensors of (z_station - mean z) x (rotation correction) = 0

i.e. the corrections may not add a net twist along z (z from the GDML; the constraint is rebuilt in every pass). The
alternative is to fix one station's rotation (`TWIST_CONSTRAINT=no`, `FIX_LABELS="4004 4104"` for station 4).
The magnet roll depends on the choice (2026 ±8 GeV data: −62.1 mrad with the constraint, −67.8 mrad with station 4
fixed); x, y and the charge split do not (wiki: Twist weak-mode choice). Quote the condition with the roll.
