---
name: romp-handoff
description: Record ROMP progress, refresh project status, prepare a milestone for independent review or leave reproducible next steps for another session.
---

# Hand off ROMP work

Read `docs/PROJECT_STATUS.md` first and run `git status --short --branch --untracked-files=all`.
Follow `AGENTS.md` for repository policy, authorship and documentation boundaries.
Use `docs/README.md` and `docs/AGENT_WORKFLOW.md` as the implementer. Identify
the branch and any applicable milestone. Stop on ambiguity. Read any matching
`DESIGN.md` and `REVIEW.md` before editing. Keep routine handoffs lightweight.

## Reconstruct the work

- Identify the task branch, base and HEAD revisions. Inspect relevant commits,
  the branch diff and untracked files. Distinguish committed work, pending edits
  and unrelated changes.
- Before editing, read the relevant documentation. Inspect `git diff --cached`
  and `git diff` for staged and unstaged changes. Use the existing documentation
  and its pending changes as the baseline for edits and final review.
- Check claims against source, tests, build rules and available logs. Match evidence
  to the tested revision and local edits. Label older results and unknowns explicitly.
- Record reproducible commands, platform, toolchain and dependency versions, patches,
  build options, runtime settings, threads, inputs, expected and actual outcomes.
  Include safe log locations where useful.
- Mark each check **passed** or **failed** against its expected result, **not run**
  if skipped, or **blocked** if a prerequisite prevented verification. Give reasons.
  Never invent results or infer full correctness from limited coverage.

## Prepare independent review

For a milestone, compare actual progress and evidence against each approved
requirement, invariant and acceptance criterion. Highlight unmet criteria,
limitations, missing checks and open IDs. Stop affected work for missing approval
or design drift and request a maintainer decision. For an interrupted task without
a review candidate, leave a restart point without creating a review round.

When preparing first review, initialize a missing sibling `REVIEW.md` using
`docs/milestones/README.md`. After substantive edits, record the exact candidate
as specified in `docs/AGENT_WORKFLOW.md`. On subsequent
handoffs append only meaningful changes to implementation entries. Reference
unchanged evidence. Flag stale review in the handoff and preserve all findings,
responses, reviewer checks and dispositions. Never assign a round or verdict.
Do not refresh timestamps or create another handoff for unchanged work.

## Leave a restart point

Leave accurate, complete documentation unchanged. Repeated handoffs without
meaningful progress must produce no additional edits.

Make the smallest edits needed to fill gaps or correct stale details. Never
regenerate whole documents. Preserve valid edits from earlier in this session,
the maintainer and other agents. Report conflicting documentation or ambiguous
decisions and leave disputed text untouched. Do not independently change
approved architectural decisions, roadmap priorities or project scope.

Keep `docs/PROJECT_STATUS.md` current with the objective, progress, verification record,
unfinished work, known issues, blockers and next actionable step. Replace stale
guidance while retaining useful evidence with its original revision and context.

Update other guides only where warranted. Use `docs/ARCHITECTURE.md` for implemented
behavior, `docs/DECISIONS.md` for approved decisions with date and rationale,
`docs/ROADMAP.md` for proposals and `README.md` for changed user procedures.

Compare the final documentation diffs with the baseline and implementation.
Verify that no valid information or prior edits were lost. Check paths, commands
and whitespace.

Show the changes and give a self-contained report with the branch,
revision, pending files, results, limits, open decisions and first command or action
for the next session. Identify whether to resume implementation, seek a maintainer
decision, run `$romp-review` independently or proceed to submission checks.
Do not commit, push, create or edit a PR, or merge.
