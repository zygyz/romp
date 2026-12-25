"""Check independent process traces by logical ID, never by global event order."""
from collections import Counter, defaultdict, namedtuple
from pathlib import Path
import sys


Event = namedtuple("Event", "thread team task kind endpoint a b has_parallel")
Snapshot = namedtuple("Snapshot", """
    thread task_rc task team flags rank frame exit_frame has_team
    parent_rc parent parent_team parent_flags parent_rank parent_frame parent_exit parent_has_team
    parallel_rc parallel size has_parallel outer_rc outer outer_size has_outer
    memory_rc address size_bytes
""")
QUERY = ("task_rc", "parent_rc", "parallel_rc", "outer_rc", "memory_rc")
CALLBACKS = set("""
    thread_begin thread_end parallel_begin parallel_end implicit_task task_create
    task_schedule dependences task_dependence work dispatch sync_region reduction
    mutex_acquired mutex_released
""".split())
LOOPS = {"static": 10, "dynamic1": 11, "dynamic4": 11, "guided": 12, "auto": None}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def load(path):
    events = defaultdict(list)
    samples = []
    blocks = Counter()
    queries = Counter()
    support = {}
    lines = path.read_text().splitlines()
    require("completed" in lines and "finalized" in lines, "incomplete fixture or tool")
    for line in lines:
        tag, *fields = line.split()
        if tag == "support":
            name, result = fields
            require(name not in support, f"duplicate registration for {name}")
            support[name] = int(result)
        elif tag == "event":
            events[fields[0]].append(Event(*map(int, fields[1:])))
        elif tag == "sample":
            site = fields[0]
            n = len(Snapshot._fields)
            first = Snapshot(*map(int, fields[5:5+n]))
            second = Snapshot(*map(int, fields[5+n:]))
            samples.append((site, *map(int, fields[1:5]), first, second))
            for s in (first, second):
                queries.update((q, getattr(s, q)) for q in QUERY)
                blocks[site, s.size_bytes, s.address] += 1
        else:
            require(tag in {"runtime", "completed", "finalized"}, line)

    unexpected = support.keys() - CALLBACKS
    missing = CALLBACKS - support.keys()
    require(not unexpected, f"unexpected callbacks {sorted(unexpected)}")
    require(not missing, f"missing callbacks {sorted(missing)}")
    for name, result in support.items():
        require(result != 0, f"registration error for {name}")
        require(result not in (1, 2), f"unsupported callback {name} (result {result})")
        require(result in (3, 4, 5), f"invalid registration result {result} for {name}")
        if result in (3, 4):
            level = "sometimes" if result == 3 else "sometimes_paired"
            print(path.stem, name, f"conditional support (ompt_set_{level})")
    counts = Counter({name: len(events[name]) for name in support})
    kinds = Counter((name, e.kind, e.endpoint) for name in events for e in events[name])
    print(path.stem, "callbacks", dict(counts))
    print(path.stem, "kind/endpoint", dict(sorted(kinds.items())))
    print(path.stem, "block 0 (site, bytes, address present)", dict(sorted(blocks.items())))
    return events, samples, counts, queries, support, kinds


def check_chunks(case, dispatches, samples, owners):
    # Each fixture probes once per iteration. Check totals per executing
    # thread and task without assuming any order between dispatch callbacks.
    site = "taskloop" if case == "tasks" else case
    probes = Counter((thread, task) for label, thread, task, *_ in samples if label == site)
    iterations = Counter()
    cursor = 0
    width = {"dynamic1": 1, "dynamic4": 4, "tasks": 4}.get(case)
    for e in sorted(dispatches, key=lambda e: e.a):
        require(e.task in owners and (e.thread, e.task) in probes, f"wrong chunk owner {e}")
        require(e.kind == (4 if case == "tasks" else 3) and e.a == cursor and
                e.b > 0 and (not width or e.b == width), f"chunk coverage {e}")
        iterations[e.thread, e.task] += e.b
        cursor += e.b
    require(cursor == 32, "incomplete chunk coverage")
    require(iterations == probes, "chunk owner totals differ from iteration probes")


