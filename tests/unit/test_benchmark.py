"""Exercise the shared budgets without changing saved benchmark results."""
from contextlib import redirect_stderr
import csv
import importlib
import io
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
benchmark = importlib.import_module('benchmark')
paths = importlib.import_module('paths')


class SharedBudgetTests(unittest.TestCase):
    def run_sample(self, *extra):
        """Benchmark sample.txt into a temporary results directory; return (runs, config)."""
        with tempfile.TemporaryDirectory(dir=paths.PROJECT_ROOT / '.build') as directory:
            root = Path(directory)
            data, results = root / 'data', root / 'results'
            data.mkdir()
            shutil.copy(paths.SMALL_DATA / 'sample.txt', data)
            with patch.object(benchmark, 'SMALL_DATA', data), patch.object(benchmark, 'RESULTS_DIR', results):
                directory = benchmark.main(['--suite', 'small', '--time-limit', '0.5',
                                            '--memory-mb', '512', *extra])
            with (directory / 'runs.csv').open() as stream:
                rows = list(csv.DictReader(stream))
            with (directory / 'config.csv').open() as stream:
                config = next(csv.DictReader(stream))
        return rows, config

    def test_parallel_jobs_run_every_algorithm_and_seed(self):
        rows, config = self.run_sample('--seeds', '1', '2', '--jobs', '3')
        self.assertEqual(config['jobs'], '3')
        expected = {('cpsat', '')} | {(algorithm, str(seed))
                    for algorithm in benchmark.COMPARISON_ALGORITHMS
                    for seed in ((1, 2) if algorithm in benchmark.RANDOMIZED else (0,))}
        self.assertEqual({(row['algorithm'], row['seed']) for row in rows}, expected)
        for row in rows:
            with self.subTest(algorithm=row['algorithm'], seed=row['seed']):
                self.assertEqual((int(row['count']), int(row['makespan'])), (5, 235))
                self.assertLess(float(row['seconds']), 1.0)

    def test_jobs_must_be_positive(self):
        with redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            benchmark.main(['--jobs', '0'])

    def test_all_algorithms_use_same_limits(self):
        rows, config = self.run_sample('--seeds', '1')
        self.assertEqual(config['jobs'], '1')
        self.assertEqual({row['algorithm'] for row in rows},
                         {'cpsat', *benchmark.COMPARISON_ALGORITHMS})
        for row in rows:
            with self.subTest(algorithm=row['algorithm']):
                self.assertEqual(float(row['wall_limit_seconds']), 0.5)
                self.assertEqual(int(row['memory_limit_mb']), 512)
                self.assertNotEqual(row['count'], '')
                expected_cost = 150 if row['algorithm'] in ('lpt', 'critical_path') else 145
                self.assertEqual((int(row['count']), int(row['makespan']), int(row['cost'])),
                                 (5, 235, expected_cost))
                if row['algorithm'] in ('sa', 'multistart', 'alns'):
                    self.assertGreater(float(row['seconds']), 0.3)
                self.assertLess(float(row['seconds']), 1.0)

    def test_memory_cap_is_applied_before_program_start(self):
        limits = importlib.import_module('resource_limits')
        process = subprocess.run(
            [sys.executable, '-c', 'import resource; print(resource.getrlimit(resource.RLIMIT_AS)[0])'],
            preexec_fn=limits.limit_memory(512), capture_output=True, text=True, check=True)
        self.assertEqual(int(process.stdout), 512 * 1024 * 1024)

    def test_timeout_checkpoint_ignores_incomplete_last_schedule(self):
        stderr = b'SCHEDULE_BEGIN\n0\nSCHEDULE_END\nSCHEDULE_BEGIN\n2\n'
        self.assertEqual(benchmark.recover_schedule(stderr), '0\n')


if __name__ == '__main__':
    unittest.main()
