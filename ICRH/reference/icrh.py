"""ICRH reference engine — executable protocol demonstrator.

This is a standard-library reference implementation, not the production Android
application or a cryptographic identity/authentication system.
"""
from __future__ import annotations

import hashlib
import json
import sqlite3
import time
import uuid
from datetime import datetime, timezone
from typing import Any

FORMAT_VERSION = "icrh-package/1"
EVENT_SCHEMA_VERSION = "1"
PROVENANCE = {"founder-provided", "verified-by-artifact", "unknown", "external-assertion"}
EVENT_TYPES = {
    "claim.recorded", "evidence.registered", "decision.recorded",
    "action.state_changed", "issue.recorded", "note.recorded",
    "claim.adjudicated", "record.superseded",
}
ACTION_STATES = {"proposed", "authorized", "attempted", "observed", "verified",
                 "failed", "cancelled", "ambiguous"}


class ICRHError(ValueError):
    """Invalid or conflicting ICRH data."""


MAX_SAFE_INTEGER = (1 << 53) - 1


def _validate_canonical_value(value: Any) -> None:
    """Enforce the portable JSON data model used by canonical profile v1."""
    if value is None or isinstance(value, bool):
        return
    if isinstance(value, str):
        value.encode("utf-8")
        return
    if isinstance(value, int):
        if -MAX_SAFE_INTEGER <= value <= MAX_SAFE_INTEGER:
            return
        raise ValueError("Integer is outside the portable safe range")
    if isinstance(value, list):
        for item in value:
            _validate_canonical_value(item)
        return
    if isinstance(value, dict):
        for key, item in value.items():
            if not isinstance(key, str):
                raise ValueError("Object keys must be strings")
            key.encode("utf-8")
            _validate_canonical_value(item)
        return
    raise ValueError("Value is outside the portable JSON data model")


def canonical(value: Any) -> bytes:
    try:
        _validate_canonical_value(value)
        encoded = json.dumps(value, sort_keys=True, separators=(",", ":"),
                             ensure_ascii=False, allow_nan=False)
        return encoded.encode("utf-8")
    except (TypeError, ValueError, UnicodeEncodeError, OverflowError, RecursionError):
        raise ICRHError("Value is not valid canonical JSON v1") from None


def digest(value: Any) -> str:
    return hashlib.sha256(canonical(value)).hexdigest()


def now() -> str:
    return datetime.now(timezone.utc).isoformat()


def validate_aware_timestamp(value: Any, field_name: str) -> None:
    """Require an ISO-8601 timestamp with an explicit UTC offset."""
    if not isinstance(value, str):
        raise ICRHError(f"{field_name} must be a timezone-aware ISO-8601 timestamp")
    try:
        parsed = datetime.fromisoformat(value.replace("Z", "+00:00"))
    except (ValueError, AttributeError):
        raise ICRHError(f"{field_name} must be a timezone-aware ISO-8601 timestamp") from None
    if parsed.tzinfo is None or parsed.utcoffset() is None:
        raise ICRHError(f"{field_name} must include an explicit UTC offset")


def new_event(event_type: str, actor_id: str, actor_kind: str,
              provenance: str, payload: dict[str, Any],
              *, event_id: str | None = None,
              links: list[str] | None = None,
              evidence_refs: list[str] | None = None,
              occurred_at: str | None = None) -> dict[str, Any]:
    event = {
        "event_id": str(uuid.uuid4()) if event_id is None else event_id,
        "event_type": event_type,
        "schema_version": EVENT_SCHEMA_VERSION,
        "occurred_at": now() if occurred_at is None else occurred_at,
        "actor": {"id": actor_id, "kind": actor_kind},
        "provenance": provenance,
        "payload": payload,
        "links": [] if links is None else links,
        "evidence_refs": [] if evidence_refs is None else evidence_refs,
    }
    validate_event(event)
    return event


