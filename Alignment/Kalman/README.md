# Kalman SSD alignment

## Beam-profile alignment prototype

`BeamProfileAlign` is an experimental transverse pre-alignment analyzer. It
combines line-segment coordinates from sensors in each plane into a beam
profile. The means of planes whose sensors all have Tn fixed in the supplied
Kalman settings define a four-parameter trajectory, propagated using the
magnetic field and the configured reference charge and momentum. The mean
displacement from that trajectory gives one Tn correction per plane; the same
normal displacement is applied along each free sensor's own normal. Sensor
normals are oriented consistently within the plane, including when their
original sign conventions differ. A plane mixing fixed and free Tn
sensors is not supported.

**Do not use the generated constants as production alignment yet.** The
prototype has not passed a nominal-geometry null test: the selected profiles
can represent different track populations and can be biased by acceptance.
The output constants file is therefore disabled by default. The profile ROOT
histograms and per-plane means and corrections are still written.

The prototype applies KalmanAlign's region-count, upstream and minimum
measurement selection, but **does not yet apply its track chi-square or
innovation-pull cuts**. Profile entries count line segments, not necessarily
unique tracks, and histogram underflow/overflow are included in the computed
means. For sensors with different orientations or z positions, trajectory
predictions are calculated at each sensor's z and projected onto its normal,
then averaged using observed sensor counts. The reference fit uses the same
weighted prediction; its initial z and span use the weighted mean z.

Use [beamprofilealign_job.fcl](./beamprofilealign_job.fcl) as a starting point.
It includes [KalmanAlign.fcl](./KalmanAlign.fcl) before
[BeamProfileAlign.fcl](./BeamProfileAlign.fcl). The latter's `KalmanSettings`
is a copy of the Kalman configuration: override
`physics.analyzers.beamprofilealign.KalmanSettings.FixedParameters` to use a
different fixed set. Set `ReferenceMomentum` (GeV/c) and
`ReferenceChargeSign` (+1 or -1) to the reference beam. If explicitly enabled
with `OutputAlignFile`, the prototype writes constants composed with the
current AlignService transforms; run with AlignService enabled.

This directory contains the Kalman-based SSD alignment module, its parameter
and covariance code, configuration, tests, and iteration driver. It extends
the track propagation and filtering implementation in `KalmanReco`; the
alignment module itself is registered as `KalmanAlign`.

## Technique

The method is a sequential track-based alignment fit (B2):

1. For each selected track, `KTracker` performs a forward Kalman fit to the
   line-segment measurements. The module uses a refined fit to establish a
   linearization point, then makes a final pass with a diffuse track-state
   prior. An optional beam-momentum prior supplies external information on
   q/p.
2. Each scalar forward-filter innovation and its variance are treated as an
   alignment observation. Derivatives of the innovations with respect to the
   alignment parameters are propagated through the track fit.
3. `KAlignFilter` updates the alignment parameter means and the **full
   covariance matrix** recursively using the innovation observations.

The fitted sensor parameters are Tn (in-plane translation normal to the
strips), Tpar (translation along the strips), Tz (translation along the beam),
and Rz (rotation about the sensor center). Tilts are not fitted. The field-map
x and y translations can also be fitted. Tpar has no hit-position derivative;
without a strip-edge/acceptance observation it is prior-dominated, so it is
fixed by default.

The reported alignment parameters are corrections to the geometry currently
in use, including any constants loaded by `AlignService`. The output constants
file composes those corrections with the current constants. The output ROOT
tree contains the fitted parameter covariance and the covariance propagated
to the written sensor constants. The constants text file is ordered by
station, plane, then sensor; the text summary lists fitted parameters in the
same sensor order, with DOFs in parameter order and field parameters last.
The field translation is reported separately and must be supplied to the next
iteration.

Set `ChargeSign` to `+1` or `-1` to constrain the sign of q/p while fitting
its magnitude. In this mode the track filter uses `log(|q/p|)` as its fifth
state component, so the Gaussian updates and their covariance are in log
space; the filter remains a nonlinear, linearized approximation. If
`BeamMomentum` is not set, `InitialMomentum` sets the prior center in GeV/c
and `SeedSigmaLogQop` is the prior standard deviation in log space; these
parameters still express external momentum information.
If `BeamMomentum` is set, the final pass instead uses a log-space prior
centered on that momentum with standard deviation
`BeamMomentumSigma / BeamMomentum`. `ChargeSign: 0` retains the original
unconstrained q/p behavior.

## Build and tests

From the configured EMPHATICSoft build directory:

```sh
ninja KalmanReco KAlignFilter KalmanAlign_module BeamProfileAlign_module \
  test_alignment_linear_algebra test_KAlignFilter test_KAlignParameters \
  test_KAlignDerivatives test_KAlignConstants test_BeamProfileFit test_ktracker_sensitivity
ctest -R 'test_alignment_linear_algebra|test_KAlign|test_BeamProfileFit|test_ktracker_sensitivity' \
  --output-on-failure
python3 ../emphaticsoft/Alignment/Kalman/test/test_run_kalmanalign.py
```

