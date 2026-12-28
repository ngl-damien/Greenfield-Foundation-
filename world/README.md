# NGL World Runtime — deterministic gameplay reference core

This is a bounded C++17 domain core for the MMORPG lane. It is not a complete MMORPG, Android integration, production database, multiplayer service, or production evidence-verification system.

## Current slice

- A quest catalog defines objective rewards; player-submitted activity cannot choose XP or inventory rewards.
- An `EvidenceVerifier` is the explicit trust boundary. Only its `VerifiedEvidence` result can be passed to the event ledger. The verifier policy must retrieve and inspect the referenced artifact; a model assertion or a caller-supplied completion flag is not acceptable evidence.
- The ledger binds a verified receipt to one player, one objective, one event, and its evidence source URI. Replaying the same event ID and payload is idempotent; reusing an ID with different content is a conflict; a completed objective cannot award twice.
- Restoring a non-empty journal requires the host-supplied evidence verifier and re-runs its policy for every stored event before any projection is exposed. Missing verifiers or rejected evidence fail closed.
- XP, inventory, objective completion, and quest completion are deterministic projections of accepted events.
- `FileEventStore` adds a versioned append-only local journal. Accepted events and catalog-owned rewards are written before the in-memory projection changes; reopening the ledger rebuilds its indexes and projections from the journal.
- Journal records have bounded lengths, a format version, and CRC32 checksums. A truncated or corrupt tail is detected. The ledger refuses to expose partial restored state or accept further writes when journal recovery fails. Journal reads and append-time duplicate checks stream one bounded frame at a time; append checks do not materialize the full historical record set.

## Institutional world catalog

The C++ core now defines a first-class institutional world catalog rather than treating the world as a dashboard menu:

- Locations have stable IDs, names, descriptions, and explicit institutional functions: Guild Hall, Evidence Archive, Decision Chamber, RAE Workbench, Research Observatory, TownSquare, Moonshot Field, Academy, and Armor Bearer Forge.
- NPCs have a declared collaborator/adversary disposition and a closed capability vocabulary limited to proposing, critiquing, research leads, synthesis, summarization, and evidence observation. The type has no approval, execution, reward, inventory, or canonical-state capability.
- A quest must exist in the quest catalog before it can be bound to a location. Duplicate quest bindings and unknown locations/quests are rejected. Native renderers can enumerate all locations, inspect their institutional functions, list NPCs at a location, and retrieve the quest IDs actually bound there; unbound locations do not display invented quests.
- The ledger can issue a non-canonical evidence-linked activity receipt for quest IDs with accepted retained events. The world projection maps those receipts to evidence-linked location context. It does not assert that a player physically visited the location, nor does it mutate canonical world state, XP, inventory, skills, quest completion, or authority.
- Under the Alpha-1 World Projection Contract, any later canonical world consequence must be gated by admission=ACCEPTED, authority=AUTHORIZED, execution=EXECUTED, evidence=OBSERVED, outcome=SUCCEEDED, and a receipt reference. This reference core does not yet implement that complete gate. Browsing a location, reading an NPC profile, or receiving model text creates no evidence-linked activity.
- The catalog is static domain data; it does not call an LLM, execute NPC actions, or itself persist player state. Native rendering, actual travel events, live bounded-agent transport, and multiplayer synchronization remain separate integration work.

## Institutional quest pack

`make_ngl_institutional_world_pack()` returns one coherent domain pack containing the nine locations, nine catalog quests, and their explicit bindings. Each quest has two concrete objectives tied to retained artifacts or demonstrations:

| Location | Quest | Objective examples |
|---|---|---|
| Guild Hall | `guild_council` | Position brief; dissent record |
| Evidence Archive | `evidence-archive` | Index artifact; cross-check source |
| Decision Chamber | `decision_packet` | Decision basis; counterargument |
| RAE Workbench | `rae_reproducibility` | Artifact manifest; reproduction receipt |
| Research Observatory | `research_dossier` | Prior-work review; falsifiable hypothesis |
| TownSquare | `publication_draft` | Publication draft artifact; claim-check record |
| Moonshot Field | `moonshot_challenge` | Moonshot proposal; disconfirmation test |
| Academy | `fundamentals_study` | Fundamentals explanation; demonstration artifact |
| Armor Bearer Forge | `capability_handoff` | Capability-step record; handoff evidence |

