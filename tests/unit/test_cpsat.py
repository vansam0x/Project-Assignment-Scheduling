"""Check CP-SAT optima, incumbent handling and lexicographic proof flags."""
from contextlib import redirect_stderr
import importlib.util
import io
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
from check import maximum_count, read_instance, validate
from paths import PROJECT_ROOT, SMALL_DATA

spec = importlib.util.spec_from_file_location('cpsat_solver', PROJECT_ROOT / 'solutions/cpsat/solve.py')
cpsat = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cpsat)
cp_model = cpsat.cp_model

KNOWN = {'sample': (5, 235, 145), 'cycle': (0, 0, 0), 'missing_team': (0, 0, 0),
         'single_team': (4, 11, 10), 'priority': (1, 3, 10), 'cost_tie': (1, 3, -5)}


def schedule_text(schedule):
    return str(len(schedule)) + '\n' + '\n'.join(' '.join(map(str, row)) for row in schedule)


class CpSatTests(unittest.TestCase):
    def setUp(self):
        self.instance = read_instance(SMALL_DATA / 'sample.txt')
        self.details = {}

    def solve(self, instance=None, statuses=None):
        """Solve for real; optionally report the given statuses instead of the true ones."""
        real = cp_model.CpSolver.solve
        pending = iter(statuses or ())

        def controlled(solver, model, callback=None):
            status = real(solver, model, callback)
            return next(pending, status)

        with patch.object(cp_model.CpSolver, 'solve', controlled), redirect_stderr(io.StringIO()):
            return cpsat.solve(instance or self.instance, time_limit=10, details=self.details, workers=2)

    def check(self, schedule, instance=None):
        return validate(instance or self.instance, schedule_text(schedule))

    def test_known_optima(self):
        for name, expected in KNOWN.items():
            with self.subTest(name=name):
                instance = read_instance(SMALL_DATA / f'{name}.txt')
                self.details = {}
                self.assertEqual(self.check(self.solve(instance), instance), expected)
                self.assertEqual(self.details['status'], 'optimal')
                self.assertTrue(self.details['cost_optimal'])

    def test_greedy_fallback_is_valid_and_maximum(self):
        for path in sorted(SMALL_DATA.glob('*.txt')):
            with self.subTest(name=path.stem):
                n, edges, d, m, s, costs = instance = read_instance(path)
                order = cpsat.eligible_order(n, edges, costs)
                self.assertEqual(len(order), maximum_count(instance))
                greedy = cpsat.greedy_schedule(order, edges, d, s, cpsat.job_options(order, costs))
                self.check(greedy, instance)

    def test_makespan_incumbent_stops_before_cost(self):
        schedule = self.solve(statuses=[cp_model.FEASIBLE])
        self.check(schedule)
        self.assertEqual(self.details['status'], 'feasible')
        self.assertEqual(self.details['phase'], 'makespan')
        self.assertTrue(self.details['count_optimal'])
        self.assertFalse(self.details['makespan_optimal'])
        self.assertFalse(self.details['cost_optimal'])
        self.assertLessEqual(self.details['best_bound'], self.details['objective_value'])

    def test_no_search_solution_keeps_greedy(self):
        schedule = self.solve(statuses=[cp_model.UNKNOWN])
        self.check(schedule)
        self.assertEqual(self.details['status'], 'feasible')
        self.assertEqual(self.details['solver_status'], 'UNKNOWN')
        self.assertIsNone(self.details['best_bound'])
        self.assertIsNone(self.details['relative_gap'])

    def test_unknown_cost_phase_preserves_makespan_proof(self):
        schedule = self.solve(statuses=[cp_model.OPTIMAL, cp_model.UNKNOWN])
        self.assertEqual(validate(self.instance, schedule_text(schedule))[1], 235)
        self.assertEqual(self.details['phase'], 'cost')
        self.assertTrue(self.details['makespan_optimal'])
        self.assertFalse(self.details['cost_optimal'])

    def test_invalid_model_is_a_solver_error(self):
        with self.assertRaisesRegex(RuntimeError, 'MODEL_INVALID'):
            self.solve(statuses=[cp_model.MODEL_INVALID])
        self.assertEqual(self.details['status'], 'solver_error')

    def test_partial_schedule_is_rejected(self):
        with self.assertRaisesRegex(ValueError, 'Not maximum'):
            validate(self.instance, '0\n')


if __name__ == '__main__':
    unittest.main()
