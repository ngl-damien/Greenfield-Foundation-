# NGL World Runtime — deterministic gameplay reference core

This is a bounded C++17 domain core for the MMORPG lane. It is not a complete MMORPG, Android integration, persistent database, multiplayer service, or production evidence-verification system.

## Current slice

- A quest catalog defines objective rewards; player-submitted activity cannot choose XP or inventory rewards.
- An `EvidenceVerifier` is the explicit trust boundary. Only its `VerifiedEvidence` result can be passed to the event ledger. The verifier policy must retrieve and inspect the referenced artifact; a model assertion or a caller-supplied completion flag is not acceptable evidence.
- The ledger binds a verified receipt to one player, one objective, and one event. Replaying the same event ID and payload is idempotent; reusing an ID with different content is a conflict; a completed objective cannot award twice.
- XP, inventory, objective completion, and quest completion are deterministic projections of accepted events.

## Important limits

The current verifier is an injected policy interface, not a cryptographic trust anchor. The ledger is in-memory and does not yet provide persistence, signatures, authenticated actors, distributed synchronization, anti-cheat, or device integration. The test policy is a fixture, not production evidence verification. A hash identifies bytes relative to a supplied digest; it does not establish authenticity or truth.

## Build and test

```sh
cmake -S world -B build/world
cmake --build build/world --parallel
ctest --test-dir build/world --output-on-failure
```

The runtime is deliberately independent of Android UI code so it can later be linked into the native application without giving the UI or an LLM authority to mint progress.
