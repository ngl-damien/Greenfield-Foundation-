# Native Android ICRH persistence slice

## What is implemented in this branch

- `GreenfieldActivity` subclasses Android `NativeActivity` and owns an app-private `IcrhStore` for the activity lifetime.
- The C++17 UI calls the Java bridge when a workspace card is selected. A successful tap appends a `note.recorded` event with the application as the asserting actor and `external-assertion` provenance; the footer reports whether the local store is ready and whether the most recent event was saved.
- `IcrhStore` uses Android's platform SQLite API. The database is app-private (`icrh_events.db`), schema version 2, with the same `events` columns as the Python reference: sequence, event ID, canonical event JSON, and SHA-256 digest.
- Append is transactional and idempotent by event ID. Reusing an ID with different content is rejected. Package import validates the entire chain and checksum before a transaction, preflights collisions, then inserts atomically.
- Startup and reads verify canonical event bytes and per-row digests. SQLite triggers reject ordinary UPDATE/DELETE statements. Version-1 databases migrate by installing those triggers.
- Package export produces the ICRH `icrh-package/1` envelope.
- Android instrumentation tests exercise the shared canonicalization fixture, package hash, append/reopen, idempotent import, collision atomicity, SQL guards, v1 migration, trigger-bypass tamper detection, navigation-event persistence, and a native workspace-card tap through the C++/JNI/Java/SQLite path.

## Canonical JSON compatibility boundary

The native implementation is tested against `ICRH/reference/fixtures/canonical-v1.json`. It sorts object keys by Unicode code point, emits compact JSON, preserves Unicode, escapes control characters, and hashes UTF-8 bytes with SHA-256.

The current native v1 serializer deliberately rejects exponent-form and non-finite numbers rather than risk silently generating a different digest from Python's serializer. The shared golden vector covers integer numeric values; this is not a claim of complete Python-float compatibility or RFC 8785/JCS conformance. Add shared vectors and explicit compatibility rules before widening the supported numeric domain.

## Trust and acceptance limits

- The app-private database is not encrypted in this change. Android app sandboxing and `allowBackup=false` reduce ordinary exposure but do not protect against a compromised/rooted device.
- SHA-256 digests and SQLite triggers detect certain accidental or unsophisticated modifications; a device owner can replace the database and recompute unkeyed digests. This is not authenticated evidence, secure key custody, trusted time, or privileged-attacker resistance.
- The current native UI records only card-navigation notes. It does not yet capture Founder decisions, claims, approvals, or external actions.
- There is no user-facing evidence archive browser, export/restore workflow, encryption, backup policy, external evidence resolver, or Android device acceptance report in this slice.
- Hosted emulator tests establish behavior on the CI emulator only. They do not establish installation or lifecycle behavior on the Founder's physical phone.

## Build and tests

```sh
gradle --no-daemon :app:connectedDebugAndroidTest
gradle --no-daemon :app:assembleDebug
```
