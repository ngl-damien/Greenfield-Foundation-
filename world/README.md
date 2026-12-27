# NGL World Runtime — deterministic gameplay reference core

This is a bounded C++17 domain core for the MMORPG lane. It is not a complete MMORPG, Android integration, production database, multiplayer service, or production evidence-verification system.

## Current slice

- A quest catalog defines objective rewards; player-submitted activity cannot choose XP or inventory rewards.
- An `EvidenceVerifier` is the explicit trust boundary. Only its `VerifiedEvidence` result can be passed to the event ledger. The verifier policy must retrieve and inspect the referenced artifact; a model assertion or a caller-supplied completion flag is not acceptable evidence.
- The ledger binds a verified receipt to one player, one objective, and one event. Replaying the same event ID and payload is idempotent; reusing an ID with different content is a conflict; a completed objective cannot award twice.
- XP, inventory, objective completion, and quest completion are deterministic projections of accepted events.
- `FileEventStore` adds a versioned append-only local journal. Accepted events and catalog-owned rewards are written before the in-memory projection changes; reopening the ledger rebuilds its indexes and projections from the journal.
- Journal records have bounded lengths, a format version, and CRC32 checksums. A truncated or corrupt tail is detected. The ledger refuses to expose partial restored state or accept further writes when journal recovery fails.

## Journal format and recovery

The file starts with the eight-byte `NGLWAL1\n` marker. Each record is length-prefixed and contains a versioned payload plus CRC32. The current record payload contains event identity, player, quest/objective, evidence ID/digest, and the reward resolved from the quest catalog.

Recovery validates the complete journal before publishing any projection. It rejects unknown quests/objectives, reward/catalog mismatches, duplicate event IDs, reused evidence IDs, duplicate player-objective completions, unsupported record versions, checksum failures, and incomplete trailing frames. It does not silently truncate or repair a damaged file; manual recovery/migration must preserve the original artifact and explicitly decide how to handle the damaged tail.

## Important limits

- CRC32 detects accidental corruption; it is not a cryptographic signature, authenticity proof, or tamper-proof seal.
- Restoring an accepted local journal does not independently re-fetch or re-authenticate the original evidence artifacts. The journal is a record of prior acceptance, not proof that the original verifier was correct. Production use still needs a protected storage boundary, authenticated actors, independently verifiable evidence receipts, and a documented recovery/authority policy.
- The standard-library writer calls `flush()` but does not promise `fsync`-level power-loss durability or cross-process locking. A crash during append can leave a torn tail; current behavior fails closed rather than guessing.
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