def validate_event(event: dict[str, Any]) -> None:
    required = {"event_id", "event_type", "schema_version", "occurred_at",
                "actor", "provenance", "payload", "links", "evidence_refs"}
    if not isinstance(event, dict) or set(event) != required:
        raise ICRHError("Event has missing or unexpected top-level fields")
    try:
        uuid.UUID(event["event_id"])
    except (ValueError, TypeError, AttributeError):
        raise ICRHError("event_id must be a UUID") from None
    if not isinstance(event["event_type"], str) or event["event_type"] not in EVENT_TYPES:
        raise ICRHError("Unsupported event_type")
    if event["schema_version"] != EVENT_SCHEMA_VERSION:
        raise ICRHError("Unsupported event schema version")
    if not isinstance(event["provenance"], str) or event["provenance"] not in PROVENANCE:
        raise ICRHError("Unknown provenance class")
    if not isinstance(event["actor"], dict) or not all(
        isinstance(event["actor"].get(k), str) and event["actor"][k].strip()
        for k in ("id", "kind")
    ):
        raise ICRHError("actor requires non-empty id and kind")
    if not isinstance(event["payload"], dict):
        raise ICRHError("payload must be an object")
    if not isinstance(event["links"], list) or not all(
        isinstance(x, str) and x.strip() for x in event["links"]
    ):
        raise ICRHError("links must be a list of non-empty strings")
    if not isinstance(event["evidence_refs"], list) or not all(
        isinstance(x, str) and x.strip() for x in event["evidence_refs"]
    ):
        raise ICRHError("evidence_refs must be a list of non-empty strings")
    validate_aware_timestamp(event["occurred_at"], "occurred_at")
    if event["event_type"] == "action.state_changed":
        state = event["payload"].get("state")
        if not isinstance(state, str) or state not in ACTION_STATES:
            raise ICRHError("Invalid action state")
    try:
        _validate_canonical_value(event)
    except (TypeError, ValueError, UnicodeEncodeError, RecursionError):
        raise ICRHError("Event contains non-portable canonical JSON values") from None


def seal_package(events: list[dict[str, Any]]) -> dict[str, Any]:
    """Create a deterministic, integrity-checkable package."""
    previous = "GENESIS"
    chained = []
    seen = set()
    for event in events:
        validate_event(event)
        if event["event_id"] in seen:
            raise ICRHError("Duplicate event_id in package")
        seen.add(event["event_id"])
        body = {"event": event, "previous_hash": previous}
        event_hash = digest(body)
        chained.append({**body, "event_hash": event_hash})
        previous = event_hash
    body = {
        "format_version": FORMAT_VERSION,
        "created_at": now(),
        "event_count": len(chained),
        "events": chained,
        "head_hash": previous,
    }
    return {**body, "package_sha256": digest(body)}


def verify_package(package: dict[str, Any]) -> dict[str, Any]:
    """Verify bytes/integrity and structure; does not establish truth."""
    if not isinstance(package, dict):
        raise ICRHError("Package must be an object")
    expected = {"format_version", "created_at", "event_count",
                "events", "head_hash", "package_sha256"}
    if set(package) != expected:
        raise ICRHError("Package has missing or unexpected fields")
    if package["format_version"] != FORMAT_VERSION:
        raise ICRHError("Unsupported package format")
    body = {k: v for k, v in package.items() if k != "package_sha256"}
    if digest(body) != package["package_sha256"]:
        raise ICRHError("Package checksum mismatch")
    validate_aware_timestamp(package["created_at"], "created_at")
    if not isinstance(package["events"], list):
        raise ICRHError("events must be a list")
    if isinstance(package["event_count"], bool) or not isinstance(package["event_count"], int) or package["event_count"] != len(package["events"]):
        raise ICRHError("event_count mismatch")
    previous = "GENESIS"
    ids = set()
    for item in package["events"]:
        if not isinstance(item, dict) or set(item) != {"event", "previous_hash", "event_hash"}:
            raise ICRHError("Malformed chained event")
        validate_event(item["event"])
        event_id = item["event"]["event_id"]
        if event_id in ids:
            raise ICRHError("Duplicate event_id")
        ids.add(event_id)
        if item["previous_hash"] != previous:
            raise ICRHError("Broken event chain")
        calculated = digest({"event": item["event"], "previous_hash": previous})
        if calculated != item["event_hash"]:
            raise ICRHError("Event hash mismatch")
        previous = calculated
    if package["head_hash"] != previous:
        raise ICRHError("head_hash mismatch")
    return {
        "integrity": "passed",
        "structure": "valid",
        "event_count": len(ids),
        "head_hash": previous,
        "semantic_truth": "not_established_by_integrity_check",
    }


