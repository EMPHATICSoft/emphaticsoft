#!/usr/bin/env python3
"""Optionally review beam-profile corrections, then iterate KalmanAlign art jobs.

By default, the first art job produces beam-profile estimates and prompts for
sensor IDs to apply; --skip-beam-profile skips that job and prompt. Each
iteration then runs art with a generated fcl that includes the user's job fcl
plus overrides: the constants file from the previous iteration
(RunHistoryService AlignFilename) and the accumulated field-map offset. The
module writes a constants file (new transform = current + fitted correction)
and a text summary (fitted correction, sigma, chi2/innovation). Converged
when max |correction|/sigma < --epsilon over all free parameters.

Example:
  run_kalmanalign.py -c kalmanalign_job.fcl -s files.txt -w work \
      --max-iter 10 --epsilon 0.1 [--align-file start_constants.txt] \
      --final-chi2 CUT --final-pull CUT \
      [--skip-beam-profile] [--profile-momentum 120 --profile-charge 1] \
      [-e 'physics.analyzers.kalmanalign.FixedParameters: ["1:0:*:*"]']
"""
import argparse
import json
import math
import os
import subprocess
import sys
import tempfile


def fcl_string(value):
    return json.dumps(value)


def read_constants(path):
    constants = {}
    with open(path) as stream:
        for number, line in enumerate(stream, 1):
            fields = line.split()
            if not fields or fields[0].startswith('#'):
                continue
            if len(fields) != 9:
                raise ValueError('%s:%d: expected nine columns' % (path, number))
            key = tuple(int(value) for value in fields[:3])
            values = [float(value) for value in fields[3:]]
            if key in constants or not all(math.isfinite(value) for value in values):
                raise ValueError('%s:%d: duplicate sensor or non-finite value' % (path, number))
            constants[key] = (line.rstrip('\n'), values)
    if not constants:
        raise ValueError('%s: no sensor constants' % path)
    return constants


def read_proposals(path):
    proposals = {}
    field = {}
    with open(path) as stream:
        for number, line in enumerate(stream, 1):
            fields = line.split()
            if not fields:
                continue
            if fields[0] == '#' and len(fields) == 3 and fields[1] in (
                    'field_offset_x', 'field_offset_y'):
                if fields[1] in field:
                    raise ValueError('%s:%d: duplicate field offset' % (path, number))
                field[fields[1]] = float(fields[2])
                continue
            if fields[0].startswith('#'):
                continue
            if len(fields) != 7:
                raise ValueError('%s:%d: expected seven columns' % (path, number))
            key = tuple(int(value) for value in fields[:3])
            status = fields[3]
            shifts = tuple(float(value) for value in fields[4:])
            if (key in proposals or status not in ('free', 'fixed', 'excluded') or
                    not all(math.isfinite(value) for value in shifts)):
                raise ValueError('%s:%d: invalid proposal' % (path, number))
            if status != 'free' and any(shifts):
                raise ValueError('%s:%d: fixed or excluded sensor has a shift' % (path, number))
            proposals[key] = (status, shifts)
    if not proposals:
        raise ValueError('%s: no sensor proposals' % path)
    if set(field) != {'field_offset_x', 'field_offset_y'} or not all(
            math.isfinite(value) for value in field.values()):
        raise ValueError('%s: missing or invalid field offsets' % path)
    return proposals, [field['field_offset_x'], field['field_offset_y']]


def choose_sensors(proposals):
    eligible = {key for key, (status, _) in proposals.items() if status == 'free'}
    print('\nWARNING: beam-profile estimates have not passed the nominal-geometry '
          'null test; review them before applying any corrections.')
    print('sensor          status       Tn (mm)      dx (mm)      dy (mm)')
    for key, (status, shifts) in sorted(proposals.items()):
        print('%-15s %-9s %12.6g %12.6g %12.6g' %
              (':'.join(map(str, key)), status, *shifts))
    print('Sensors in the same plane share one estimated correction.')
    while True:
        try:
            answer = input('Apply sensor IDs (e.g. 3:2:0 5:0:1), all, '
                           'none [default], or cancel: ').strip()
        except EOFError as exc:
            raise RuntimeError('No selection received; alignment cancelled') from exc
        if not answer or answer.lower() == 'none':
            return set()
        if answer.lower() in ('cancel', 'quit', 'q'):
            raise RuntimeError('Alignment cancelled by user')
        if answer.lower() == 'all':
            return eligible
        try:
            selected = set()
            for value in answer.replace(',', ' ').split():
                parts = value.split(':')
                if len(parts) != 3:
                    raise ValueError()
                selected.add(tuple(int(part) for part in parts))
        except ValueError:
            print('Invalid selection; use station:plane:sensor IDs.')
            continue
        if not selected or not selected <= eligible:
            print('Select only listed free sensors; fixed, excluded and unknown sensors cannot be selected.')
            continue
        return selected


