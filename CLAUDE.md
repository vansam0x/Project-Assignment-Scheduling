# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

Compares an exact CP-SAT model (OR-Tools, Python) against ALNS and several heuristics (C++17) on a project assignment + scheduling problem. The problem statement, input/output format and worked example are in `README.md`; the constraint model is in `solutions/cpsat/model.md`. All documentation is written in Vietnamese — keep new docs consistent with that.

Objective is strictly lexicographic: **maximize scheduled job count R → minimize makespan T → minimize total cost C**. Every comparison, ranking and acceptance test in the code follows this order.

## Commands

Run everything from the repo root. Python uses the project venv (`.venv/bin/python`, deps in `solutions/cpsat/requirements.txt`).

```bash
# Build C++ (scripts/tests do this automatically via tests/scripts/build_cpp.py)
cmake -S . -B .build -DCMAKE_BUILD_TYPE=Release
cmake --build .build --parallel            # or --target alns / --target heuristics

# Run solvers (stdin = instance, stdout = schedule, stderr = objective summary)
.build/alns <iterations> <seed> [seconds] < tests/data/small/sample.txt      # iterations=0 → greedy baseline
.build/heuristics <greedy|lpt|critical_path|multistart|sa> <iterations> <seed> [seconds] < tests/data/small/sample.txt
.venv/bin/python solutions/cpsat/solve.py [--time-limit 30] [--workers 8] < tests/data/small/sample.txt  # sample optimum: R=5 T=235 C=145

# Validate a schedule
.venv/bin/python tests/scripts/check.py <instance.txt> <output.txt>

# Tests (unittest, not pytest)
.venv/bin/python -m unittest discover -s tests/unit
.venv/bin/python -m unittest discover -s tests/unit -p test_cpp.py          # one file
(cd tests/unit && ../../.venv/bin/python -m unittest test_cpp.CppHeuristicTests.test_known_objectives)  # one test

# Data generation (overwrites generated files, never sample.txt)
.venv/bin/python tests/scripts/generate.py [--suite small|stress|all]

# Benchmarks (all algorithms, same per-run budget; overwrite tests/results/*.csv)
.venv/bin/python tests/scripts/benchmark.py --time-limit 30 --memory-mb 2048 [--suite small|stress|all] [--seeds 1 2 3] [--workers 8] [--jobs 1] [--cpsat-only]
```

`benchmark.py` is the only benchmark runner. `--jobs N` runs up to N C++ runs of one instance in a `ProcessPoolExecutor` (CP-SAT always runs alone first); the pool is required because `preexec_fn` (the memory cap) is unsafe from a multithreaded parent. Parallel runs get fewer search iterations, so results depend on `jobs`. The build helper finds `cmake` on PATH, falling back to `.build/tools/cmake/bin/cmake`. Formatting: `.clang-format` for C++, 4-space indent for C++/Python (`.editorconfig`).

## Architecture

**Shared C++ core — `solutions/common/scheduling.hpp`.** Both `alns/main.cpp` and `heuristics/main.cpp` include this header (one-file targets, no library). It contains:
- `Problem::read` — strict input parser (throws on malformed/trailing input; programs exit 2). Converts to 0-based indices.
- `selectEligibleJobs` — computes the *exact* maximum schedulable job set up front: drops jobs with no eligible team, jobs on cycles (Kahn), and all their descendants. Because there are no deadlines, the rest can always be scheduled, so R is optimal for every heuristic and search only optimizes `(makespan, cost)`.
- `Problem::read` also keeps only the cheapest option per (job, team) and sorts options by cost (`improveCost` relies on this order). `makespanLowerBound` = longest precedence chain with each job starting no earlier than its earliest team release.
- `ScheduleDecoder` — turns a priority order + per-job team choice (`-1` = let the `RepairPolicy` pick) into a feasible schedule. It repairs precedence order and places each job into the earliest idle gap of a team (`Timeline`), not only at the end.
- `improveCost` — makespan-preserving cost polish (move single jobs to cheaper teams inside their precedence window). `updateBest` polishes a *copy* of each candidate that ties/beats the best makespan; the polished copy must not become the search's current state (its cheap team choices make later decodes longer — measured).
- `checkpoint`, `SearchClock` (time/deadline stopping rule) and `acceptWorse` (annealing on makespan; equal-makespan plateau moves are always accepted on purpose; no makespan-worsening moves once the best hits the lower bound) shared by SA, multistart and ALNS.

**Search methods** (ALNS, SA, multistart) start from the greedy solution and never return worse than it; `lpt`/`critical_path` build one independent schedule. Everything except `greedy` (kept raw as the baseline) returns a cost-polished schedule. ALNS and SA share the same temperature/acceptance scheme.

**CP-SAT — `solutions/cpsat/solve.py`.** Count is solved exactly by preprocessing (`eligible_order`, same logic as the C++ `selectEligibleJobs`), so the model schedules exactly that job set. A Python greedy schedule gives the horizon (all time domains are bounded by its makespan, tightened by precedence head/tail) and is the first incumbent, so CP-SAT never returns worse than greedy. Model: one optional fixed-size interval per (job, team) option sharing the job's start var, `ExactlyOne` per job, `NoOverlap` per team. Two phases (makespan, then cost with `makespan <= T_opt`), each warm-started with a complete hint; it advances only if the makespan phase is `OPTIMAL`. Large-model safeguards: presolve probing is disabled above `PROBING_INTERVAL_LIMIT` intervals (otherwise it can burn the whole budget before search), and `effective_workers` lowers the worker count to fit the current `RLIMIT_AS` (each worker copies the model, ~200 MiB per worker on K=100000).

**Runner protocol between Python and the solvers** (`tests/scripts/benchmark.py`, `cpsat_runner.py`):
- Env `SCHEDULING_PROGRESS=1` makes the solvers emit incumbent checkpoints to stderr between `SCHEDULE_BEGIN`/`SCHEDULE_END` markers; the runner recovers the last checkpoint if the process is killed.
- Env `SCHEDULING_DEADLINE` is an absolute `CLOCK_MONOTONIC` timestamp (Python `time.monotonic()`) at which the C++ search loops stop.
- Memory is capped with Linux `RLIMIT_AS` (`resource_limits.py`) before exec; the time limit is per whole process (startup + parse + build + solve).
- CP-SAT emits `CPSAT_PROGRESS` (details + incumbent) and a final `CPSAT_RESULT` JSON line on stderr, parsed by `cpsat_runner.parse_events`; the runner passes an absolute `--deadline` and recovers the last incumbent on wall timeout.
- Every output (including CP-SAT incumbents) is checked with `check.validate`, which requires the maximum job count.

**Results.** `tests/scripts/reports.py` writes `config.csv`, `runs.csv`, `comparison.csv`, `timing.csv` into `tests/results/`, rewritten incrementally after each run and fully overwritten by each benchmark invocation (these CSVs are committed). Column semantics are documented in `tests/README.md`. Paths to data/results are centralized in `tests/scripts/paths.py`; stress instance parameters and hashes are in `tests/data/stress/manifest.json` (verified by the benchmark).

Note: two small objective-isolation tests use Q=0, an extension beyond the statement's 1 ≤ Q bound that both the C++ and CP-SAT code support.
