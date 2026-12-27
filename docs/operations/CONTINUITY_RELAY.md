# Greenfield Foundation — Institutional Continuity Relay

**Version:** 1.0 (proposal)  
**Updated:** 2026-12-27  
**Owner:** Worker A — Repository Stutter-Step / cross-cutting reliability  
**Canonical target:** `ngl-damien/Greenfield-Foundation-`  
**Authority:** Damien Featherstone remains Founder; this relay transfers evidence and context only.

## 1. Purpose and precedence

This relay is the project-level handoff for Greenfield. It complements, and does not replace, Alpha-1's Universal Institutional Continuity Relay, the Alpha-1 transition directive/manifest, Greenfield `AGENTS.md`, or the Founder's authority. It does not authorize merges, releases, deployments, spending, external publication, credentials, permissions, key enrollment, or irreversible actions.

A model's assertion is never sufficient evidence that the state it describes is correct.

## 2. Product objective and invariants

Greenfield's README defines the product target as a phone-first native Android Founder workspace with:
- persistent Founder workspace and evidence archive;
- hosted LLM conversations through a provider-neutral interface;
- scoped GitHub repository browsing and file reading;
- model-generated change proposals with exact diffs;
- explicit Founder approval before repository writes;
- durable operation evidence and continuity.

Constraints: $0 additional cash cost; native C++17 custom-rendered Android direction; no WebView/PWA or Kotlin/Compose absent a new Founder decision; no model weights/caches on phone; provider and GitHub credentials remain separate; model output is untrusted; no automatic merge, default-branch write, PR approval, release, workflow edit, or destructive action.

## 3. Evidence vocabulary

For each material claim, label it:
- **FOUNDER REQUIREMENT / DECISION** — explicitly supplied by the Founder.
- **VERIFIED OBSERVATION** — source, exact commit, test output, artifact, or resolving URL inspected directly.
- **DERIVED** — reasoned conclusion with assumptions exposed.
- **UNKNOWN** — absent, inaccessible, stale, contradictory, or insufficient evidence.
- **INHERITED CLAIM** — prior handoff not yet revalidated.

A hash proves byte identity, not truth or authorship. A test proves only the exercised behavior. A PR is proposed work, not integrated capability. Keep proposed, implemented, locally tested, hosted-verified, merged, deployed, released, and Founder-accepted states distinct.

## 4. Current verified baseline (2026-12-27)

- Greenfield main: `a3af93c3d77300e418a844014c61de9c30c3c58a`.
- Root `AGENTS.md` exists on main and was read in full.
- `README.md`, `ARCHITECTURE.md`, `IMPLEMENTATION-PLAN.md`, and `ICRH/PROTOCOL.md` were read.
- `PROJECT_MANAGER.md`, root `LATEST_CHECKPOINT.md`, and a mainline continuity relay were absent at the observation. Worker A's earlier checkpoint existed on the dedicated Worker A state branch; PR #2 carries a root checkpoint on its proposal branch.
- PR #2 native shell: open/non-draft/unmerged, head `0315bc7c3f03b02900598141e726304476c9cbd6`; previous exact-head hosted build evidence exists, but no physical-device acceptance.
- PR #3 Python ICRH SQLite reference: open/non-draft/unmerged, head `c4ea6ec9df6ffcc4fa86d7a4d873f43ff0fcd375`; hosted run 52118977412 passed 31/31 tests on that exact head. It is not native Android integration.
- PR #4 MMORPG reference: open/draft/unmerged, Worker B-owned; latest observed head `3cf13f365a6fd61591b3dda55238bab702a36f54`. Do not edit its gameplay paths.
- PR #5 native Android ICRH integration: open/draft/unmerged, branch `feat/android-icrh-sqlite-bridge-20261227`, head `55623e65fdf0d6ca299de49f341dbfac535b41e2`, stacked on PR #2. Android CI runs 52137110263 and 52137104277 were in progress at the last observation. Do not transfer previous-head passes.
- Worker A state branch: `state/greenfield-transition-worker-a`, state revision 4 at the inspected blob. Lease NONE. Worker B state branch: `state/greenfield-transition-worker-b`, revision 1. Both state files were read; neither was modified by this run.

## 5. Security and authority boundary

Alpha-1's historical PR #16 self-signing concern was superseded by merged PR #18. Do not resurrect it. Founder production trust enrollment, secure key custody/proof of possession, and live signed-route integration remain separate prerequisites. Do not generate, export, rotate, provision, or enroll Founder keys.

