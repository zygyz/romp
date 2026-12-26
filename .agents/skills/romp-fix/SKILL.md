---
name: romp-fix
description: Address independent ROMP milestone review findings in the implementation session, verify fixes and record responses for re-review.
---

# Address ROMP review findings

Read `docs/PROJECT_STATUS.md` first. Run `git status --short --branch --untracked-files=all`.
Follow `AGENTS.md`, `docs/README.md` and `docs/AGENT_WORKFLOW.md`. Work only as
the implementer after the reviewer stops. Match one active milestone to this
branch and baseline. Read its approved `DESIGN.md` and entire `REVIEW.md`. Stop
for clarification if records, mapping, approval or ownership are uncertain.

1. Compare HEAD, outgoing commits, staged, unstaged and untracked changes to the
   last handoff and reviewed state. Preserve unrelated work. Identify unresolved
   IDs, earlier responses, deferrals and intervening changes. Check escalation
   conditions before another iteration.
2. Prioritize actionable P0–P2 blockers. Trace each trigger in the current code,
   callers and tests. Evaluate the evidence, impact and suggested fix independently.
   Reproduce where feasible. For a dispute append **Disputed** with concrete
   evidence and request reviewer or maintainer resolution. Escalate correctness
   or design disagreements directly. If correction needs a material design change
   or wider scope, stop and request maintainer approval before proceeding.
3. Fix confirmed defects within the approved design. Add or update focused
   regression tests and controls. Demonstrate failure before and success after
   where possible. Run applicable VM checks, benchmarks and acceptance checks
   under repository policy. Escalate blocked required checks.
4. Follow `docs/milestones/README.md`. Append a response for each addressed ID
   with assessment, changes, tests, reproducible settings, expected and actual
   results, gaps and remaining work. Use **Fix proposed** for incomplete fixes
   and **Ready for re-review** for completed fixes with evidence. Keep untouched
   IDs outstanding. Never edit reviewer entries, close or defer a finding, mark
   it verified resolved, or change the disposition.
5. Update project status for meaningful progress. Refresh the implementation
   handoff in `REVIEW.md` with the exact candidate per the workflow so the next
   review needs no extra prompt. Flag stale results. Preserve all prior history.

Show the diff, addressed and outstanding IDs, evidence and blockers. Report
readiness for independent `$romp-review` or the decision still needed and stop.
Do not commit, push, create or edit a PR, or merge.
