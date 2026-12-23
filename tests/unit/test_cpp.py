"""Compile and validate every heuristic on semantic and malformed-input cases."""
from pathlib import Path
import subprocess
import tempfile
import unittest
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))

from paths import PROJECT_ROOT, SMALL_DATA
from check import read_instance, validate
from build_cpp import build_cpp
from benchmark import COMPARISON_ALGORITHMS

ROOT = PROJECT_ROOT


class CppHeuristicTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        binaries = build_cpp('heuristics', 'alns')
        cls.binary = binaries['heuristics']
        cls.alns_binary = binaries['alns']

    def command(self, algorithm, iterations=100, seed=7):
        if algorithm == 'alns':
            return [str(self.alns_binary), str(iterations), str(seed)]
        return [str(self.binary), algorithm, str(iterations), str(seed)]

    def test_known_objectives(self):
        cases = [
            # A cycle and its descendant are excluded; an independent job survives.
            ('4 3\n1 2\n2 1\n2 3\n2 3 4 5\n1\n1\n4\n1 1 2\n2 1 2\n3 1 2\n4 1 -7\n', (1, 6, -7)),
            # Duplicate assignment: the cheapest cost for the same pair is used.
            ('2 1\n1 2\n2 3\n1\n1\n3\n1 1 50\n1 1 -4\n2 1 2\n', (2, 6, -2)),
            ('2 1\n1 2\n2 3\n1\n1\n1\n2 1 5\n', (0, 0, 0)),
            ('1 1\n1 1\n2\n1\n1\n1\n1 1 3\n', (0, 0, 0)),
            ('1 0\n2\n2\n1 4\n2\n1 1 10\n1 2 -100\n', (1, 3, 10)),
            ('1 0\n2\n2\n1 1\n2\n1 1 10\n1 2 -5\n', (1, 3, -5)),
        ]
        with tempfile.TemporaryDirectory(dir=ROOT / '.build') as directory:
            path = Path(directory) / 'input.txt'
            for raw, expected in cases:
                path.write_text(raw)
                data = read_instance(path)
                for algorithm in COMPARISON_ALGORITHMS:
                    with self.subTest(algorithm=algorithm, expected=expected):
                        output = subprocess.run(self.command(algorithm), input=raw,
                                                text=True, capture_output=True, check=True).stdout
                        self.assertEqual(validate(data, output), expected)

    def test_invalid_input_is_rejected(self):
        for raw in ('', '2 1\n1 3\n', '1 0\n0\n', '1 0\n2\n0\n',
                    '1 0\n2\n1\n1\n1\n1 2 5\n'):
            with self.subTest(raw=raw):
                result = subprocess.run(self.command('greedy'), input=raw,
                                        text=True, capture_output=True)
                self.assertEqual(result.returncode, 2)
                self.assertEqual(result.stdout, '')

    def test_alns_is_not_in_heuristics(self):
        raw = (SMALL_DATA / 'sample.txt').read_text()
        result = subprocess.run([str(self.binary), 'alns'], input=raw,
                                text=True, capture_output=True)
        self.assertEqual(result.returncode, 2)
        self.assertIn('Unknown algorithm: alns', result.stderr)
        self.assertEqual(result.stdout, '')

    def test_search_starts_from_critical_path_when_better(self):
        # On large_0 the critical-path priority schedule is shorter than greedy, so SA, ALNS
        # and tabu search must already beat greedy with zero search iterations.
        path = SMALL_DATA / 'large_0.txt'
        raw, data = path.read_text(), read_instance(path)

        def makespan(algorithm):
            output = subprocess.run(self.command(algorithm, 0), input=raw, text=True,
                                    capture_output=True, check=True).stdout
            return validate(data, output)[1]

        greedy = makespan('greedy')
        for algorithm in ('sa', 'alns', 'tabu'):
            with self.subTest(algorithm=algorithm):
                self.assertLess(makespan(algorithm), greedy)

    def test_removed_algorithms_are_rejected(self):
        raw = (SMALL_DATA / 'sample.txt').read_text()
        for algorithm in ('lpt', 'critical_path', 'multistart'):
            with self.subTest(algorithm=algorithm):
                result = subprocess.run([str(self.binary), algorithm], input=raw,
                                        text=True, capture_output=True)
                self.assertEqual(result.returncode, 2)
                self.assertIn('Unknown algorithm', result.stderr)

    def test_seed_reproducibility(self):
        raw = (SMALL_DATA / 'medium_0.txt').read_text()
        for algorithm in ('sa', 'alns', 'tabu'):
            with self.subTest(algorithm=algorithm):
                command = self.command(algorithm, 200, 9)
                first = subprocess.run(command, input=raw, text=True, capture_output=True, check=True)
                second = subprocess.run(command, input=raw, text=True, capture_output=True, check=True)
                self.assertEqual(first.stdout, second.stdout)


if __name__ == '__main__':
    unittest.main()