def write_selected_constants(baseline, proposed, proposals, selected, output):
    if set(baseline) != set(proposed) or set(baseline) != set(proposals):
        raise ValueError('Profile baseline, proposed constants and sensor list do not match')
    for key in baseline:
        before, after = baseline[key][1], proposed[key][1]
        status, shifts = proposals[key]
        expected = [shifts[1], shifts[2], 0.]
        for index in range(3):
            if not math.isclose(after[index] - before[index], expected[index],
                                rel_tol=1.e-4, abs_tol=2.e-5):
                raise ValueError('Profile output translation mismatch for %s' % (key,))
        if after[3:] != before[3:]:
            raise ValueError('Profile output unexpectedly changes rotation for %s' % (key,))
        if key in selected and status != 'free':
            raise ValueError('Cannot apply a fixed or excluded sensor: %s' % (key,))
    if not selected <= set(baseline):
        raise ValueError('Unknown sensor selection')
    with open(output, 'x') as stream:
        for key in sorted(baseline):
            stream.write((proposed if key in selected else baseline)[key][0] + '\n')


def run_art(fcl, source, nevents, directory):
    cmd = ['art', '-c', fcl]
    cmd += ['-S', source] if source.endswith(('.txt', '.list')) else [source]
    if nevents is not None:
        cmd += ['-n', str(nevents)]
    with open(os.path.join(directory, 'art.log'), 'w') as log:
        return subprocess.call(cmd, cwd=directory, stdout=log, stderr=subprocess.STDOUT)


def run_profile(args, config, align_file, prefix):
    directory = tempfile.mkdtemp(prefix='beamprofile_', dir=os.path.abspath(args.workdir))
    baseline = os.path.join(directory, 'baseline.txt')
    proposed = os.path.join(directory, 'proposed.txt')
    proposal_file = os.path.join(directory, 'proposals.txt')
    selected_file = os.path.join(directory, 'selected_constants.txt')
    fcl = os.path.join(directory, 'job.fcl')
    with open(fcl, 'w') as stream:
        stream.write('#include %s\n' % fcl_string(config))
        for line in args.extra:
            stream.write(line + '\n')
        if align_file:
            stream.write('services.RunHistoryService.AlignFilename: %s\n' % fcl_string(align_file))
        # Snapshot the effective Kalman table before replacing the module.
        stream.write('%sKalmanSettings: @local::physics.analyzers.%s\n' % (prefix, args.module))
        stream.write('%smodule_type: BeamProfileAlign\n' % prefix)
        stream.write('%sReferenceMomentum: %.17g\n' % (prefix, args.profile_momentum))
        stream.write('%sReferenceChargeSign: %d\n' % (prefix, args.profile_charge))
        stream.write('%sOutputAlignFile: %s\n' % (prefix, fcl_string(proposed)))
        stream.write('%sOutputBaselineFile: %s\n' % (prefix, fcl_string(baseline)))
        stream.write('%sOutputProposalFile: %s\n' % (prefix, fcl_string(proposal_file)))
    print('Beam-profile job: %s (reference momentum %.6g GeV/c, charge %+d)' %
          (directory, args.profile_momentum, args.profile_charge), flush=True)
    rc = run_art(fcl, os.path.abspath(args.source), args.nevents, directory)
    if rc:
        raise RuntimeError('Beam-profile art job failed (rc=%d); see %s/art.log' % (rc, directory))
    baseline_data = read_constants(baseline)
    proposed_data = read_constants(proposed)
    proposals, field = read_proposals(proposal_file)
    selected = choose_sensors(proposals)
    write_selected_constants(baseline_data, proposed_data, proposals, selected, selected_file)
    print('Applying %d sensor corrections; starting constants: %s' %
          (len(selected), selected_file), flush=True)
    return selected_file, field


def read_summary(path):
    header, params = {}, []
    with open(path) as f:
        for line in f:
            if line.startswith('##'):
                continue
            tok = line.split()
            if not tok:
                continue
            if tok[0] == '#':
                header[tok[1]] = float(tok[2])
            else:
                params.append((tok[0], float(tok[1]), float(tok[2])))
    return header, params


