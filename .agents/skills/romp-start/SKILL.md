---
name: romp-start
description: Start or resume a ROMP engineering task when the user wants orientation, a plan, or continuation of an existing workstream.
---

# Start or resume ROMP work

1. Read `docs/PROJECT_STATUS.md` first. Run `git status --short --branch --untracked-files=all`.
   Follow `AGENTS.md` for VM access, Git workflow, testing and authorship.
2. Record `git rev-parse HEAD`. Inspect `git diff`, `git diff --cached`, relevant untracked
   files, `git branch -vv`, `git worktree list` and recent commits affecting the task.
   Fetch remote updates and compare local and remote `develop`. Report any conflicts
   or unavailable refs before relying on a baseline.
3. For a continuation, match the objective and history to the existing task branch
   and reuse its worktree. For new work, branch from up-to-date `develop` per
   `AGENTS.md`. Preserve unrelated changes. Stop if proceeding would disturb them.
4. If the branch or worktree changed, repeat steps 1 and 2 there. Read
   `docs/DECISIONS.md`, `docs/ARCHITECTURE.md`, `docs/ROADMAP.md` and any other
   project guides. Consult `README.md` for applicable build and execution procedures.
5. Trace relevant source, tests and build rules. Reconcile them with the status
   record and merged guides. Flag discrepancies with file or revision evidence.
   Separate approved decisions, observed behavior, historical results and proposals.

Give a short startup report covering branch, revision, local work, objective, scope,
non-goals, dependencies, risks and blockers. Propose ordered steps and pair each
acceptance criterion with a check and expected result.

Wait for plan approval unless the maintainer already authorized implementation.
Committing, pushing and merging each require explicit maintainer authorization.
