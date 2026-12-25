---
name: romp-review
description: Independently review ROMP working tree changes, commits, ranges, branches or pull requests for defects, regressions and missing verification. Use for read-only review requests.
---

# Review ROMP changes

Read `docs/PROJECT_STATUS.md` first and run `git status --short --branch --untracked-files=all`.
Follow `AGENTS.md` and consult the project guides for intended behavior and tests.
Keep source, documentation and the index untouched. Fixes require separate approval.
Never commit, push or merge without explicit maintainer authorization.

## Establish scope

- **Working tree** — Inspect `git diff --cached` and `git diff` separately, then
  `git diff HEAD` and relevant untracked files. Honor any staged-only or path limits.
- **Commit or range** — Compare a commit with its parent (empty tree for a root).
  For merges, state which parent and why. For ranges, honor the specified endpoints
  or merge base and inspect the included commits.
- **Branch or PR** — Use the requested target or the PR base. For a task branch
  without a stated target, verify that it branched from `develop`. Check ref freshness
  and compare the merge base to the actual branch or PR head.

Report exact base and head IDs, which local changes are included, paths and exclusions.
Flag ambiguous or unavailable inputs. Separate pre-existing defects from regressions.

## Trace the change

Read surrounding code, callers, tests and build rules on both sides. Check relevant paths.

- Trace task labels and happens-before edges through task dependences, barriers,
  waits and locks. Test whether access-history insertion, filtering or pruning
  can hide a race or report an ordered pair.
- Check shared state, lock ordering, atomicity, ownership and object lifetimes.
  Verify OMPT callback registration, signatures, event semantics and ordering,
  nullable data and compatibility with the runtime.
- Follow instrumented loads and stores through Dyninst to the `checkAccess` C ABI.
  Check coverage, argument order, effective addresses, access sizes and flags.
- Assess build compatibility, dependencies, maintainability and performance regressions.
  Examine focused regression tests, race-free controls and applicable benchmark evidence.
  Run feasible checks against the reviewed state with isolated outputs. Explain gaps.

For concurrency findings, walk through a concrete legal interleaving with tasks,
accesses and synchronization. Show where expected and actual behavior diverge,
including false positives or false negatives. Label hypothetical traces as such.

## Report

Lead with confirmed defects in severity order. Use **P0** for critical, widespread
breakage, **P1** for serious correctness or stability failures, **P2** for limited
defects and **P3** for minor issues. For each finding give severity, `path:line`,
trigger, impact, evidence and recommended correction. Separate suspected risks
and verification gaps from confirmed defects. State checks run and results.

End with **changes requested** for blocking defects, **inconclusive** if missing
evidence prevents judgment, or **no blocking findings** otherwise.
