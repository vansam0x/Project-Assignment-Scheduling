"""Lexicographic scheduling with OR-Tools CP-SAT (optional intervals + NoOverlap)."""

import argparse
import json
import resource
import signal
import sys
import time
from collections import deque

from ortools.sat.python import cp_model


def read_instance(stream):
    tokens = iter(map(int, stream.read().split()))
    try:
        n, q = next(tokens), next(tokens)
        edges = [(next(tokens) - 1, next(tokens) - 1) for _ in range(q)]
        durations = [next(tokens) for _ in range(n)]
        m = next(tokens)
        releases = [next(tokens) for _ in range(m)]
        k = next(tokens)
        costs = {}
        for _ in range(k):
            i, j, c = next(tokens) - 1, next(tokens) - 1, next(tokens)
            if not (0 <= i < n and 0 <= j < m):
                raise ValueError("Invalid assignment index")
            costs[i, j] = min(c, costs.get((i, j), c))
    except StopIteration as exc:
        raise ValueError("Incomplete input") from exc
    if n < 1 or m < 1 or any(v < 1 for v in durations + releases):
        raise ValueError("Counts, durations and releases must be positive")
    if any(not (0 <= a < n and 0 <= b < n) for a, b in edges):
        raise ValueError("Invalid precedence index")
    if next(tokens, None) is not None:
        raise ValueError("Unexpected trailing input")
    return n, edges, durations, m, releases, costs


def eligible_order(n, edges, costs):
    """Topological order of the unique maximum schedulable job set.

    A job is schedulable iff it has a valid team, is not on a precedence cycle and
    all its ancestors are schedulable. With no deadlines every such job fits, so the
    count objective is solved exactly here instead of by search.
    """
    successors = [[] for _ in range(n)]
    indegree = [0] * n
    for a, b in edges:
        successors[a].append(b)
        indegree[b] += 1
    blocked = [True] * n
    for i, _ in costs:
        blocked[i] = False
    queue = deque(i for i in range(n) if indegree[i] == 0)
    order = []
    while queue:
        a = queue.popleft()
        if not blocked[a]:
            order.append(a)
        for b in successors[a]:
            blocked[b] |= blocked[a]
            indegree[b] -= 1
            if indegree[b] == 0:
                queue.append(b)
    return order


def greedy_schedule(order, edges, d, s, options):
    """Earliest-finish list schedule (ties: cheaper team); used as hint and fallback."""
    predecessors = {}
    for a, b in edges:
        predecessors.setdefault(b, []).append(a)
    free = list(s)
    finish = {}
    schedule = []
    for i in order:
        ready = max((finish[a] for a in predecessors.get(i, ())), default=0)
        team, cost = min(options[i], key=lambda o: (max(free[o[0]], ready) + d[i], o[1]))
        start = max(free[team], ready)
        free[team] = finish[i] = start + d[i]
        schedule.append((i + 1, team + 1, start))
    return sorted(schedule)


def objectives(schedule, d, costs):
    return (len(schedule),
            max((u + d[i - 1] for i, _, u in schedule), default=0),
            sum(costs[i - 1, j - 1] for i, j, _ in schedule))


class Incumbents(cp_model.CpSolverSolutionCallback):
    def __init__(self, extract, on_solution):
        super().__init__()
        self._extract = extract
        self._on_solution = on_solution

    def on_solution_callback(self):
        self._on_solution(self._extract(self))


def job_options(order, costs):
    options = {i: [] for i in order}
    for (i, j), c in costs.items():
        if i in options:
            options[i].append((j, c))
    return options


