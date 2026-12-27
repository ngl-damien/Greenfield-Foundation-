# SQLite event ledger

SQLiteEventLedger is the durable local-storage implementation of the ICRH reference ledger. EventLedger remains the in-memory demonstrator.

## Minimal use

\`\`\`python
from icrh import SQLiteEventLedger, new_event

with SQLiteEventLedger("/private/app-data/icrh.sqlite3") as ledger:
    ledger.append(new_event(
        "claim.recorded",
        "founder-session-1",
        "human",
        "founder-provided",
        {"claim": "Example", "status": "asserted"},
    ))
    package = ledger.export()
\`\`\`

The API preserves the in-memory ledger's append, ingest, events, export, and reconstruction_report behavior. The SQLite implementation adds:

- append-only rows with a unique event ID and monotonically assigned insertion sequence; database triggers reject ordinary SQL UPDATE and DELETE operations;
- BEGIN IMMEDIATE write transactions so independent connections serialize writes;
- whole-package validation and collision preflight before any package event is inserted;
- atomic package ingestion and idempotent replay, including simultaneous writes from independent connections;
- WAL journaling and synchronous=FULL for SQLite's durable-commit mode;
- canonical JSON plus a per-row SHA-256 consistency check when reading retained events;
- rejection of a database schema version newer than the implementation; automatic version-1-to-version-2 installation of append-only guards.

## Cross-language canonicalization fixture

`fixtures/canonical-v1.json` is a shared golden vector for a future native implementation. It records the exact UTF-8 bytes and SHA-256 values for one event, its genesis-linked chain body, and a one-event package. The Python reference test verifies every recorded byte string and digest.

The current v1 canonicalization behavior is the Python serializer configuration recorded in the fixture: sorted object keys, compact separators, unescaped Unicode, non-finite numbers rejected, and UTF-8 encoding. This fixture is a compatibility contract for the covered values, not a claim that the implementation is RFC 8785/JCS or that every possible JSON numeric edge case has been standardized. A native port must pass the shared vector and add boundary vectors for any newly supported value classes before integration.

## Boundaries

This is durable local persistence, **not** a production trust system. A database hash detects accidental or partial row changes relative to its stored digest; an attacker able to rewrite both the event and digest can defeat that check. SQLite does not establish event truth, actor identity, authorization, trusted time, or external evidence availability.

The host application must place the database in protected app-private storage, define backup/export policy, and handle encryption and key custody separately. Database triggers block ordinary accidental UPDATE/DELETE operations, but a database owner can drop the triggers or rewrite the database file; they are an integrity guard, not a privileged-attacker security boundary. The reference class is intended for one thread per instance; SQLite serializes writers across separate connections, but this reference does not provide an application-level multi-process lifecycle manager. Schema version 2 is initialized automatically. Existing version-1 databases receive the append-only triggers during open; unknown newer versions fail closed rather than being silently rewritten.

The Python reference is not yet wired into the native Android app. Android persistence still requires a separately designed and tested native integration. No production claim should be inferred from these reference tests.