class EventLedger:
    """Append-only logical ledger with idempotent ingestion by event_id."""

    def __init__(self) -> None:
        self._events: dict[str, dict[str, Any]] = {}

    def append(self, event: dict[str, Any]) -> str:
        validate_event(event)
        key = event["event_id"]
        existing = self._events.get(key)
        if existing is not None:
            if canonical(existing) == canonical(event):
                return "duplicate-no-op"
            raise ICRHError("event_id collision: same ID, different content")
        self._events[key] = json.loads(canonical(event))
        return "appended"

    def ingest(self, package: dict[str, Any]) -> dict[str, int]:
        verify_package(package)  # validate whole package before mutation
        incoming = [x["event"] for x in package["events"]]
        for event in incoming:
            old = self._events.get(event["event_id"])
            if old is not None and canonical(old) != canonical(event):
                raise ICRHError("event_id collision: package not ingested")
        added = 0
        duplicates = 0
        for event in incoming:
            result = self.append(event)
            added += result == "appended"
            duplicates += result == "duplicate-no-op"
        return {"added": added, "duplicates": duplicates}

    def export(self) -> dict[str, Any]:
        return seal_package(list(self._events.values()))

    def events(self) -> list[dict[str, Any]]:
        return [json.loads(canonical(e)) for e in self._events.values()]

    def reconstruction_report(self, required_evidence: list[str] | None = None) -> dict[str, Any]:
        events = self.events()
        if required_evidence is not None and (
            not isinstance(required_evidence, list)
            or any(not isinstance(item, str) or not item.strip() for item in required_evidence)
        ):
            raise ICRHError("required_evidence must be a list of non-empty strings")
        registered = {
            evidence_id
            for e in events if e["event_type"] == "evidence.registered"
            if isinstance((evidence_id := e["payload"].get("evidence_id")), str) and evidence_id.strip()
        }
        required = set(required_evidence or [])
        missing = sorted(required - registered)
        claims = [e for e in events if e["event_type"] == "claim.recorded"]
        decisions = [e for e in events if e["event_type"] == "decision.recorded"]
        unresolved = [e for e in events if e["event_type"] == "issue.recorded"
                      and e["payload"].get("status", "open") == "open"]
        return {
            "record_count": len(events),
            "claims_recorded": len(claims),
            "decisions_recorded": len(decisions),
            "evidence_registered": len(registered),
            "required_evidence_missing": missing,
            "unresolved_issues": [e["event_id"] for e in unresolved],
            "reconstruction": "complete",
            "evidence_availability": "partial" if missing else "complete",
            "semantic_adjudication": "pending",
            "authorization": "requires_review" if decisions else "not_assessed",
            "claim_status_promotion": "none",
            "limitation": "Reconstruction completeness does not establish claim truth.",
        }