def build_model(instance, order, options, horizon):
    """CP model restricted to schedules finishing by ``horizon`` (a known feasible makespan).

    Start domains use precedence heads (earliest start) and tails (remaining path length);
    team options that cannot meet the horizon are dropped.
    """
    n, edges, d, m, s, costs = instance
    predecessors, successors = {i: [] for i in order}, {i: [] for i in order}
    for a, b in edges:
        if a in predecessors and b in predecessors:
            predecessors[b].append(a)
            successors[a].append(b)
    head, tail = {}, {}
    for i in order:
        head[i] = max([min(s[j] for j, _ in options[i]),
                       *(head[a] + d[a] for a in predecessors[i])])
    for i in reversed(order):
        tail[i] = d[i] + max((tail[b] for b in successors[i]), default=0)
    model = cp_model.CpModel()
    start, end, assign = {}, {}, {}
    team_intervals = [[] for _ in range(m)]
    for i in order:
        latest = horizon - tail[i]
        allowed = [(j, c) for j, c in options[i] if max(s[j], head[i]) <= latest]
        earliest = max(head[i], min(s[j] for j, _ in allowed))
        start[i] = model.new_int_var(earliest, latest, f"u_{i}")
        end[i] = start[i] + d[i]
        literals = []
        for j, _ in allowed:
            x = model.new_bool_var(f"x_{i}_{j}")
            assign[i, j] = x
            literals.append(x)
            if s[j] > earliest:
                model.add(start[i] >= s[j]).only_enforce_if(x)
            team_intervals[j].append(model.new_optional_fixed_size_interval_var(
                start[i], d[i], x, f"iv_{i}_{j}"))
        model.add_exactly_one(literals)
    for a, b in edges:
        if a in start and b in start:
            model.add(start[b] >= end[a])
    for intervals in team_intervals:
        if len(intervals) > 1:
            model.add_no_overlap(intervals)
    makespan = model.new_int_var(0, horizon, "makespan")
    for i in order:
        if not successors[i]:
            model.add(makespan >= end[i])
    total_cost = sum(costs[i, j] * x for (i, j), x in assign.items())

    def extract(values):
        return sorted((i + 1, j + 1, values.value(start[i]))
                      for (i, j), x in assign.items() if values.boolean_value(x))

    def hint(schedule):
        model.clear_hints()
        chosen = {i - 1: (j - 1, u) for i, j, u in schedule}
        for (i, j), x in assign.items():
            model.add_hint(x, chosen[i][0] == j)
        for i in order:
            model.add_hint(start[i], chosen[i][1])
        model.add_hint(makespan, max(u + d[i - 1] for i, _, u in schedule))

    return model, makespan, total_cost, extract, hint, len(assign)


PROBING_INTERVAL_LIMIT = 2000