These definitions make objectives available to the runtime; they do not mark anything complete. In particular, Decision Chamber objectives prepare a decision packet and counterargument—they do not encode Founder approval. TownSquare records draft and claim-check artifacts, not external publication. A quest reward is projected only after the existing event ledger accepts matching evidence through its injected verifier. The current verifier remains a host policy interface; tests use a fixture and do not establish a production trust anchor.

## Objective work reports

The native location view now offers a **Submit work report** interaction on each visible catalog objective. It opens a platform text-entry dialog, then calls the C++ `submit_objective_report` boundary. That boundary checks that the quest and objective are catalog members, rejects blank/oversized input, and appends the player's supplied text to the local non-progression Chronicle.

The resulting record is deliberately weakly attributed:
- actor label is `local-device-session`, not an authenticated person or device identity;
- the device clock is retained as a submitter time claim, not a trusted timestamp;
- declared provenance is `unknown`;
- no evidence references are invented;
- the report is stored as a proposal submission, not a verified accomplishment.

Exact event retries are idempotent; event-ID reuse with changed content is rejected. A corrupt/unavailable Chronicle fails closed. The report path does not call `EvidenceVerifier`, `EventLedger`, quest rewards, XP, inventory, skills, completion, Founder approval, or authority. After submission, the report can be inspected in the Evidence Archive as an unverified record. It is a retained claim/artifact draft, not evidence that the described work occurred or met acceptance criteria.

## Journal format and recovery

The file starts with the eight-byte `NGLWAL2\\n` marker. Each record is length-prefixed and contains a versioned payload plus CRC32. The version-2 record payload contains event identity, player, quest/objective, evidence ID/digest/source URI, and the reward resolved from the quest catalog. Version 1 records are rejected rather than interpreted under the new evidence-source contract.

Recovery validates the complete journal before publishing any projection. It rejects unknown quests/objectives, reward/catalog mismatches, duplicate event IDs, reused evidence IDs, duplicate player-objective completions, unsupported record versions, checksum failures, and incomplete trailing frames. It does not silently truncate or repair a damaged file; manual recovery/migration must preserve the original artifact and explicitly decide how to handle the damaged tail.

## Important limits

- CRC32 detects accidental corruption; it is not a cryptographic signature, authenticity proof, or tamper-proof seal.
- The journal itself does not fetch artifacts. Restore delegates revalidation to the injected evidence-verifier policy, which must independently retrieve each source artifact and verify its identity, scope, and digest before progress is reconstructed. The included test policy is only a fixture, not a production trust anchor. Production use still needs a protected storage boundary, authenticated actors, independently verifiable evidence receipts, and a documented recovery/authority policy.
- The POSIX writer serializes readers and writers across processes with a persistent sibling `.lock` file (`flock`). Successful appends call `fsync` on the journal; first creation also syncs the parent directory. A failed or ambiguous append fails closed. The lock file must not be deleted while any process may still use the journal.
- `fsync` and process locking improve local durability but do not make the journal tamper-resistant, protect against storage-controller failure, or replace an authenticated evidence verifier. A crash before a complete frame is synced may still leave a torn tail, which recovery rejects.
- The verifier is an injected policy interface, not a cryptographic trust anchor. The test policy is a fixture, not production evidence verification.
- The journal is a single local file; distributed synchronization, encryption, anti-cheat, and Android lifecycle integration are not implemented.
- Catalog reward changes can make an older journal incompatible. Schema migrations and explicit catalog versioning are required before production use.

## Build and test

```sh
cmake -S world -B build/world -DCMAKE_BUILD_TYPE=Release
cmake --build build/world --parallel
ctest --test-dir build/world --output-on-failure
```