def _enable_wal_with_bounded_lock_retry(connection: sqlite3.Connection) -> None:
    """Enable WAL, retrying only transient SQLite busy/locked initialization races."""
    deadline = time.monotonic() + 5.0
    delay = 0.01
    while True:
        try:
            cursor = connection.execute("PRAGMA journal_mode = WAL")
            row = cursor.fetchone()
            mode = row[0] if row and isinstance(row[0], str) else None
            if mode is None or mode.lower() != "wal":
                raise sqlite3.DatabaseError(
                    f"SQLite did not enable WAL mode (reported {mode!r})"
                )
            return
        except sqlite3.OperationalError as exc:
            code = getattr(exc, "sqlite_errorcode", None)
            # SQLite result-code constants are absent from older Python
            # sqlite3 modules. SQLite's primary BUSY/LOCKED codes are stable
            # (5 and 6), so retain the message fallback on those runtimes.
            busy_codes = (
                getattr(sqlite3, "SQLITE_BUSY", 5),
                getattr(sqlite3, "SQLITE_LOCKED", 6),
            )
            if code is not None:
                # An available SQLite result code is authoritative. Do not
                # retry a non-BUSY/LOCKED failure merely because its message
                # happens to contain the word "locked".
                is_busy = (code & 0xFF) in busy_codes
            else:
                # Older runtimes may omit sqlite_errorcode. Match only
                # SQLite's known lock diagnostics; substring matching would
                # also retry messages such as "database is not locked".
                message = str(exc).strip().lower()
                lock_messages = (
                    "database is locked",
                    "database table is locked",
                    "database schema is locked",
                )
                is_busy = any(
                    message == prefix or message.startswith(prefix + ": ")
                    for prefix in lock_messages
                )
            remaining = deadline - time.monotonic()
            if not is_busy or remaining <= 0:
                raise
            time.sleep(min(delay, remaining))
            # Do not issue another SQLite call if backoff consumed the retry budget.
            if time.monotonic() >= deadline:
                raise
            delay = min(delay * 2, 0.25)


