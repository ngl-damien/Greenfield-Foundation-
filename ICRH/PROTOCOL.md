# ICRH — Protocol Foundation (0.1)

**Status:** Founder-directed design baseline; implementation and verification pending.  
**Repository target:** `ngl-damien/Greenfield-Foundation-`, default branch `main`.  
**Authority:** This file records the Founder's explicit direction to begin ICRH work on `main`, overriding the earlier default-branch-write restriction for this bounded foundation work. It does not authorize unrelated default-branch writes, merges, releases, or autonomous execution.

## 1. The design shift: continuity is not memory

ICRH is not a chat summarizer, a transcript exporter, or a promise that an agent will remember everything.

ICRH treats continuity as a **reconstructable, evidence-carrying state transition** between working contexts.

A transcript records what was said. A summary records someone's interpretation of what mattered. A continuity package must additionally preserve the distinctions required to resume work responsibly:

- claims and their provenance;
- evidence references and what each item actually supports;
- decisions, decision-makers, and authority basis;
- actions proposed, authorized, attempted, and confirmed;
- unresolved questions, contradictions, and missing evidence;
- dependencies, supersession, and the scope in which each statement is valid.

The system must be able to say **"continuity not established"** without treating missing information as proof of failure or silently filling gaps with plausible prose.

## 2. Core model: events, claims, evidence, decisions

ICRH uses an append-only event history as its authoritative record. Current state is a derived view (a projection) of those events.

### 2.1 Event

An event records that something was asserted, observed, proposed, authorized, attempted, adjudicated, or verified.

Every event has:
- a globally unique event ID;
- event type and schema version;
- creation time and actor/source;
- provenance class;
- subject and payload;
- links to relevant prior events;
- optional evidence references;
- integrity metadata.

Events are not silently edited in place. Corrections and supersession are new events linked to the records they qualify or replace.

### 2.2 Claim

A claim is a proposition with an explicit epistemic status. Minimum statuses:

- `asserted`: someone stated it;
- `supported`: identified evidence bears on it;
- `verified`: the defined verification procedure passed within a stated scope;
- `disputed`: relevant evidence or adjudication conflicts with it;
- `unknown`: available information does not establish it;
- `superseded`: a later record explicitly replaces its current standing.

These are not a universal truth scale. A claim may be supported without verified status; verification is always scoped to a criterion and procedure. A model's confidence score cannot promote a claim to verified.

### 2.3 Evidence

Evidence is an artifact or a precise reference to one: test output, commit SHA, file hash, resolving URL, signed approval, device observation, or other inspectable record.

Each evidence item states:
- what artifact is referenced;
- who or what produced it;
- when and under what conditions;
- which claim or requirement it supports or contradicts;
- whether the artifact itself was retrieved and inspected.

A filename or a model's description of an artifact is not the artifact.

### 2.4 Decision and authority

A decision records the selected disposition, the decision-maker, the authority basis, the scope, and the supporting record.

Authority to decide is distinct from technical correctness. ICRH records authorization; it does not manufacture it. Founder-reserved decisions remain Founder-reserved unless the Founder explicitly changes that rule.

### 2.5 Action

An action has a lifecycle that keeps intent separate from reality:

`proposed → authorized → attempted → observed → verified`

Not every action reaches every state. Failures, timeouts, ambiguous outcomes, and cancellations are first-class outcomes. An agent's report that an action completed is an assertion, not proof of the external state.

## 3. Continuity as a scoped reconstruction

A receiving session does not simply "load memory." It reconstructs a working state from:
1. the event history or a bounded event range;
2. referenced evidence that is available;
3. a declared snapshot/projection;
4. explicit unresolved items and known gaps.

The receiver produces a **reconstruction report** with:
- records received;
- records whose integrity checks passed;
- evidence actually retrieved and inspected;
- claims whose status is unchanged;
- claims whose status cannot be carried forward;
- missing dependencies;
- conflicts and supersession;
- actions safe to resume;
- actions requiring fresh authorization.

A successful file transfer establishes receipt of bytes, not semantic continuity. A successful parse establishes structural validity, not factual correctness. A reconstructed state is not verified merely because it is internally consistent.

## 4. Integrity, retries, and idempotency

- Every event has a stable ID. Retrying the same event must not create a second logical event.
- Receivers enforce uniqueness on event IDs and retain a receipt/deduplication record.
- Reusing an event ID with different content is a conflict, not an update.
- Package integrity is checked independently of semantic validity.
- Hashes detect changes relative to a known digest; they do not prove who authored the content or whether its claims are true.
- Transport may deliver more than once. Idempotent processing makes repeated delivery safe; ICRH does not claim exactly-once network delivery.
- Ambiguous external actions are reconciled against observed state before retry. Never blindly repeat a non-idempotent action.

## 5. Contradiction is not absence

ICRH distinguishes:
- **missing evidence:** required support is unavailable;
- **unsupported claim:** the record asserts more than its cited evidence establishes;
- **contradiction:** relevant records make incompatible propositions within overlapping scope;
- **stale evidence:** evidence no longer establishes the current state;
- **unknown:** the available record does not settle the question.

The Contradiction Clerk may identify candidate conflicts and unsupported claims. It does not unilaterally adjudicate truth or exercise Founder authority.

## 6. Continuity status is multidimensional

Do not collapse all results into one green checkmark. Report at least:

- transport: not attempted / attempted / received / failed / ambiguous;
- integrity: unchecked / passed / failed;
- structure: unchecked / valid / invalid;
- evidence availability: complete / partial / unavailable;
- reconstruction: not attempted / partial / complete;
- semantic adjudication: pending / scoped result / disputed;
- authorization: not required / pending / granted / denied.

"Complete" must always name the dimension and scope. There is no undifferentiated "continuity verified" flag.

## 7. Threat model and limits

ICRH is designed to expose accidental loss, duplication, unsupported promotion, stale state, and unauthorized transitions. It cannot guarantee:
- truth of a source's claims;
- authenticity of an artifact without a suitable trust mechanism;
- availability of external evidence;
- correctness of a compromised device, account, or provider;
- preservation of information never captured;
- identity of an actor based solely on a self-declared name.

Cryptographic signatures, trusted timestamps, secure key custody, and adversarial tamper resistance are later capabilities requiring explicit threat modeling and implementation. A plain hash chain is tamper-evident only under stated assumptions; it is not, by itself, proof against a privileged attacker.

## 8. Minimum demonstrator

The first executable slice must demonstrate:

1. create a session with claims, evidence references, decisions, and unresolved items;
2. serialize a versioned package;
3. validate schema and integrity;
4. ingest the package twice without duplicating logical events;
5. reject same event ID with altered payload;
6. reconstruct a receiving session;
7. report missing evidence without upgrading claim status;
8. distinguish receipt, integrity, structural validity, and semantic continuity;
9. export a machine-readable reconstruction report.

## 9. Acceptance rule

No capability is called implemented until code exists. No capability is called tested until reproducible test output exists. No capability is called verified until the test procedure, scope, and resulting artifact are recorded.

The protocol is a design baseline until implementation evidence is committed and inspected.
