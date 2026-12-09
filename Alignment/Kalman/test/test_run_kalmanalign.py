import contextlib
import importlib.util
import io
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch


spec = importlib.util.spec_from_file_location(
    'run_kalmanalign', Path(__file__).resolve().parents[1] / 'scripts' / 'run_kalmanalign.py')
driver = importlib.util.module_from_spec(spec)
spec.loader.exec_module(driver)


class SelectionTest(unittest.TestCase):
    def setUp(self):
        self.fixed = (0, 0, 0)
        self.free = (3, 2, 0)
        self.excluded = (4, 0, 0)
        self.proposals = {
            self.fixed: ('fixed', (0., 0., 0.)),
            self.free: ('free', (1., 0.6, 0.8)),
            self.excluded: ('excluded', (0., 0., 0.)),
        }

    def select(self, answers):
        with patch('builtins.input', side_effect=answers), contextlib.redirect_stdout(io.StringIO()):
            return driver.choose_sensors(self.proposals)

    def test_select_individual_all_and_none(self):
        self.assertEqual(self.select(['3:2:0']), {self.free})
        self.assertEqual(self.select(['all']), {self.free})
        self.assertEqual(self.select(['']), set())
        self.assertEqual(self.select(['none']), set())

    def test_invalid_and_fixed_selection_reprompts(self):
        self.assertEqual(self.select(['0:0:0', 'unknown', '4:0:0', '3:2:0']),
                         {self.free})

    def test_cancel_and_eof(self):
        for answer in ['cancel', EOFError()]:
            with self.assertRaises(RuntimeError):
                self.select([answer])

    def test_only_selected_sensor_changes(self):
        base = {
            self.fixed: ('0 0 0 0 0 0 0 0 0', [0.] * 6),
            self.free: ('3 2 0 2 3 4 5 6 7', [2., 3., 4., 5., 6., 7.]),
            self.excluded: ('4 0 0 1 1 1 0 0 0', [1., 1., 1., 0., 0., 0.]),
        }
        proposed = dict(base)
        proposed[self.free] = ('3 2 0 2.6 3.8 4 5 6 7',
                               [2.6, 3.8, 4., 5., 6., 7.])
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'selected.txt'
            driver.write_selected_constants(base, proposed, self.proposals, {self.free}, path)
            actual = driver.read_constants(path)
            self.assertEqual(actual[self.free][1], proposed[self.free][1])
            self.assertEqual(actual[self.fixed][1], base[self.fixed][1])
            self.assertEqual(actual[self.excluded][1], base[self.excluded][1])
            with self.assertRaises(FileExistsError):
                driver.write_selected_constants(base, proposed, self.proposals, set(), path)
            with self.assertRaises(ValueError):
                driver.write_selected_constants(base, proposed, self.proposals,
                                                {self.fixed}, Path(tmp) / 'bad.txt')
            modified = dict(proposed)
            modified[self.free] = ('', [2.6, 3.8, 4., 5., 6., 8.])
            with self.assertRaises(ValueError):
                driver.write_selected_constants(base, modified, self.proposals,
                                                set(), Path(tmp) / 'rotation.txt')

    def test_proposal_metadata_and_invalid_data(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'proposals.txt'
            path.write_text('# field_offset_x 2.5\n# field_offset_y -3\n'
                            '3 2 0 free 1 0.6 0.8\n')
            proposals, field = driver.read_proposals(path)
            self.assertEqual(field, [2.5, -3.])
            self.assertEqual(proposals[self.free], self.proposals[self.free])
            path.write_text('# field_offset_x 2\n# field_offset_y 0\n0 0 0 fixed 1 0 0\n')
            with self.assertRaises(ValueError):
                driver.read_proposals(path)
            path.write_text('3 2 0 free 1 0.6 0.8\n')
            with self.assertRaises(ValueError):
                driver.read_proposals(path)


class WorkflowTest(unittest.TestCase):
    def run_workflow(self, skip, explicit_align):
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp) / 'work'
            start = str(Path(tmp) / 'start.txt')
            arguments = ['run_kalmanalign.py', '-c', 'job.fcl', '-s', 'input.root',
                         '-w', str(work), '--max-iter', '2',
                         '--no-adaptive-cuts',
                         '-e', 'physics.analyzers.kalmanalign.FieldOffsetX: 2.5',
                         '-e', 'physics.analyzers.kalmanalign.FieldOffsetY: -3']
            if explicit_align:
                arguments += ['--align-file', start]
            if skip:
                arguments += ['--skip-beam-profile']
            jobs = []

            def art(fcl, source, nevents, directory):
                jobs.append(Path(fcl).read_text())
                path = Path(directory)
                (path / 'constants.txt').write_text('constants\n')
                (path / 'summary.txt').write_text(
                    '# tracks 1\n# chi2_per_innovation 1\n'
                    '# field_offset_x 2.5\n# field_offset_y -3\n'
                    'magnet_FieldX 0.25 1\nmagnet_FieldY -0.5 1\n')
                return 0

            selected = str(Path(tmp) / 'selected.txt')
            with patch.object(driver.sys, 'argv', arguments), \
                 patch.object(driver, 'run_art', side_effect=art), \
                 patch.object(driver, 'run_profile', return_value=(selected, [2.5, -3.])) as profile, \
                 patch('builtins.input', side_effect=AssertionError('unexpected prompt')), \
                 contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(driver.main(), 0)
            self.assertEqual(profile.call_count, 0 if skip else 1)
            self.assertEqual(len(jobs), 2)
            first_override = 'services.RunHistoryService.AlignFilename: '
            if skip and not explicit_align:
                self.assertNotIn(first_override, jobs[0])
            else:
                self.assertIn(first_override + driver.fcl_string(start if skip else selected), jobs[0])
            self.assertIn(first_override + driver.fcl_string(str(work / 'iter01' / 'constants.txt')),
                          jobs[1])
            self.assertIn('FieldOffsetX: 2.75', jobs[1])
            self.assertIn('FieldOffsetY: -3.5', jobs[1])
            if skip:
                self.assertEqual(jobs[0].count('FieldOffsetX:'), 1)
                self.assertEqual(jobs[0].count('FieldOffsetY:'), 1)
            else:
                self.assertEqual(jobs[0].count('FieldOffsetX:'), 2)
                self.assertEqual(jobs[0].count('FieldOffsetY:'), 2)

    def test_skip_with_run_history_or_explicit_constants(self):
        for explicit_align in (False, True):
            with self.subTest(explicit_align=explicit_align):
                self.run_workflow(True, explicit_align)

    def test_profile_is_default(self):
        self.run_workflow(False, True)

    def test_skip_rejects_missing_field_offsets(self):
        with tempfile.TemporaryDirectory() as tmp:
            def art(fcl, source, nevents, directory):
                path = Path(directory)
                (path / 'constants.txt').write_text('constants\n')
                (path / 'summary.txt').write_text('# tracks 1\n')
                return 0
            with patch.object(driver.sys, 'argv',
                              ['run_kalmanalign.py', '-c', 'job.fcl', '-s', 'input.root',
                               '-w', tmp, '--skip-beam-profile', '--no-adaptive-cuts']), \
                 patch.object(driver, 'run_art', side_effect=art), \
                 contextlib.redirect_stdout(io.StringIO()), \
                 contextlib.redirect_stderr(io.StringIO()) as errors:
                self.assertEqual(driver.main(), 1)
                self.assertIn('missing valid starting field offsets', errors.getvalue())

    def test_adaptive_workflow_uses_final_cuts_before_converging(self):
        with tempfile.TemporaryDirectory() as tmp:
            jobs = []
            def art(fcl, source, nevents, directory):
                jobs.append(Path(fcl).read_text())
                path = Path(directory)
                (path / 'constants.txt').write_text('constants\n')
                (path / 'summary.txt').write_text(
                    '# tracks 1\n# field_offset_x 2.5\n# field_offset_y -3\n'
                    'st1_Tn 0 1\n')
                return 0
            with patch.object(driver.sys, 'argv',
                              ['run_kalmanalign.py', '-c', 'job.fcl', '-s', 'input.root',
                               '-w', tmp, '--skip-beam-profile',
                               '--final-chi2', '10', '--final-pull', '5']), \
                 patch.object(driver, 'run_cut_diagnostics',
                              return_value=((30., 15.), [2.5, -3.])) as diagnostic, \
                 patch.object(driver, 'run_art', side_effect=art), \
                 contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(driver.main(), 0)
            diagnostic.assert_called_once()
            self.assertEqual(len(jobs), 3)
            for job, chi, pull in zip(jobs, (30, 20, 10), (15, 10, 5)):
                self.assertIn('MaxChi2PerNdof: %d\n' % chi, job)
                self.assertIn('MaxInnovationPull: %d\n' % pull, job)
                self.assertIn('FieldOffsetX: 2.5', job)
                self.assertIn('FieldOffsetY: -3', job)
                self.assertIn('OutputCutDiagnostics: ""', job)

    def test_adaptive_requires_final_cuts_and_final_iteration(self):
        for extra in ([], ['--final-chi2', '1', '--final-pull', '1', '--max-iter', '2']):
            with patch.object(driver.sys, 'argv',
                              ['run_kalmanalign.py', '-c', 'job.fcl', '-s', 'input.root'] + extra), \
                 contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as exc:
                driver.main()
            self.assertEqual(exc.exception.code, 2)


