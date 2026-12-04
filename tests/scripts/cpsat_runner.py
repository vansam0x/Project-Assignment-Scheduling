"""Run OR-Tools CP-SAT in a resource-limited child and recover valid incumbents."""
import json
import subprocess
import sys
import time

from check import read_instance, validate
from paths import PROJECT_ROOT
from resource_limits import limit_memory

DETAIL_FIELDS = (
    'phase', 'count_optimal', 'makespan_optimal', 'cost_optimal',
    'objective_value', 'best_bound', 'relative_gap', 'build_seconds', 'solve_seconds',
    'peak_rss_mb', 'memory_limit_mb', 'wall_limit_seconds', 'workers',
    'solver_status', 'exit_code', 'error',
)
MEMORY_WORDS = ('bad_alloc', 'memoryerror', 'out of memory', 'cannot allocate memory',
                'failed to allocate')


def parse_events(stderr):
    """Merge CPSAT_PROGRESS/CPSAT_RESULT events; keep the last complete schedule."""
    details, schedule = {}, None
    for line in stderr.splitlines():
        prefix, _, payload = line.partition(' ')
        if prefix not in ('CPSAT_PROGRESS', 'CPSAT_RESULT'):
            continue
        try:
            event = json.loads(payload)
        except json.JSONDecodeError:
            continue
        if prefix == 'CPSAT_RESULT':
            details.update(event)
            continue
        details.update(event['details'])
        if event['schedule'] is not None:
            schedule = event['schedule']
    return details, schedule


def run_cpsat(path, time_limit=30, memory_limit=2048, workers=8, build_limit=None):
    """Solve one instance with a total wall budget covering startup, build and search."""
    data = read_instance(path)
    # Leave time for CP-SAT to stop its workers and print the schedule before the wall limit.
    reserve = min(1.0, time_limit * 0.15)
    command = [sys.executable, str(PROJECT_ROOT / 'solutions/cpsat/solve.py'),
               '--deadline', str(time.monotonic() + time_limit - reserve),
               '--workers', str(workers), '--progress']
    if build_limit is not None:
        command.extend(['--build-time-limit', str(build_limit)])
    started = time.perf_counter()
    output, stderr, code = '', '', ''
    timed_out = False
    try:
        process = subprocess.run(command, input=path.read_text(), capture_output=True,
                                 text=True, timeout=time_limit, cwd=PROJECT_ROOT,
                                 preexec_fn=limit_memory(memory_limit))
        output, stderr, code = process.stdout, process.stderr, process.returncode
    except subprocess.TimeoutExpired as exc:
        timed_out = True
        stderr = exc.stderr or ''
        if isinstance(stderr, bytes):
            stderr = stderr.decode(errors='replace')
    elapsed = time.perf_counter() - started
    details, saved = parse_events(stderr)
    status = details.get('status', 'process_error')
    memory_messages = [line for line in stderr.splitlines()
                       if any(word in line.lower() for word in MEMORY_WORDS)]
    if timed_out:
        status = 'wall_timeout'
    elif code != 0:
        if memory_messages:
            status = 'memory_limit'
        elif status not in ('build_timeout', 'memory_limit', 'solver_error'):
            status = 'process_error'
    if code == 0 and output:
        objective = validate(data, output)
    elif saved is not None:
        text = str(len(saved)) + '\n' + '\n'.join(' '.join(map(str, row)) for row in saved)
        objective = validate(data, text)
    else:
        objective = ('', '', '')
    if code == 0 and status not in ('optimal', 'feasible'):
        raise RuntimeError(f'Unexpected CP-SAT success status: {status}')
    error = ''
    if status not in ('optimal', 'feasible'):
        messages = [line for line in stderr.splitlines()
                    if not line.startswith(('CPSAT_', 'makespan:', 'cost:'))]
        error = ' | '.join([*memory_messages[-1:], *messages[-2:]])[:300] or status
    row = dict(status=status, count=objective[0], makespan=objective[1], cost=objective[2],
               seconds=round(elapsed, 6))
    row.update({key: details.get(key, '') for key in DETAIL_FIELDS})
    row.update(memory_limit_mb=memory_limit, wall_limit_seconds=time_limit,
               exit_code=code, error=error)
    return row