def effective_workers(requested, intervals):
    """Cap search workers so the estimated footprint fits the process address-space limit.

    Each CP-SAT worker keeps its own copy of the model; measured on the largest stress
    instances this is roughly 2 KiB per optional interval, plus thread stack and arena
    overhead, on top of the shared presolved model.
    """
    limit = resource.getrlimit(resource.RLIMIT_AS)[0]
    if limit == resource.RLIM_INFINITY:
        return requested
    mib = 1024 * 1024
    base = 300 * mib + intervals * 4096
    per_worker = 64 * mib + intervals * 2560
    return max(1, min(requested, int((0.8 * limit - base) // per_worker)))


STATUS_NAMES = {cp_model.OPTIMAL: "OPTIMAL", cp_model.FEASIBLE: "FEASIBLE",
                cp_model.INFEASIBLE: "INFEASIBLE", cp_model.MODEL_INVALID: "MODEL_INVALID",
                cp_model.UNKNOWN: "UNKNOWN"}


def solve(instance, time_limit=None, details=None, on_progress=None, workers=8):
    """Return the best schedule found; ``details`` receives status and proof flags.

    ``time_limit`` is shared by model construction and both search phases.
    """
    if details is None:
        details = {}
    details.update(status="no_solution", phase="build", count_optimal=False,
                   makespan_optimal=False, cost_optimal=False,
                   objective_value=None, best_bound=None, relative_gap=None,
                   build_seconds=None, solve_seconds=0.0, solver_status=None, workers=workers)
    started = time.perf_counter()

    def notify(schedule=None):
        if on_progress is not None:
            on_progress(details.copy(), schedule)

    notify()
    n, edges, d, m, s, costs = instance
    order = eligible_order(n, edges, costs)
    details["count_optimal"] = True
    if not order:
        details.update(status="optimal", phase="cost", makespan_optimal=True, cost_optimal=True,
                       build_seconds=time.perf_counter() - started)
        notify([])
        return []
    options = job_options(order, costs)
    incumbent = greedy_schedule(order, edges, d, s, options)
    horizon = objectives(incumbent, d, costs)[1]
    model, makespan, total_cost, extract, hint, intervals = build_model(
        instance, order, options, horizon)
    workers = effective_workers(workers, intervals)
    details.update(build_seconds=time.perf_counter() - started, workers=workers,
                   status="feasible", phase="makespan")
    notify(incumbent)

    for name, objective in (("makespan", makespan), ("cost", total_cost)):
        details.update(phase=name, objective_value=None, best_bound=None,
                       relative_gap=None, solver_status=None)
        notify()
        if time_limit is not None:
            remaining = time_limit - (time.perf_counter() - started)
            if remaining <= 0:
                return incumbent
        model.minimize(objective)
        hint(incumbent)
        solver = cp_model.CpSolver()
        solver.parameters.num_workers = workers
        # Presolve probing on large NoOverlap models can use the whole budget without
        # producing a search node; skip it once the model is not small.
        if intervals > PROBING_INTERVAL_LIMIT:
            solver.parameters.cp_model_probing_level = 0
        if time_limit is not None:
            solver.parameters.max_time_in_seconds = remaining
        index = 1 if name == "makespan" else 2

        def improved(schedule):
            nonlocal incumbent
            if objectives(schedule, d, costs)[index] < objectives(incumbent, d, costs)[index]:
                incumbent = schedule
                notify(incumbent)

        phase_started = time.perf_counter()
        status = solver.solve(model, Incumbents(extract, improved))
        details["solve_seconds"] += time.perf_counter() - phase_started
        details["solver_status"] = STATUS_NAMES.get(status, str(status))
        if status in (cp_model.OPTIMAL, cp_model.FEASIBLE):
            schedule = extract(solver)
            if objectives(schedule, d, costs)[index] <= objectives(incumbent, d, costs)[index]:
                incumbent = schedule
        elif status != cp_model.UNKNOWN:
            details["status"] = "solver_error"
            raise RuntimeError(f"Phase {name}: status={details['solver_status']}")
        value = objectives(incumbent, d, costs)[index]
        bound = solver.best_objective_bound if status != cp_model.UNKNOWN else None
        if bound is not None:
            bound = round(bound)
        details.update(objective_value=value, best_bound=bound,
                       relative_gap=None if bound is None else abs(value - bound) / max(1, abs(value)))
        if status != cp_model.OPTIMAL:
            print(f"{name}: {value} ({details['solver_status']}, bound={bound})", file=sys.stderr)
            notify(incumbent)
            return incumbent
        details[f"{name}_optimal"] = True
        print(f"{name}: {value} (OPTIMAL)", file=sys.stderr)
        notify(incumbent)
        if name == "makespan":
            model.add(makespan <= value)
    details["status"] = "optimal"
    return incumbent


class ModelBuildTimeout(RuntimeError):
    pass


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--time-limit", type=float, default=30,
                        help="Seconds shared by model construction and all phases (default: 30)")
    parser.add_argument("--deadline", type=float, help=argparse.SUPPRESS)
    parser.add_argument("--build-time-limit", type=float,
                        help="Seconds allowed for model construction (Linux)")
    parser.add_argument("--workers", type=int, default=8, help="CP-SAT search workers (default: 8)")
    parser.add_argument("--progress", action="store_true", help="Emit progress for benchmark recovery")
    args = parser.parse_args()
    for option in ("time_limit", "build_time_limit", "workers"):
        value = getattr(args, option)
        if value is not None and value <= 0:
            parser.error(f"--{option.replace('_', '-')} must be positive")
    time_limit = args.time_limit
    if args.deadline is not None:
        time_limit = max(0.001, args.deadline - time.monotonic())
    build_budget = time_limit if args.build_time_limit is None else min(args.build_time_limit, time_limit)

    def build_timeout(signum, frame):
        raise ModelBuildTimeout("Model construction exceeded its time limit")

    def progress(state, schedule):
        signal.setitimer(signal.ITIMER_REAL, build_budget if state["phase"] == "build" else 0)
        if args.progress:
            print("CPSAT_PROGRESS " + json.dumps({"details": state, "schedule": schedule}),
                  file=sys.stderr, flush=True)

    signal.signal(signal.SIGALRM, build_timeout)
    details = {}
    started = time.perf_counter()
    try:
        instance = read_instance(sys.stdin)
        schedule = solve(instance, time_limit, details, progress, args.workers)
        code = 0
    except (ValueError, RuntimeError, MemoryError) as exc:
        if isinstance(exc, ModelBuildTimeout):
            details["status"] = "build_timeout"
        elif isinstance(exc, MemoryError):
            details["status"] = "memory_limit"
        if details.get("phase") == "build":
            details["build_seconds"] = time.perf_counter() - started
        print(str(exc), file=sys.stderr)
        code = 1
    finally:
        signal.setitimer(signal.ITIMER_REAL, 0)
    details["peak_rss_mb"] = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / 1024
    print("CPSAT_RESULT " + json.dumps(details), file=sys.stderr, flush=True)
    if code == 0:
        print(len(schedule))
        for row in schedule:
            print(*row)
    return code


if __name__ == "__main__":
    sys.exit(main())