class SQLiteEventLedger(EventLedger):
    """Durable, append-only SQLite ledger.

    SQLite transactions serialize writers and make package ingestion atomic.
    WAL plus synchronous=FULL requests durable commits from SQLite; this is
    local-process persistence, not authenticated or privileged-attacker-proof
    storage. The database must be protected by the host application's storage
    boundary. One instance is intended for use from one thread.
    """

    DATABASE_VERSION = 2

    def __init__(self, path: str) -> None:
        self._connection = sqlite3.connect(path, timeout=5.0, isolation_level=None)
        self._closed = False
        try:
            self._connection.execute("PRAGMA busy_timeout = 5000")
            _enable_wal_with_bounded_lock_retry(self._connection)
            self._connection.execute("PRAGMA synchronous = FULL")
            version = self._connection.execute("PRAGMA user_version").fetchone()[0]
            if version > self.DATABASE_VERSION:
                raise ICRHError("SQLite ledger schema is newer than this implementation")
            self._connection.execute(
                """
                CREATE TABLE IF NOT EXISTS events (
                    sequence INTEGER PRIMARY KEY AUTOINCREMENT,
                    event_id TEXT NOT NULL UNIQUE,
                    event_json TEXT NOT NULL,
                    event_sha256 TEXT NOT NULL
                )
                """
            )
            self._connection.executescript(
                """
                CREATE TRIGGER IF NOT EXISTS events_no_update
                BEFORE UPDATE ON events
                BEGIN
                    SELECT RAISE(ABORT, 'ICRH event rows are append-only');
                END;

                CREATE TRIGGER IF NOT EXISTS events_no_delete
                BEFORE DELETE ON events
                BEGIN
                    SELECT RAISE(ABORT, 'ICRH event rows are append-only');
                END;
                """
            )
            self._connection.execute(f"PRAGMA user_version = {self.DATABASE_VERSION}")
        except Exception:
            self._connection.close()
            self._closed = True
            raise

    def _ensure_open(self) -> None:
        if self._closed:
            raise ICRHError("SQLite ledger is closed")

    @staticmethod
    def _decode_row(row: tuple[str, str]) -> dict[str, Any]:
        event_json, stored_digest = row
        try:
            event = json.loads(event_json)
            validate_event(event)
            if canonical(event).decode("utf-8") != event_json or digest(event) != stored_digest:
                raise ICRHError("Stored event integrity check failed")
            return event
        except (json.JSONDecodeError, UnicodeDecodeError, TypeError, ValueError):
            raise ICRHError("Stored event is malformed or failed integrity validation") from None

    def append(self, event: dict[str, Any]) -> str:
        self._ensure_open()
        validate_event(event)
        event_json = canonical(event).decode("utf-8")
        event_digest = digest(event)
        try:
            self._connection.execute("BEGIN IMMEDIATE")
            row = self._connection.execute(
                "SELECT event_json, event_sha256 FROM events WHERE event_id = ?",
                (event["event_id"],),
            ).fetchone()
            if row is not None:
                existing = self._decode_row(row)
                if canonical(existing).decode("utf-8") == event_json:
                    self._connection.execute("COMMIT")
                    return "duplicate-no-op"
                raise ICRHError("event_id collision: same ID, different content")
            self._connection.execute(
                "INSERT INTO events(event_id, event_json, event_sha256) VALUES (?, ?, ?)",
                (event["event_id"], event_json, event_digest),
            )
            self._connection.execute("COMMIT")
            return "appended"
        except sqlite3.Error as exc:
            if self._connection.in_transaction:
                self._connection.execute("ROLLBACK")
            raise ICRHError("SQLite ledger write failed") from exc
        except Exception:
            if self._connection.in_transaction:
                self._connection.execute("ROLLBACK")
            raise

    def ingest(self, package: dict[str, Any]) -> dict[str, int]:
        self._ensure_open()
        verify_package(package)
        incoming = [item["event"] for item in package["events"]]
        added = 0
        duplicates = 0
        try:
            self._connection.execute("BEGIN IMMEDIATE")
            # Validate every collision before inserting anything.
            for event in incoming:
                row = self._connection.execute(
                    "SELECT event_json, event_sha256 FROM events WHERE event_id = ?",
                    (event["event_id"],),
                ).fetchone()
                if row is not None:
                    existing = self._decode_row(row)
                    if canonical(existing) != canonical(event):
                        raise ICRHError("event_id collision: package not ingested")
                    duplicates += 1
            for event in incoming:
                row = self._connection.execute(
                    "SELECT 1 FROM events WHERE event_id = ?", (event["event_id"],)
                ).fetchone()
                if row is not None:
                    continue
                event_json = canonical(event).decode("utf-8")
                self._connection.execute(
                    "INSERT INTO events(event_id, event_json, event_sha256) VALUES (?, ?, ?)",
                    (event["event_id"], event_json, digest(event)),
                )
                added += 1
            self._connection.execute("COMMIT")
            return {"added": added, "duplicates": duplicates}
        except sqlite3.Error as exc:
            if self._connection.in_transaction:
                self._connection.execute("ROLLBACK")
            raise ICRHError("SQLite package ingestion failed") from exc
        except Exception:
            if self._connection.in_transaction:
                self._connection.execute("ROLLBACK")
            raise

    def events(self) -> list[dict[str, Any]]:
        self._ensure_open()
        try:
            rows = self._connection.execute(
                "SELECT event_json, event_sha256 FROM events ORDER BY sequence"
            ).fetchall()
            return [self._decode_row(row) for row in rows]
        except sqlite3.Error as exc:
            raise ICRHError("SQLite ledger read failed") from exc

    def export(self) -> dict[str, Any]:
        """Export the authoritative SQLite rows, not the base class's memory map."""
        self._ensure_open()
        return seal_package(self.events())

    def close(self) -> None:
        if not self._closed:
            self._connection.close()
            self._closed = True

    def __enter__(self) -> "SQLiteEventLedger":
        self._ensure_open()
        return self

    def __exit__(self, exc_type: Any, exc: Any, traceback: Any) -> None:
        self.close()