`test_alignment_linear_algebra` checks the toy sequential-vs-batch linear
alignment calculation. The `test_KAlign*` tests cover the alignment filter,
parameter bookkeeping, derivatives, and constants/covariance composition.
`test_ktracker_sensitivity` checks the track sensitivity propagation,
including the magnetic-field translation.
The driver tests check interactive selection, preserving unselected constants,
and validation of the profile output.

`KTracker` applies field propagation whenever a step overlaps the field map,
including crossings of its z boundaries. Its RK4 integration uses a shortened
last step, supports either propagation direction, and fails if the configured
step limit is exceeded. These corrections affect all KTracker clients, so
results from earlier builds should not be assumed identical.

## Configure a job

Use [kalmanalign_job.fcl](./kalmanalign_job.fcl) as a starting point. It
schedules the required data-quality, spill, SSD-cluster, and track-segment
reconstruction modules before `KalmanAlign`. Check that:

- The line-segment and track-segment labels in
  [KalmanAlign.fcl](./KalmanAlign.fcl) match the producer labels in the job.
- `AlignService` is enabled when the job should load alignment constants.
  The example job explicitly sets `services.AlignService.IsDisabled: false`.
- `services.RunHistoryService.AlignFilename` names the initial constants file
  when overriding the run-history default. Do not disable `AlignService` for
  an iterative alignment run: each iteration must use the previous iteration's
  constants.
- The `FixedParameters` list is appropriate for the geometry and its station,
  plane, and sensor numbering. The example fixes the agreed gauge parameters
  and all Tpar values; review that list before using another geometry.
- `BeamMomentum` and `BeamMomentumSigma` describe a valid external beam
  momentum prior for the tracks being selected, if one is used. The example
  values are 120 GeV/c and 2 GeV/c.

The job needs the raw SSD data products expected by the reconstruction
producers. If the input contains only pre-made line segments, remove or adapt
the reconstruction stages and ensure both labels consumed by `KalmanAlign`
are present.

### Run without the external beam-momentum prior

Set `BeamMomentum` to a nonpositive value to disable the external
`BeamMomentum`/`BeamMomentumSigma` prior:

```fcl
physics.analyzers.kalmanalign.BeamMomentum: -1.
```

Add this override to the job FHiCL after the analyzer is configured, or pass
it to the iteration driver:

```sh
python3 Alignment/Kalman/scripts/run_kalmanalign.py \
  -c Alignment/Kalman/kalmanalign_job.fcl \
  -s input_files.txt -w kalmanalign_work \
  --final-chi2 20 --final-pull 10 \
  -e 'physics.analyzers.kalmanalign.BeamMomentum: -1.'
```

The final cuts above are examples and should be chosen for the data. With
`BeamMomentum <= 0`, `BeamMomentumSigma` is not used; setting the sigma to
zero alone does not disable the prior. The final track pass still has an
initial-state covariance: with `ChargeSign: 0`, its q/p width is controlled
by `SeedSigmaQop`. With `ChargeSign: +1` or `-1`, `InitialMomentum` and
`SeedSigmaLogQop` define a log-|q/p| prior, so the fit still contains momentum
information even without the external beam-momentum prior. Removing the
external prior can increase the degeneracy between field shifts and downstream
sensor translations.

The optional beam-profile step uses its own fixed reference momentum,
`--profile-momentum`, independently of the Kalman beam prior. Use
`--skip-beam-profile` if that reference trajectory is not desired.

## Run one job

After setting up the EMPHATICSoft runtime and building the module, run a small
sample first:

```sh
art -c Alignment/Kalman/kalmanalign_job.fcl -n 5000 input.root
```

Review the module's track/innovation counts, chi-square per innovation, and
the printed parameter values and uncertainties. Check the `KalmanAlign` tree
in the TFileService ROOT output for parameter labels, fitted values, sigma,
covariance, correlations, and the propagated constants covariance. The job
also writes `kalmanalign_constants.txt` and `kalmanalign_summary.txt` by
default; set `OutputAlignFile` or `OutputSummaryFile` to an empty string to
disable either output.

## Iterate to convergence

Once a single job is sensible, use the driver with the same input sample for
each iteration:

```sh
  python3 Alignment/Kalman/scripts/run_kalmanalign.py \
    -c Alignment/Kalman/kalmanalign_job.fcl \
  -s input_files.txt \
  -w kalmanalign_work \
  --max-iter 10 \
  --epsilon 0.1 \
  --final-chi2 20 \
  --final-pull 10 \
  --profile-momentum 120 \
  --profile-charge 1 \
  -n 20000
```

Pass one ROOT file as `-s input.root`, or a text file containing ROOT file
paths as `-s input_files.txt` (the driver then uses `art -S`). An initial
constants file may be supplied with `--align-file`; otherwise the job's
RunHistory configuration chooses it. Use repeatable `-e 'FHiCL: override'`
arguments to override job settings, for example to change the fixed-parameter
list for a controlled test.