def check_constructs(events, samples, implicit_tasks):
    executor = next(task for site, _, task, *_ in samples if site == "single")
    require(executor in implicit_tasks, "single executor missing from implicit tasks")
    # LLVM 19 reports sections (2) and single executor (3) or other (4)
    # for each participant, including threads that ran no section body.
    expected_work = Counter()
    expected_dispatch = Counter()
    for task, (thread, team) in implicit_tasks.items():
        for endpoint in (1, 2):
            expected_work[thread, team, task, 2, endpoint] += 1
            expected_work[thread, team, task, 3 if task == executor else 4, endpoint] += 1
        expected_dispatch[thread, team, task, 2] += 1
    require(Counter((e.thread, e.team, e.task, e.kind, e.endpoint)
                    for e in events["work"]) == expected_work,
            "incomplete sections or single work scopes")
    require(Counter((e.thread, e.team, e.task, e.kind)
                    for e in events["dispatch"]) == expected_dispatch,
            "section dispatch coverage")


def check(path, events, samples, counts, kinds):
    case, threads, _ = path.stem.split("-")
    threads = int(threads)
    rounds = 32
    # One outer and one active inner region per round, then two serialized
    # levels on each of the two inner threads.
    regions = rounds * (1 + 1 + 2 * 2) if case == "nested" else 1
    for name in ("thread", "parallel"):
        field = "thread" if name == "thread" else "team"
        begin, end = (Counter(getattr(e, field) for e in events[name + suffix])
                      for suffix in ("_begin", "_end"))
        require(begin and begin == end and 0 not in begin and max(begin.values()) == 1,
                f"unpaired or reused {name} IDs")
    require(len(events["parallel_begin"]) == regions,
            "unexpected parallel region count")
    implicit = [e for e in events["implicit_task"] if e.endpoint == 1]
    ends = [e for e in events["implicit_task"] if e.endpoint == 2]
    require(Counter(e.task for e in implicit) == Counter(e.task for e in ends),
            "unpaired implicit tasks")
    require(sum(bool(e.kind & 1) for e in implicit) == 1, "expected one initial task")
    expected = Counter({1: 1, threads: threads})
    if case == "nested":
        expected = Counter({1: 1 + rounds * 4, threads: rounds * threads})
        expected[2] += rounds * 2
    require(Counter(e.a for e in implicit) == expected, "wrong team sizes")
    require(len(events["parent_query"]) == len(implicit) - 1 + len(events["parallel_begin"]),
            "incomplete callback parent queries")
    creators = {e.team: e.task for e in events["parallel_begin"]}
    teams = {e.task: e.team for e in implicit}
    sizes = {e.team: e.a for e in implicit}
    ranks = {e.task: e.b if e.team else 0 for e in implicit}
    parents = {e.task: creators.get(e.team, 0) for e in implicit}
    # These fixtures create only explicit tasks. Each completes exactly once.
    require(all(e.kind & 4 for e in events["task_create"]), "expected explicit task flag")
    explicit = Counter(e.task for e in events["task_create"])
    completed = Counter(e.task for e in events["task_schedule"] if e.kind == 1)
    require(completed == explicit,
            f"task completions missing {explicit - completed}, extra {completed - explicit}")
    # For these tied leaf tasks, level 1 is the suspended task on this
    # thread. The generating task can be on a different thread.
    scheduled = {e.a: e.task for e in events["task_schedule"] if e.kind == 7}
    for e in events["task_create"]:
        teams[e.task] = teams[e.a]
        parents[e.task] = scheduled[e.task]
        ranks[e.task] = ranks[scheduled[e.task]]
    require(len(teams) == len(implicit) + counts["task_create"] and 0 not in teams,
            "missing or reused task ID")
    for e in events["parent_query"]:
        require(e.kind == 2 and (e.a, e.b) == (parents[e.task], teams[parents[e.task]]),
                f"implicit callback parent mismatch {e}")
    require(len(events["parallel_query"]) == counts["dependences"],
            "incomplete dependence callback queries")
    for e in events["parallel_query"]:
        require(e.kind == 2 and e.a == teams[e.task] and e.b == sizes[e.a],
                f"dependence callback team mismatch {e}")

    implicit_tasks = {e.task: (e.thread, e.team) for e in implicit if e.kind & 2}
    require(len(implicit_tasks) == len(implicit) - 1, "expected implicit task flags")
    for e in events["dispatch"]:
        require(e.has_parallel and e.team in creators and teams.get(e.task) == e.team,
                f"invalid dispatch owner or team {e}")

    sites = Counter(row[0] for row in samples)
    require(sites["initial"] == sites["final"] == 1, "missing serial probes")
    if case in LOOPS or case == "tasks":
        if case in LOOPS:
            kind = LOOPS[case]
            require(sites[case] == 32, "loop probes missing")
            require(sum(e.endpoint == 1 for e in events["work"]) == threads,
                    "missing loop work")
            if kind:
                require(all(kinds["work", kind, ep] == threads for ep in (1, 2)),
                        "unexpected work kind or endpoints")
        else:
            require(sites["taskloop"] == 32 and counts["dependences"] == 2 and
                    all(sites[s] == 1 for s in ("producer", "consumer", "undeferred",
                                                "waited", "resumed")), "task coverage")
            require(any(e.kind & 0x08000000 for e in events["task_create"]),
                    "no undeferred task")
            require(all(kinds["sync_region", 5, ep] for ep in (1, 2)), "taskwait")
        owners = explicit if case == "tasks" else implicit_tasks
        check_chunks(case, events["dispatch"], samples, owners)
    elif case == "nested":
        require(sites["before"] == sites["after"] == rounds and
                sites["outer"] == rounds * threads and sites["restored_outer"] == rounds and
                all(sites[s] == rounds * 2 for s in ("active", "serialized", "serialized2",
                                             "restored_active", "restored_serialized")),
                "nested coverage")
    elif case == "constructs":
        require(sites["before_barrier"] == threads and
                sites["single"] == sites["section_a"] == sites["section_b"] == 1,
                "sections or single missing")
        check_constructs(events, samples, implicit_tasks)
        require(all(kinds["sync_region", k, ep] for k in (3, 8, 9) for ep in (1, 2)),
                "missing explicit or implicit barriers")

    for name in ("work", "sync_region", "reduction"):
        scopes = events[name]
        require(Counter((e.task, e.kind) for e in scopes if e.endpoint == 1) ==
                Counter((e.task, e.kind) for e in scopes if e.endpoint == 2),
                f"unpaired {name} scopes")
    for site, thread, task, size, rank, first, second in samples:
        where = f"{site} thread={thread} task={task}"
        require(first == second, f"unstable {where}: {first} vs {second}")
        s = first
        require(s.task_rc == s.parallel_rc == 2 and s.thread == thread and
                s.task == task and s.team == s.parallel == teams[task] and
                s.size == size == sizes[s.team] and s.rank == rank == ranks[task],
                f"context {where}: {s}")
        parent = parents[task]
        if parent:
            outer = teams[creators[s.team]]
            require(s.parent_rc == s.outer_rc == 2 and s.parent == parent and
                    s.parent_team == teams[parent] and s.parent_rank == ranks[parent] and
                    s.outer == outer and s.outer_size == sizes[outer],
                    f"ancestor {where}: {s}")
        else:
            require(s.parent_rc == s.outer_rc == 0, f"initial ancestor {where}: {s}")
        require(s.memory_rc in (0, 1) and (not s.size_bytes or s.address),
                f"memory {where}: {s}")


