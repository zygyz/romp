---
name: romp-handoff
description: Prepare a ROMP session handoff when the user wants to record engineering progress, refresh project status, or leave reproducible next steps for a new session.
---

# Hand off ROMP work

Read `docs/PROJECT_STATUS.md` first and run `git status --short --branch --untracked-files=all`.
Follow `AGENTS.md` for repository policy, authorship and documentation boundaries.

## Reconstruct the work

- Identify the task branch, base and HEAD revisions. Inspect relevant commits,
  the branch diff, staged and unstaged diffs, and untracked files. Distinguish
  committed work, pending edits and unrelated changes.
- Check claims against source, tests, build rules and available logs. Match evidence
  to the tested revision and local edits. Label older results and unknowns explicitly.
- Record reproducible commands, platform, toolchain and dependency versions, patches,
  build options, runtime settings, threads, inputs, expected and actual outcomes.
  Include safe log locations where useful.
- Mark each check **passed** or **failed** against its expected result, **not run**
  if skipped, or **blocked** if a prerequisite prevented verification. Give reasons.
  Never invent results or infer full correctness from limited coverage.

## Leave a restart point

Update `docs/PROJECT_STATUS.md` with the objective, progress, verification record,
unfinished work, known issues, blockers and next actionable step. Replace stale
guidance while retaining useful evidence with its original revision and context.

Update other guides only where warranted. Use `docs/ARCHITECTURE.md` for implemented
behavior, `docs/DECISIONS.md` for approved decisions with date and rationale,
`docs/ROADMAP.md` for proposals and `README.md` for changed user procedures.

Review the documentation diff against the implementation. Check paths, commands
and whitespace. Show the changes and give a self-contained report with the branch,
revision, pending files, results, limits, open decisions and first command or action
for the next session. Require explicit maintainer authorization before committing,
pushing or merging.
