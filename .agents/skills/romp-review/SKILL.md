---
name: romp-review
description: Independently review or re-review a ROMP milestone and record findings, or give a read-only review of working tree changes, commits, ranges, branches or PRs.
---

# Review ROMP changes

Read `docs/PROJECT_STATUS.md` first and run `git status --short --branch --untracked-files=all`.
Follow `AGENTS.md` and consult the project guides for intended behavior and tests.
Read `docs/README.md` and `docs/AGENT_WORKFLOW.md`. Work in the independent review
session only. Never fix, stage, commit, push, open or edit a PR, or merge. Write
only reviewer entries in the matching `REVIEW.md`. For standalone or explicitly
read-only requests, report in chat only and leave the entire checkout unchanged.

## Establish scope

For `$romp-review` on a milestone, match the objective, branch and baseline.
Stop on ambiguity. Read the approved `DESIGN.md` and existing `REVIEW.md`,
including outstanding IDs, responses and evidence. If missing, unapproved or
without a matching handoff, stop and request design approval or `$romp-handoff`.
Never initialize a record or certify a different candidate. Independently
reconstruct the candidate per the workflow. Check the entire proposed submission
against the design and merge base, including local changes. A narrower requested
review cannot clear the remaining scope.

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

## Record the round for a milestone

Skip file updates for standalone and explicitly read-only requests. Otherwise
use `docs/milestones/README.md`. Check escalation conditions before beginning.
Start round 1 for the first candidate. On
re-review inspect the full delta since the last reviewed state, including new
regressions and all unresolved or affected IDs. If the old state cannot be
reconstructed, review the full candidate again. Independently trace each proposed
fix or dispute, test the original trigger and controls where feasible and check
required evidence against actual files and results. An implementation claim
alone proves nothing. Recheck the candidate before recording a disposition.

Append new findings with fresh stable IDs and all required fields. Append
verification under existing IDs, preserving previous rounds and responses.
Keep incomplete fixes open with a counterexample or evidence gap. Only mark
**Verified resolved** when independently demonstrated. Apply the workflow's
deferral, staleness and escalation rules, including the five-round default.

## Report

Lead with confirmed defects in severity order. Use **P0** for critical, widespread
breakage, **P1** for serious correctness or stability failures, **P2** for limited
defects and **P3** for minor issues. For each finding give severity, `path:line`,
trigger, impact, evidence and recommended correction. Separate suspected risks
and verification gaps from confirmed defects. State checks run and results.

Record the reviewed state, round, remaining blockers, risks and next action.
Use **Awaiting implementation** for unfinished work, **Changes requested** for
outstanding blockers (P0–P2 by default), **Inconclusive** for insufficient
verification, or **No blocking findings** only with required verification and
no remaining blockers. Report the disposition and scope. It grants no maintainer
approval or submission authority.