def main(paths):
    totals, results, registrations, kinds = Counter(), Counter(), Counter(), Counter()
    probes = failures = 0
    for path in paths:
        try:
            events, samples, counts, queries, support, observed = load(path)
            totals.update(counts)
            results.update(queries)
            registrations.update(support.items())
            kinds.update(observed)
            check(path, events, samples, counts, observed)
            probes += len(samples)
        except (ValueError, KeyError, TypeError) as error:
            print(path, error, file=sys.stderr)
            failures += 1

    print("registration (callback, result)", dict(sorted(registrations.items())))
    print("invocations", dict(sorted(totals.items())))
    print("kind/endpoint", dict(sorted(kinds.items())))
    for name, kind, label in (
        ("work", 10, "ompt_work_loop_static"), ("work", 11, "ompt_work_loop_dynamic"),
        ("work", 12, "ompt_work_loop_guided"), ("work", 13, "ompt_work_loop_other"),
        ("sync_region", 8, "ompt_sync_region_barrier_implicit_workshare"),
        ("sync_region", 9, "ompt_sync_region_barrier_implicit_parallel"),
        ("dispatch", 3, "ompt_dispatch_ws_loop_chunk"),
        ("dispatch", 4, "ompt_dispatch_taskloop_chunk"),
    ):
        endpoints = (0,) if name == "dispatch" else (1, 2, 3)
        print(label, {ep: kinds[name, kind, ep] for ep in endpoints})
    for name in QUERY:
        codes = (-1, 0, 1) if name == "memory_rc" else (-1, 0, 1, 2)
        print(name, {rc: results[name, rc] for rc in codes})
    print(f"{len(paths)} traces, {failures} failures, {probes} paired probes in passing traces")
    return int(not paths or failures > 0)


if __name__ == "__main__":
    sys.exit(main([Path(arg) for arg in sys.argv[1:]]))