def derive_cuts(tracks, fraction):
    if not tracks or not 0. < fraction <= 1.:
        raise ValueError('cut diagnostic requires tracks and an acceptance in (0, 1]')
    chi = sorted(track[0] for track in tracks)
    pull = sorted(track[1] for track in tracks)
    low, high = 0, len(tracks) - 1
    while low < high:
        mid = (low + high) // 2
        accepted = sum(c <= chi[mid] and p <= pull[mid] for c, p, _ in tracks)
        if accepted / len(tracks) >= fraction:
            high = mid
        else:
            low = mid + 1
    return chi[low], pull[low]


def read_cut_diagnostics(path):
    tracks, counts = [], {}
    with open(path) as stream:
        for number, line in enumerate(stream, 1):
            fields = line.split()
            if not fields:
                continue
            if fields[0] == '#':
                if len(fields) != 3 or fields[1] in counts:
                    raise ValueError('%s:%d: invalid diagnostic metadata' % (path, number))
                counts[fields[1]] = float(fields[2])
            elif fields[0] == 'track' and len(fields) >= 4:
                chi, pull = float(fields[1]), float(fields[2])
                if not all(math.isfinite(x) and x >= 0. for x in (chi, pull)):
                    raise ValueError('%s:%d: invalid track statistics' % (path, number))
                sensors = fields[3:]
                if len(set(sensors)) != len(sensors):
                    raise ValueError('%s:%d: duplicate sensor' % (path, number))
                for sensor in sensors:
                    parts = sensor.split(':')
                    if len(parts) != 3 or any(not part.isdigit() for part in parts):
                        raise ValueError('%s:%d: invalid sensor identifier' % (path, number))
                tracks.append((chi, pull, sensors))
            else:
                raise ValueError('%s:%d: invalid diagnostic record' % (path, number))
    if counts.get('valid', 0) != len(tracks):
        raise ValueError('diagnostic valid-track count does not match records')
    if not all(key in counts and math.isfinite(counts[key])
               for key in ('events', 'field_offset_x', 'field_offset_y')):
        raise ValueError('diagnostic is missing valid metadata')
    return tracks, counts


