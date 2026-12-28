# ICRH Executable Reference

**Status:** Initial executable reference implementation; not the production Android app.

This directory turns selected ICRH 0.1 protocol requirements into a runnable,
standard-library Python reference. It is intended to make protocol behavior
testable before porting the core rules into the repository's native C++17 app.

## Run

From this directory:

```sh
python -m unittest -v
```

No third-party package is required.

## Demonstrated properties

- Versioned event envelope and strict field validation.
- Append-only logical event ledger.
- Deterministic canonical JSON and SHA-256 integrity checks.
- Hash-linked event sequence and package checksum.
- Idempotent repeated ingestion by stable event ID.
- Collision rejection when an event ID is reused with different content.
- Whole-package validation before ingestion (no partial ingest on detected conflict).
- Reconstruction report that exposes missing evidence without promoting claims.
- Explicit statement that integrity checks do not establish semantic truth.

## Deliberate limitations

This is a reference demonstrator, not a security product. It does not yet provide
persistent storage, authenticated actor identity, digital signatures, trusted
timestamps, encryption, distributed consensus, access-control enforcement,
schema migration, or adversarial tamper resistance against a privileged attacker.
The hash chain detects modification relative to a trusted package digest; it
does not prove authorship or truth.

The current reconstruction report counts and surfaces records. It does not
adjudicate claim truth, infer authorization, or automatically resume external
actions. Those require explicit policies and a Founder-controlled decision layer.

## Acceptance boundary

Passing these tests establishes only that this reference implementation passes
the included host tests in the tested environment. It does not establish that
the Android app exists, that the reference is production-ready, or that continuity
is semantically correct in every use case.