class DiagnosticTest(unittest.TestCase):
    def test_joint_percentile_and_ties(self):
        tracks = [(float(i), float(11 - i), ['1:0:0']) for i in range(1, 11)]
        cuts = driver.derive_cuts(tracks, .9)
        self.assertEqual(cuts, (10., 10.))
        self.assertGreaterEqual(sum(c <= cuts[0] and p <= cuts[1] for c, p, _ in tracks), 9)
        tied = [(1., 1., ['0:0:0'])] * 10
        self.assertEqual(driver.derive_cuts(tied, .9), (1., 1.))
        ordered = [(float(i), float(i), ['0:0:0']) for i in range(1, 101)]
        self.assertEqual(driver.derive_cuts(ordered, .07), (7., 7.))
        with self.assertRaises(ValueError):
            driver.derive_cuts([], .9)

    def test_diagnostic_job_report_and_safety_checks(self):
        with tempfile.TemporaryDirectory() as tmp:
            args = type('Args', (), {
                'workdir': tmp, 'extra': [], 'source': 'input.root', 'nevents': 100,
                'min_diagnostic_tracks': 2, 'cut_acceptance': .9,
                'final_chi2': 1., 'final_pull': 1.,
                'max_initial_chi2': None, 'max_initial_pull': None,
            })()
            def art(fcl, source, nevents, directory):
                job = Path(fcl).read_text()
                self.assertIn('OutputCutDiagnostics:', job)
                self.assertIn('OutputAlignFile: ""', job)
                (Path(directory) / 'tracks.txt').write_text(
                    'track 2 4 1:0:0 2:0:0\ntrack 3 2 1:0:0\n'
                    '# events 3\n# valid 2\n# fit_failed 1\n'
                    '# field_offset_x 2.5\n# field_offset_y -3\n')
                return 0
            with patch.object(driver, 'run_art', side_effect=art), \
                 contextlib.redirect_stdout(io.StringIO()):
                cuts, field = driver.run_cut_diagnostics(args, 'job.fcl', '', None, 'p.')
                self.assertEqual(cuts, (3., 4.))
                self.assertEqual(field, [2.5, -3.])
                report = next(Path(tmp).glob('cutdiagnostic_*/cut_report.txt')).read_text()
                self.assertIn('joint acceptance 2/2', report)
                self.assertIn('2:0:0 1 1', report)
                args.final_chi2 = 4.
                with self.assertRaisesRegex(ValueError, 'exceeds derived initial'):
                    driver.run_cut_diagnostics(args, 'job.fcl', '', None, 'p.')
                args.final_chi2 = 1.
                args.max_initial_pull = 3.
                with self.assertRaisesRegex(ValueError, 'safety cap'):
                    driver.run_cut_diagnostics(args, 'job.fcl', '', None, 'p.')


if __name__ == '__main__':
    unittest.main()