The driver first runs `BeamProfileAlign` using the **same job FHiCL**,
input sample, AlignService constants, and effective Kalman settings (including
`-e` overrides). `--profile-momentum` and `--profile-charge` configure its
reference trajectory and default to 120 GeV/c and +1 respectively; set them
for the beam. The profile step displays the proposed Tn, dx and dy in mm for
each sensor. Enter space- or comma-separated `station:plane:sensor` IDs,
`all`, `none`, or `cancel`. Pressing Enter applies no corrections; an EOF or
`cancel` stops the workflow. Fixed or excluded sensors cannot be selected.
Sensors in the same plane share a profile estimate, but can be selected
individually. A unique `beamprofile_*` directory records the job log,
histograms, current and proposed constants, and selected starting constants.

Pass `--skip-beam-profile` to skip this job and its interactive prompt and
start directly with Kalman iterations. The first iteration uses `--align-file`
if supplied, otherwise the job's RunHistory configuration, and uses the
effective `FieldOffsetX` and `FieldOffsetY` from the job FHiCL and any `-e`
overrides. Its summary records these starting field offsets for subsequent
iterations. `--profile-momentum` and `--profile-charge` have no effect when
the profile step is skipped.

The profile method has **not passed a nominal-geometry null test** and may
propose large biased shifts; review the numbers and select none if they are
not trustworthy. It uses topology and measurement-count selection, but not
the Kalman track chi-square or innovation-pull cuts. AlignService must be
enabled so the selected constants can be applied.

By default the driver runs a **cut diagnostic pass** after the optional profile
step and before alignment. Supply `--final-chi2` and `--final-pull`: the
values above are examples, not calibrated recommendations. The diagnostic uses
the same input, starting geometry, field offset and track settings as iteration
1. It evaluates the track chi-square/ndof and the maximum absolute
innovation pull per track before applying either cut. Both come from the
final-pass forward innovations (the same ones that update the alignment):
chi-square is the sum of squared innovation pulls, and ndof is the number of
measurements minus 5 (minus 4 when the `BeamMomentum` prior is used). It does not update or
write alignment constants. `cutdiagnostic_*/tracks.txt` and the ROOT
`CutDiagnostics` tree contain the paired pre-cut values and sensor IDs;
`cut_report.txt` lists track counts and initial per-sensor acceptance.

The initial cuts use the smallest common nearest-rank marginal percentile
whose intersection retains at least `--cut-acceptance` of tracks with both
valid statistics (default 0.9). Ties can raise the actual acceptance. Events
failing topology, measurement, seed or fit requirements are not part of this
denominator; the diagnostic reports their counts. By default at least 20 valid
tracks are required; set `--min-diagnostic-tracks` to change this. Optional
`--max-initial-chi2` and `--max-initial-pull` safety caps cause a failure,
not silently reduced acceptance, if exceeded.

The initial cuts apply in iteration 1, linearly interpolate toward the supplied
final cuts, and reach them at `--final-cut-iteration` (default 3). The final
cuts must not be looser than the derived initial cuts, and `--max-iter` must
reach the final-cut iteration. Convergence is checked only after an iteration
with final cuts; zero accepted tracks are an error. Iteration summaries record
selection counts and per-sensor eligible, accepted, chi-square-rejected and
pull-rejected track counts. The latter are sequential: chi-square rejection
is evaluated before pull rejection. Use `--no-adaptive-cuts` to skip this pass
and preserve the cuts in the job FHiCL and `-e` overrides.

The acceptance target does not certify track quality or eliminate selection
bias. Inspect the distribution and per-sensor counts and validate the final
cuts with simulated and representative data. The track chi-square is a
selection statistic; it is calibrated as chi-square/ndof only to the extent
that the measurement errors and material model are.

Each iteration writes its own `art.log`, FHiCL, constants file, summary, and
ROOT output under `kalmanalign_work/iterNN/`. The driver feeds the output
constants file into the next job and accumulates the fitted field-map
translations. It stops when the largest `|correction|/sigma` is below
`--epsilon`, or when `--max-iter` is reached. It prints chi-square per
innovation for monitoring but does not currently use a chi-square-change
criterion. Inspect the final iteration's covariance and verify that the
alignment constants and field offsets are physically reasonable before
adopting them.

## Plot the covariance and correlation

The `KalmanAlign` tree in the `*_hist.root` file holds the covariance and
correlation matrices of the free parameters. The macro draws three 2D
histograms with the parameter labels on the axes: the covariance, the signed
square root `sign(C_ij)*sqrt(|C_ij|)` (diagonal = sigma, so small and large
entries are comparable; units are mm or rad), and the correlation:

```sh
root -l -b -q 'Alignment/Kalman/scripts/plot_covariance.C("kalmanalign_work/iter05/<name>_kalmanalign_hist.root", "cov_corr.pdf")'
```

Omit the second argument to just display the canvas. A third argument
(for example `"cov_corr.root"`) also writes the histograms `hCovariance`,
`hSignedSqrt` and `hCorrelation` and the canvas `cCov` to a ROOT file; the tree
name is an optional fourth argument.