The native Android ICRH store currently described in PR #5 is local integrity-checked persistence, not authenticated identity, semantic truth, or privileged-attacker-proof storage. SHA-256 and SQLite triggers are not authentication. The current app records navigation notes, not Founder approvals or consequential decisions.

The architecture requires GitHub credentials to remain separate from model-provider credentials, model proposals to be untrusted, a distinct Founder approval for each write batch, non-default working branches, base-SHA revalidation, read-back, and durable operation evidence. No live write route is authorized by this relay.

## 6. Active ownership and collision rules

- Worker A owns cross-cutting governance, continuity, reliability, security/evidence boundaries, and integration coordination.
- Worker B owns MMORPG runtime/gameplay and completion ledger. Worker A must not edit PR #4 gameplay paths.
- PR #5 is active native ICRH integration work. The branch is already open and its exact-head Android CI was still running at the last observation. Reinspect its owner/head/status before editing; do not create a competing adapter.
- PR #2 is the native-shell foundation; PR #5 is stacked on its branch. If PR #2 changes or merges, PR #5 requires base reconciliation and fresh exact-head verification.
- State branches are single-writer; Worker A updates only its own state and run records. Worker B state is read-only to Worker A.
- Alpha-1 remains bootstrap/steering only for the two hourly lanes.

## 7. Open gaps ranked by value

1. **Native ICRH integration verification:** complete exact-head Android instrumentation and inspect failure logs. Ensure canonical bytes, package integrity, persistence/reopen, atomic import, and fail-closed error handling all pass.
2. **Provenance semantics:** inspect whether app-generated navigation notes are correctly labeled `verified-by-artifact`; a self-created event with no evidence refs may overstate its provenance.
3. **Concurrency and retry semantics:** test independent store instances and simultaneous duplicate event IDs/package imports; verify no ambiguous duplicate or lost-write behavior.
4. **Founder authority and GitHub write seam:** specify a fail-closed contract and negative tests; keep live writes disabled until separate Founder-controlled trust and credential enrollment.
5. **Physical Android acceptance:** installation, launch, lifecycle, storage persistence, and Founder usability remain untested on the supported physical device.
6. **Live LLM integration:** no actual provider invocation, secure key vault, or complete assistant continuity is evidenced.

## 8. Run protocol

Every run must:
1. read Alpha-1 governing documents and transition control-plane records in their prescribed order;
2. read Greenfield root instructions and project docs in order;
3. read this relay and the latest checkpoint before implementation inspection;
4. inspect live main, relevant PRs, exact heads, checks, source, tests, issues, and the other worker's latest handoff;
5. rank and challenge candidate work against active ownership;
6. implement only a bounded, safe, unowned improvement on a dedicated branch;
7. verify the exact resulting commit and preserve failed attempts;
8. update the checkpoint, append a dated relay entry, and update only the current worker's state branch with optimistic concurrency;
9. repeat while safe, useful work and session budget remain.

If any required instruction is unreadable, stop. If a lease is active or stale without completion evidence, do not duplicate the run. If a protected action is required, stop at that boundary.

## 9. Append-only run log

### 2026-12-27 — NGL-WA-2026-12-27-RUN-004

- Read the complete Alpha-1 bootstrap sequence and transition control-plane records; read Greenfield root instructions and project documents.
- Revalidated main and PR #2–#5; read Worker A and Worker B state branches and Worker B's latest run handoff.
- Detected PR #5 already implementing the native SQLite bridge. Avoided duplicate source changes.
- Inspected PR #5 Java store, NativeActivity bridge, C++ JNI callback, instrumentation tests, and workflow diff read-only.
- Added project-level checkpoint and this relay on branch `docs/worker-a-continuity-relay-20261227-run004`, based on main `a3af93c3...`.
- Commit for checkpoint: `39abef699d0203eaf7db1218003473cfec92c4c3`.
- No production source/tests changed in this run; local tests not run. Exact-head PR #5 Android workflows remained in progress at the last check.
- Process deviation: initial repository inventory was performed before the prescribed sequential bootstrap; those observations were discarded and the mandatory sequence was then repeated before the fresh baseline/source review.
- No merge, release, deployment, spending, credential/permission change, external publication, key operation, or scheduler mutation.
- Next: poll PR #5 exact-head Android CI, inspect provenance semantics and concurrent-write behavior, and coordinate with its active owner before editing shared app paths.

