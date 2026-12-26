---
name: romp-start
description: Start or resume ROMP work, identify a milestone, draft its design or record explicit maintainer design approval.
---

# Start or resume ROMP work

1. Read `docs/PROJECT_STATUS.md` first. Run `git status --short --branch --untracked-files=all`.
   Follow `AGENTS.md` for VM access, Git workflow, testing and authorship.
   Read `docs/README.md` and `docs/AGENT_WORKFLOW.md` for the implementation role.
2. Record `git rev-parse HEAD`. Inspect `git diff`, `git diff --cached`, relevant untracked
   files, `git branch -vv`, `git worktree list` and recent commits affecting the task.
   Fetch remote updates and compare local and remote `develop`. Report any conflicts
   or unavailable refs before relying on a baseline.
3. Check `docs/milestones/*/DESIGN.md` and local records before branching. Inspect
   likely task branches for records absent from the current checkout. Match
   the objective, branch, baseline and history. Stop for maintainer clarification
   on conflicting or ambiguous matches. Never duplicate an existing workstream.
   For a continuation, reuse its task branch and worktree.
   For new work, branch from up-to-date `develop` per
   `AGENTS.md`. Preserve unrelated changes. Stop if proceeding would disturb them.
4. If the branch or worktree changed, repeat steps 1 and 2 there. Read
   `docs/DECISIONS.md`, `docs/ARCHITECTURE.md`, `docs/ROADMAP.md` and any other
   project guides. Consult `README.md` for applicable build and execution procedures.
5. Trace relevant source, tests and build rules. Reconcile them with the status
   record and merged guides. Flag discrepancies with file or revision evidence.
   Separate approved decisions, observed behavior, historical results and proposals.

## Establish or resume the contract

For substantial engineering work, use `docs/milestones/README.md`. Initialize
`docs/milestones/<id>/DESIGN.md` only for a new milestone. Record the verified
base and task branch. Leave routine maintenance, trivial fixes and small docs
changes lightweight. Reassess if scope grows.

On resume read the existing design and any `REVIEW.md` first. Compare the latest
candidate to the checkout. Recover the approved scope, outstanding IDs, review
round, stale results and next role. Preserve partial work and reviewer entries.
Route outstanding review fixes to `$romp-fix` and pending review to the independent
session. Never restart an active cycle or infer approval from prior work.

Give a short startup report covering branch, revision, local work, objective, scope,
non-goals, dependencies, risks and blockers. Propose ordered steps and pair each
acceptance criterion with a check and expected result.

For new designs, record a proposal with approval pending. Preserve existing
approvals on resume. Only record approval after explicit
maintainer agreement to that design revision and scope. Stop before implementing
unapproved work. A material change reopens affected design approval and requires
fresh review. For routine tasks wait for plan approval unless implementation was
already authorized. Design approval never authorizes a commit, push, PR or merge.
