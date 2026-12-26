# Milestone records

Use these outlines under `docs/milestones/<milestone-id>/`. Choose a stable,
path-safe ID and use it in both files. Reuse an existing workstream's directory.
Create records as work starts and reaches review, without backfilling past
milestones. Follow the [workflow](../AGENT_WORKFLOW.md) for ownership and gates.

## DESIGN.md

The implementer maintains this implementation contract. Keep proposals visibly
separate from agreed decisions. Record unknowns and mark inapplicable fields
with a reason.

```markdown
# <id> — <title>

- Task branch, target branch and full baseline revision
- Design revision and status (Proposed or Approved)
- Maintainer approval (pending or explicit decision, date, revision and scope)

## Objective and problem
## Scope and non-goals
## Requirements
## Proposed design
## Approved design and significant decisions
## Components and interfaces
## Algorithmic assumptions and correctness invariants
## Implementation plan
## Acceptance criteria and verification
## Risks and unresolved questions
## Revision and approval history
## References
```

Give each acceptance criterion an observable expected result, regression and
control coverage, and required checks. Link the relevant permanent guides.
Describe what changed in each material revision and which approval it invalidates.
Keep progress and round discussions outside the contract.

## REVIEW.md

The implementer initializes the file and first handoff when preparing independent
review. Leave reviewer sections empty until review. Append short entries under
the appropriate owner. The latest handoff identifies the offered candidate.
The latest reviewer round identifies the current round and disposition **for
that candidate only**. Until a matching round concludes, review is pending.

```markdown
# <id> — Independent review

## Handoffs (implementation)
### H<n>
- Scope, exclusions, baseline, merge base, HEAD and candidate contents
- Approved design revision, actual progress and remaining criteria
- Checks, expected and observed results, evidence, limitations and next action

## Rounds (reviewer)
### Round <n>
- Handoff ID, independently checked scope, baseline and reviewed state
- Checks and evidence, gaps and new or revisited finding IDs
- Remaining blockers, residual risks, disposition and required next action

## Findings (reviewer)
### F<nnn> — <summary>
- Round, severity (P0/P1/P2/P3) and source path:line in the reviewed state
- Description, triggering execution scenario and engineering or correctness impact
- Supporting evidence, suggested correction and required regression coverage
- Initial status Open

## Responses (implementation)
### F<nnn> / <handoff or round>
- Assessment, response state, changes or dispute evidence
- Regression coverage, verification results and remaining work

## Resolution checks (reviewer)
### F<nnn> / Round <n>
- State reviewed, independent verification, evidence and resolution status
- Remaining risk, rationale and any explicit maintainer decision
```

Use increasing handoff numbers, round numbers and milestone-wide finding IDs.
Reference an unchanged handoff manifest by ID after verifying it. Allocate a
new finding ID only for a distinct issue. Never delete, repurpose or silently
reinterpret an earlier finding. Append corrections, failed retries and reopenings
under the same ID. Link responses and checks by ID even across rounds.

| Owner | State transition |
| --- | --- |
| Reviewer | Start **Open**. Keep open or reopen if verification fails, explaining the counterexample. |
| Implementer | Append **Fix proposed**, then **Ready for re-review** with evidence when addressed, or **Disputed** with concrete evidence and a request for resolution. |
| Reviewer | Independently check the response. Only the reviewer may record **Verified resolved**, including a demonstrably invalid finding with the reasoning recorded. |
| Reviewer | Record **Deferred with maintainer approval** for a specifically accepted blocker, or **Deferred** with justification for P3. Retain the risk and follow-up. |

A response never changes the reviewer's resolution. Carry every outstanding ID
into the next round. Keep the last disposition visible when it becomes stale.
