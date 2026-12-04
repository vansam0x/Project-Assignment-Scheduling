"""Verify deadlines and incumbent recovery for the resource-limited CP-SAT child."""
import json
import importlib
from pathlib import Path
import subprocess
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
cpsat_runner = importlib.import_module('cpsat_runner')
SMALL_DATA = importlib.import_module('paths').SMALL_DATA


class CpSatRunnerTests(unittest.TestCase):
    def setUp(self):
        self.path = SMALL_DATA / 'sample.txt'

    def test_real_solve_emits_timings(self):
        result = cpsat_runner.run_cpsat(self.path, time_limit=10, workers=2)
        self.assertEqual(result['status'], 'optimal')
        self.assertEqual((result['count'], result['makespan'], result['cost']), (5, 235, 145))
        self.assertGreater(result['build_seconds'], 0)
        self.assertGreater(result['solve_seconds'], 0)
        self.assertGreater(result['peak_rss_mb'], 0)

    def test_total_deadline_includes_child_startup(self):
        result = cpsat_runner.run_cpsat(self.path, time_limit=0.01)
        self.assertEqual(result['status'], 'wall_timeout')
        self.assertEqual(result['wall_limit_seconds'], 0.01)
        self.assertLess(result['seconds'], 0.5)

    def test_real_build_deadline(self):
        result = cpsat_runner.run_cpsat(self.path, build_limit=0.000001)
        self.assertEqual(result['status'], 'build_timeout')
        self.assertEqual(result['phase'], 'build')
        self.assertEqual(result['count'], '')

    @patch('cpsat_runner.subprocess.run')
    def test_wall_timeout_recovers_last_valid_schedule(self, run):
        schedule = [[1, 5, 25], [2, 2, 85], [3, 6, 90], [4, 3, 85], [5, 5, 210]]
        first = dict(details={'phase': 'makespan', 'status': 'feasible', 'count_optimal': True},
                     schedule=schedule)
        second = dict(details={'phase': 'cost'}, schedule=None)
        stderr = '\n'.join('CPSAT_PROGRESS ' + json.dumps(event) for event in (first, second))
        run.side_effect = subprocess.TimeoutExpired('worker', 1, stderr=stderr.encode())
        result = cpsat_runner.run_cpsat(self.path, time_limit=1)
        self.assertEqual(result['status'], 'wall_timeout')
        self.assertEqual(result['phase'], 'cost')
        self.assertEqual((result['count'], result['makespan'], result['cost']), (5, 235, 145))

    @patch('cpsat_runner.subprocess.run')
    def test_native_allocation_failure_is_recorded(self, run):
        event = dict(details={'phase': 'build', 'status': 'no_solution'}, schedule=None)
        stderr = 'CPSAT_PROGRESS ' + json.dumps(event) + '\nstd::bad_alloc\n'
        run.return_value = subprocess.CompletedProcess('worker', -6, '', stderr)
        result = cpsat_runner.run_cpsat(self.path)
        self.assertEqual(result['status'], 'memory_limit')
        self.assertEqual(result['exit_code'], -6)
        self.assertEqual(result['count'], '')

    def test_incomplete_progress_does_not_erase_previous_snapshot(self):
        event = dict(details={'phase': 'makespan'}, schedule=[])
        stderr = 'CPSAT_PROGRESS ' + json.dumps(event) + '\nCPSAT_PROGRESS {"details":'
        details, schedule = cpsat_runner.parse_events(stderr)
        self.assertEqual(details['phase'], 'makespan')
        self.assertEqual(schedule, [])


if __name__ == '__main__':
    unittest.main()