def run_cut_diagnostics(args, config, align_file, field, prefix):
    directory = tempfile.mkdtemp(prefix='cutdiagnostic_', dir=os.path.abspath(args.workdir))
    output = os.path.join(directory, 'tracks.txt')
    fcl = os.path.join(directory, 'job.fcl')
    with open(fcl, 'w') as stream:
        stream.write('#include %s\n' % fcl_string(config))
        for line in args.extra:
            stream.write(line + '\n')
        if align_file:
            stream.write('services.RunHistoryService.AlignFilename: %s\n' % fcl_string(align_file))
        if field is not None:
            stream.write('%sFieldOffsetX: %.17g\n' % (prefix, field[0]))
            stream.write('%sFieldOffsetY: %.17g\n' % (prefix, field[1]))
        stream.write('%sOutputCutDiagnostics: %s\n' % (prefix, fcl_string(output)))
        stream.write('%sOutputAlignFile: ""\n%sOutputSummaryFile: ""\n' % (prefix, prefix))
    print('Cut diagnostic job: %s' % directory, flush=True)
    rc = run_art(fcl, os.path.abspath(args.source), args.nevents, directory)
    if rc:
        raise RuntimeError('cut diagnostic art job failed (rc=%d); see %s/art.log' % (rc, directory))
    tracks, counts = read_cut_diagnostics(output)
    if len(tracks) < args.min_diagnostic_tracks:
        raise ValueError('only %d valid diagnostic tracks; minimum is %d' %
                         (len(tracks), args.min_diagnostic_tracks))
    cuts = derive_cuts(tracks, args.cut_acceptance)
    for label, cut, final, cap in zip(
            ('chi2/ndof', 'maximum pull'), cuts,
            (args.final_chi2, args.final_pull),
            (args.max_initial_chi2, args.max_initial_pull)):
        if final > cut:
            raise ValueError('final %s cut %.6g exceeds derived initial cut %.6g' %
                             (label, final, cut))
        if cap is not None and cut > cap:
            raise ValueError('derived initial %s cut %.6g exceeds safety cap %.6g' %
                             (label, cut, cap))
    accepted = sum(chi <= cuts[0] and pull <= cuts[1] for chi, pull, _ in tracks)
    sensor_counts = {}
    for chi, pull, sensors in tracks:
        for sensor in sensors:
            eligible, passed = sensor_counts.get(sensor, (0, 0))
            sensor_counts[sensor] = (eligible + 1,
                                     passed + (chi <= cuts[0] and pull <= cuts[1]))
    with open(os.path.join(directory, 'cut_report.txt'), 'w') as report:
        report.write('initial chi2/ndof %.17g\ninitial max pull %.17g\n' % cuts)
        report.write('joint acceptance %d/%d = %.6f\n' %
                     (accepted, len(tracks), accepted / len(tracks)))
        for key in sorted(counts):
            report.write('%s %.17g\n' % (key, counts[key]))
        report.write('sensor eligible accepted\n')
        for sensor, (eligible, passed) in sorted(sensor_counts.items()):
            report.write('%s %d %d\n' % (sensor, eligible, passed))
    print('  initial cuts: chi2/ndof=%.6g max pull=%.6g; joint acceptance %d/%d (%.2f%%)' %
          (cuts[0], cuts[1], accepted, len(tracks), 100. * accepted / len(tracks)), flush=True)
    print('  diagnostic counts and per-sensor acceptance: %s/cut_report.txt' % directory,
          flush=True)
    return cuts, [counts['field_offset_x'], counts['field_offset_y']]


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('-c', '--config', required=True,
                    help='art fcl file: a path, or a name found via FHICL_FILE_PATH')
    ap.add_argument('-s', '--source', required=True,
                    help='input ROOT file, or a text file list (art -S)')
    ap.add_argument('-w', '--workdir', default='kalmanalign_work')
    ap.add_argument('-n', '--nevents', type=int, default=None)
    ap.add_argument('--max-iter', type=int, default=10)
    ap.add_argument('--epsilon', type=float, default=0.1,
                    help='converged when |dalpha| < epsilon * sigma')
    ap.add_argument('--align-file', default='',
                    help='starting constants file (default: the one chosen by RunHistory)')
    ap.add_argument('-e', '--extra', action='append', default=[],
                    help='extra fcl override line, appended to every job fcl')
    ap.add_argument('--module', default='kalmanalign',
                    help='label of the analyzer in the fcl')
    ap.add_argument('--skip-beam-profile', action='store_true',
                    help='skip the beam-profile job and interactive selection')
    ap.add_argument('--no-adaptive-cuts', action='store_true',
                    help='skip cut diagnostics and use the job FHiCL cuts unchanged')
    ap.add_argument('--final-chi2', type=float, help='final maximum track chi2/ndof')
    ap.add_argument('--final-pull', type=float, help='final maximum absolute innovation pull')
    ap.add_argument('--cut-acceptance', type=float, default=0.9,
                    help='initial joint diagnostic-track acceptance fraction (default 0.9)')
    ap.add_argument('--final-cut-iteration', type=int, default=3,
                    help='first iteration with final cuts (default 3)')
    ap.add_argument('--min-diagnostic-tracks', type=int, default=20,
                    help='minimum valid tracks for deriving initial cuts (default 20)')
    ap.add_argument('--max-initial-chi2', type=float,
                    help='optional safety cap on the derived initial chi2/ndof cut')
    ap.add_argument('--max-initial-pull', type=float,
                    help='optional safety cap on the derived initial pull cut')
    ap.add_argument('--profile-momentum', type=float, default=120.,
                    help='reference momentum for beam-profile propagation (GeV/c)')
    ap.add_argument('--profile-charge', type=int, choices=(-1, 1), default=1,
                    help='charge sign for beam-profile propagation')
    args = ap.parse_args()

    if not math.isfinite(args.profile_momentum) or args.profile_momentum <= 0:
        ap.error('--profile-momentum must be positive and finite')
    if args.max_iter < 1:
        ap.error('--max-iter must be positive')
    if not args.no_adaptive_cuts:
        for name, value in (('--final-chi2', args.final_chi2), ('--final-pull', args.final_pull)):
            if value is None or not math.isfinite(value) or value <= 0.:
                ap.error('%s must be supplied as a positive finite number with adaptive cuts' % name)
        if not math.isfinite(args.cut_acceptance) or not 0. < args.cut_acceptance <= 1.:
            ap.error('--cut-acceptance must be in (0, 1]')
        if args.final_cut_iteration < 2 or args.max_iter < args.final_cut_iteration:
            ap.error('--final-cut-iteration must be at least 2 and no greater than --max-iter')
        if args.min_diagnostic_tracks < 1:
            ap.error('--min-diagnostic-tracks must be positive')
        for name, value in (('--max-initial-chi2', args.max_initial_chi2),
                            ('--max-initial-pull', args.max_initial_pull)):
            if value is not None and (not math.isfinite(value) or value <= 0.):
                ap.error('%s must be positive and finite' % name)
    os.makedirs(args.workdir, exist_ok=True)
    # A config that exists as a file is used by absolute path; otherwise it is
    # a name to be found through FHICL_FILE_PATH, as art itself does.
    config = (os.path.abspath(args.config) if os.path.isfile(args.config)
              else args.config)
    align_file = os.path.abspath(args.align_file) if args.align_file else ''
    field = None
    prefix = 'physics.analyzers.%s.' % args.module

    if not args.skip_beam_profile:
        try:
            align_file, field = run_profile(args, config, align_file, prefix)
        except (OSError, ValueError, RuntimeError) as exc:
            print('Beam-profile step failed: %s' % exc, file=sys.stderr)
            return 1

    initial_cuts = None
    if not args.no_adaptive_cuts:
        try:
            initial_cuts, field = run_cut_diagnostics(args, config, align_file, field, prefix)
        except (OSError, ValueError, RuntimeError) as exc:
            print('Cut diagnostic step failed: %s' % exc, file=sys.stderr)
            return 1

    for it in range(1, args.max_iter + 1):
        d = os.path.abspath(os.path.join(args.workdir, 'iter%02d' % it))
        os.makedirs(d, exist_ok=True)
        constants = os.path.join(d, 'constants.txt')
        summary = os.path.join(d, 'summary.txt')
        fcl = os.path.join(d, 'job.fcl')
        with open(fcl, 'w') as f:
            f.write('#include %s\n' % fcl_string(config))
            for line in args.extra:
                f.write(line + '\n')
            if align_file:
                f.write('services.RunHistoryService.AlignFilename: %s\n' % fcl_string(align_file))
            f.write('%sOutputAlignFile: %s\n' % (prefix, fcl_string(constants)))
            f.write('%sOutputSummaryFile: %s\n' % (prefix, fcl_string(summary)))
            f.write('%sOutputCutDiagnostics: ""\n' % prefix)
            if initial_cuts is not None:
                progress = min(1., (it - 1) / (args.final_cut_iteration - 1))
                cuts = tuple(initial + progress * (final - initial)
                             for initial, final in zip(initial_cuts,
                                                       (args.final_chi2, args.final_pull)))
                f.write('%sMaxChi2PerNdof: %.17g\n' % (prefix, cuts[0]))
                f.write('%sMaxInnovationPull: %.17g\n' % (prefix, cuts[1]))
            if field is not None:
                f.write('%sFieldOffsetX: %.17g\n' % (prefix, field[0]))
                f.write('%sFieldOffsetY: %.17g\n' % (prefix, field[1]))

        src = os.path.abspath(args.source)
        print('Iteration %d: %s' % (it, d), flush=True)
        rc = run_art(fcl, src, args.nevents, d)
        if rc != 0 or not os.path.exists(summary) or not os.path.exists(constants):
            print('art failed (rc=%d); see %s/art.log' % (rc, d), file=sys.stderr)
            return 1

        header, params = read_summary(summary)
        if initial_cuts is not None and header.get('tracks', 0) <= 0:
            print('No tracks accepted in iteration %d; cannot converge.' % it, file=sys.stderr)
            return 1
        if field is None:
            try:
                field = [header['field_offset_x'], header['field_offset_y']]
                if not all(math.isfinite(value) for value in field):
                    raise ValueError('non-finite field offsets')
            except (KeyError, ValueError) as exc:
                print('Kalman summary is missing valid starting field offsets: %s' % exc,
                      file=sys.stderr)
                return 1
        worst, worst_label = 0.0, ''
        for label, value, sigma in params:
            pull = abs(value) / sigma if sigma > 0 else 0.0
            if pull > worst:
                worst, worst_label = pull, label
            if label == 'magnet_FieldX':
                field[0] += value
            elif label == 'magnet_FieldY':
                field[1] += value
        print('  tracks=%d  chi2/innov=%.4f  max|dalpha|/sigma=%.3f (%s)  field offset=(%.4f, %.4f)'
              % (header.get('tracks', 0), header.get('chi2_per_innovation', 0.0),
                 worst, worst_label, field[0], field[1]), flush=True)
        if initial_cuts is not None:
            print('  cuts: chi2/ndof=%.6g max pull=%.6g' % cuts, flush=True)

        # The next iteration starts from the constants written by this one.
        align_file = constants
        if worst < args.epsilon and (initial_cuts is None or it >= args.final_cut_iteration):
            print('Converged after %d iterations.' % it)
            break
    else:
        print('Not converged after %d iterations.' % args.max_iter)

    print('Final constants: %s' % align_file)
    print('Final field offset (mm): x=%.5f y=%.5f' % tuple(field))
    print('Covariance of the last iteration: tree "KalmanAlign" in its *_hist.root file')
    return 0


if __name__ == '__main__':
    sys.exit(main())
