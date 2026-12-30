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

## Institutional World Chronicle

`WorldChronicle` is a separate append-only history for non-progression institutional records:

- Proposal submissions, dissent, contradiction reports, reported claim rejections, reported experiment failures, reported action cancellations, and corrections are retained as distinct event kinds.
- Each record carries an attribution label, subject, summary, links to related event IDs, optional evidence references, a declared provenance class, and a submitter-supplied time claim. Append order is the journal order; the time claim is not a trusted timestamp.
- Provenance classes distinguish founder-provided, claimed observation, derived, assistant-generated, and unknown. These values are submitter declarations; they do not authenticate identity, verify evidence, or promote a claim to verified.
- Stable event IDs make exact retries idempotent. Reusing an ID with changed content is a conflict. A separate file and lock keep these records out of the XP/inventory quest journal.
- Records are length-bounded, versioned, CRC32-checked, appended under a process lock, and synced before in-memory acceptance. A torn/corrupt journal fails closed rather than exposing a partial history.
- These are submissions and reports, not final adjudications. A `claim_rejection_reported` record does not prove an authorized rejection; an `experiment_failure_reported` record preserves a reported failure without independently verifying its cause. Human adjudication and evidence verification remain separate capabilities.
- The chronicle has no reward, quest, approval, authority, or player-progression API. Tests assert that recording history cannot change XP, inventory, or quest completion.

The history file uses the `NGLCHR2\n` marker and a version-2 record envelope. Its CRC32 detects accidental corruption only. It is not a signature, authenticated authorship, trusted timestamp, or protection against a privileged attacker. This local reference does not yet provide distributed synchronization, Android lifecycle integration, encryption, or a production evidence/identity trust service.

## Journal format and recovery

The progression file starts with the eight-byte `NGLWAL2\n` marker. Each record is length-prefixed and contains a versioned payload plus CRC32. The version-2 record payload contains event identity, player, quest/objective, evidence ID/digest/source URI, and the reward resolved from the quest catalog. Version 1 records are rejected rather than interpreted under the new evidence-source contract.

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
