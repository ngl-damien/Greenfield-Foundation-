"""ICRH reference engine — executable protocol demonstrator.

This is a standard-library reference implementation, not the production Android
application or a cryptographic identity/authentication system.
"""
from __future__ import annotations

import hashlib
import json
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


def canonical(value: Any) -> bytes:
    try:
        encoded = json.dumps(value, sort_keys=True, separators=(",", ":"),
                             ensure_ascii=False, allow_nan=False)
        return encoded.encode("utf-8")
    except (TypeError, ValueError, UnicodeEncodeError, OverflowError, RecursionError):
        raise ICRHError("Value is not valid canonical JSON") from None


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