The runtime is deliberately independent of Android UI code so it can later be linked into the native application without giving the UI or an LLM authority to mint progress.


## Native Android world renderer

The native Android shell links this same `ngl_world_runtime` library and constructs the
`make_ngl_institutional_world_pack()` catalog at launch. The first native screen is a
3-by-3 institutional map. Tapping a location opens its institutional function,
description, catalog-bound quest objectives, and any NPCs assigned to that location.
Android Back or the top bar returns to the map.

The Android CMake build sets `NGL_WORLD_BUILD_TESTS=OFF` so host test executables
are not built for the device ABI; the standalone host workflow keeps the default
`ON` and continues to run the world and institutional regression suites.

This is a read-only exploration slice. It does not record travel, complete objectives,
award catalog rewards, persist character/world state, or establish evidence. The UI
reads the domain catalog directly; it does not duplicate location/quest definitions.

The native Evidence Archive also opens the local `WorldChronicle` from the Android
app-private data directory and renders retained reports in append order. It labels
records as reports/submissions and provenance as submitter-declared; it does not
authenticate actors, verify referenced artifacts, adjudicate outcomes, or turn a
report into quest progress. A corrupt history is shown as unavailable with no
partial prefix exposed.

### Native Chronicle inspection acceptance boundary

The Android Evidence Archive displays at most the two newest retained Chronicle records
from the complete validated append-order journal. It does not sort by submitter time,
interpret a rejection/failure report as an adjudicated outcome, or expose a valid prefix
when the journal is corrupt. The host regression suite covers append order, exact replay,
conflicting event-ID reuse, independent store reconstruction, concurrent writers,
corrupt/torn-tail fail-closed recovery, and the invariant that Chronicle activity cannot
change progression projections. The Android renderer reads the same store and now
submits explicitly user-entered reports through the bounded non-progression path.

The native renderer's current source also explicitly initializes its app-private Chronicle
store handles and contains no unused character-conversion locals; the hosted Android
build on the preceding source revision reported and this branch corrected those two
compiler warnings. Re-run both host and Android checks on the final branch head.

## Human-readable institutional objectives

Every objective carries a Founder-readable title and explicit acceptance criteria in
addition to its stable ID and catalog-owned reward. The native location screen displays
the actual work description and the conditions for preparing an artifact. These criteria
describe what a player must produce; they do not certify that the work exists, is correct,
approved, or complete. Rewards remain inaccessible until the existing independent
evidence-verification and retained-event path accepts the corresponding activity.
Decision Chamber criteria exclude Founder approval, TownSquare criteria preserve
draft-versus-publication status, and Moonshot criteria require disconfirmation attempts
to retain negative outcomes.


## Durable pending objective inbox

The Android objective-report handoff is backed by a separate local append-only inbox journal at `ngl-objective-inbox.dat`. A report is written and fsynced to this inbox before the JNI submission callback treats enqueue as successful. The NativeActivity event loop then submits the same stable event ID and payload to the Chronicle. It appends an inbox acknowledgement only after the Chronicle returns `accepted` or exact `replayed`.

On process restart, the inbox reconstructs unacknowledged reports in append order and retries them. If the process dies after Chronicle retention but before inbox acknowledgement, the same event ID is replayed to the Chronicle and does not create a duplicate. A corrupt or structurally inconsistent inbox fails closed without exposing a partial pending queue. Pending entries are bounded to 64.

The inbox uses the existing versioned `FileWorldHistoryStore` framing, CRC32 accidental-corruption detection, process lock, and fsync behavior, but it is a separate file from the Evidence Archive Chronicle. Its pending/acknowledgement records are operational delivery state, not public institutional history, evidence, adjudication, objective completion, XP, inventory, skills, or authority. Actor labels and device-clock claims remain unauthenticated. The inbox is not encrypted or tamper-resistant, and it has no cross-device synchronization or compaction yet; the journal grows as reports and acknowledgement records accumulate. A full/corrupt inbox rejects new work rather than silently dropping it.
