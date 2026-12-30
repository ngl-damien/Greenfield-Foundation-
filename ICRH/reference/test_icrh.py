import hashlib
import json
import multiprocessing
import os
import shutil
import sqlite3
import subprocess
import tempfile
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from threading import Barrier
from icrh import EventLedger, ICRHError, SQLiteEventLedger, canonical, digest, new_event, seal_package, validate_event, verify_package


def event(event_type="claim.recorded", payload=None, event_id=None):
    return new_event(
        event_type, "founder-1", "human", "founder-provided",
        {"claim": "Example claim", "status": "asserted"} if payload is None else payload,
        event_id=event_id,
        occurred_at="2026-12-26T12:00:00+00:00",
    )


def refresh_package_checksum(package):
    body = {key: value for key, value in package.items() if key != "package_sha256"}
    package["package_sha256"] = digest(body)


def _append_event_in_process(path, event_json, start_barrier, result_queue):
    """Open an independent process-local SQLite connection and append one event."""
    try:
        item = json.loads(event_json)
        with SQLiteEventLedger(path) as ledger:
            start_barrier.wait(timeout=10)
            result_queue.put(ledger.append(item))
    except Exception as exc:
        result_queue.put(f"ERROR: {type(exc).__name__}: {exc}")

def _ingest_package_in_process(path, package_json, start_barrier, result_queue):
    """Ingest one package through an independent process-local SQLite connection."""
    try:
        package = json.loads(package_json)
        with SQLiteEventLedger(path) as ledger:
            start_barrier.wait(timeout=10)
            result_queue.put(ledger.ingest(package))
    except Exception as exc:
        result_queue.put(f"ERROR: {type(exc).__name__}: {exc}")


class ICRHTests(unittest.TestCase):
    def test_canonical_package_golden_vector(self):
        fixture_path = Path(__file__).parent / "fixtures" / "canonical-v1.json"
        fixture = json.loads(fixture_path.read_text(encoding="utf-8"))
        item = fixture["event"]
        package = fixture["package"]
        chain_body = {"event": item, "previous_hash": "GENESIS"}
        package_body = {key: value for key, value in package.items()
                        if key != "package_sha256"}
        expected = fixture["canonicalization"]

        self.assertEqual(canonical(item).decode("utf-8"),
                         expected["canonical_event_utf8"])
        self.assertEqual(canonical(chain_body).decode("utf-8"),
                         expected["canonical_chain_body_utf8"])
        self.assertEqual(digest(chain_body), expected["event_sha256"])
        self.assertEqual(canonical(package_body).decode("utf-8"),
                         expected["canonical_package_body_utf8"])
        self.assertEqual(digest(package_body), expected["package_sha256"])
        self.assertEqual(verify_package(package)["integrity"], "passed")

    def test_canonical_v1_portable_boundary_vectors(self):
        fixture_path = Path(__file__).parent / "fixtures" / "canonical-v1.json"
        fixture = json.loads(fixture_path.read_text(encoding="utf-8"))
        expected = fixture["canonicalization"]
        bounds = {"max": (2 ** 53) - 1, "min": -((2 ** 53) - 1)}
        unicode_keys = {"\U00010000": 2, "\uE000": 1}
        self.assertEqual(
            canonical(bounds).decode("utf-8"),
            expected["safe_integer_bounds_utf8"],
        )
        self.assertEqual(
            canonical(unicode_keys).decode("utf-8"),
            expected["unicode_key_order_utf8"],
        )

    def test_canonical_v1_rejects_nonportable_json_values(self):
        invalid_values = (
            0.0, -0.0, 1.25, 2 ** 53, -(2 ** 53),
            {1: "non-string key"}, {"python-only tuple": (1, 2)},
        )
        for value in invalid_values:
            with self.subTest(value=value):
                with self.assertRaisesRegex(ICRHError, "canonical JSON"):
                    canonical(value)
        with self.assertRaisesRegex(ICRHError, "canonical JSON"):
            event(payload={"score": 1.0})

    def test_cpp17_canonical_v1_matches_shared_golden_vectors(self):
        compiler = shutil.which("c++")
        if compiler is None:
            self.skipTest("C++17 compiler unavailable; native conformance not exercised")
        fixture_path = Path(__file__).parent / "fixtures" / "canonical-v1.json"
        fixture = json.loads(fixture_path.read_text(encoding="utf-8"))
        expected = fixture["canonicalization"]
        source = Path(__file__).parent / "native" / "canonical_v1.cpp"
        escaped = {"escaped": 'quote" slash\\ line\n tab\t control\u0001'}
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / "canonical-v1"
            subprocess.run(
                [compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror",
                 str(source), "-o", str(executable)],
                check=True, capture_output=True, text=True,
            )
            output = subprocess.run(
                [str(executable), expected["event_sha256"]],
                check=True, capture_output=True, text=True,
            ).stdout.splitlines()
        self.assertEqual(len(output), 6)
        self.assertEqual(output[0], expected["canonical_event_utf8"])
        self.assertEqual(output[1], expected["canonical_chain_body_utf8"])
        self.assertEqual(output[2], expected["canonical_package_body_utf8"])
        self.assertEqual(output[3], expected["safe_integer_bounds_utf8"])
        self.assertEqual(output[4], expected["unicode_key_order_utf8"])
        self.assertEqual(output[5], expected["escaped_string_utf8"])
        self.assertEqual(hashlib.sha256(output[1].encode("utf-8")).hexdigest(),
                         expected["event_sha256"])
        self.assertEqual(hashlib.sha256(output[2].encode("utf-8")).hexdigest(),
                         expected["package_sha256"])
        self.assertEqual(canonical(escaped).decode("utf-8"),
                         expected["escaped_string_utf8"])

    def test_package_integrity_and_scope(self):
        report = verify_package(seal_package([event()]))
        self.assertEqual(report["integrity"], "passed")
        self.assertEqual(report["semantic_truth"], "not_established_by_integrity_check")

    def test_tampering_is_detected(self):
        package = seal_package([event()])
        package["events"][0]["event"]["payload"]["claim"] = "tampered"
        with self.assertRaises(ICRHError):
            verify_package(package)

    def test_non_finite_json_number_is_rejected_as_icrh_error(self):
        package = seal_package([event()])
        package["events"][0]["event"]["payload"]["score"] = float("nan")
        with self.assertRaisesRegex(ICRHError, "canonical JSON"):
            verify_package(package)

    def test_repeated_ingestion_is_idempotent(self):
        ledger = EventLedger()
        package = seal_package([event()])
        self.assertEqual(ledger.ingest(package), {"added": 1, "duplicates": 0})
        self.assertEqual(ledger.ingest(package), {"added": 0, "duplicates": 1})
        self.assertEqual(len(ledger.events()), 1)

    def test_same_id_different_payload_is_conflict(self):
        first = event(event_id="11111111-1111-4111-8111-111111111111")
        second = event(payload={"claim": "Different"}, event_id=first["event_id"])
        ledger = EventLedger()
        ledger.append(first)
        with self.assertRaises(ICRHError):
            ledger.append(second)

    def test_package_collision_is_atomic(self):
        ledger = EventLedger()
        first = event(event_id="22222222-2222-4222-8222-222222222222")
        ledger.append(first)
        conflict = event(payload={"claim": "Changed"}, event_id=first["event_id"])
        another = event(event_id="33333333-3333-4333-8333-333333333333")
        with self.assertRaises(ICRHError):
            ledger.ingest(seal_package([another, conflict]))
        self.assertEqual(len(ledger.events()), 1)

    def test_missing_evidence_does_not_upgrade_claim(self):
        ledger = EventLedger()
        ledger.append(event(payload={"claim": "Transfer complete", "status": "asserted"}))
        report = ledger.reconstruction_report(["transfer-receipt"])
        self.assertEqual(report["required_evidence_missing"], ["transfer-receipt"])
        self.assertEqual(report["claim_status_promotion"], "none")

    def test_action_state_is_constrained(self):
        with self.assertRaises(ICRHError):
            event("action.state_changed", {"state": "completed"})

    def test_explicit_empty_or_falsey_factory_arguments_are_not_silently_defaulted(self):
        args = ("claim.recorded", "founder-1", "human", "founder-provided", {"claim": "x"})
        with self.subTest(field="event_id"):
            with self.assertRaises(ICRHError):
                new_event(*args, event_id="")
        with self.subTest(field="occurred_at"):
            with self.assertRaises(ICRHError):
                new_event(*args, occurred_at="")
        with self.subTest(field="links"):
            with self.assertRaises(ICRHError):
                new_event(*args, links=())
        with self.subTest(field="evidence_refs"):
            with self.assertRaises(ICRHError):
                new_event(*args, evidence_refs="")

    def test_unhashable_event_type_and_provenance_are_rejected_as_icrh_errors(self):
        malformed = event()
        malformed["event_type"] = ["claim.recorded"]
        with self.assertRaises(ICRHError):
            validate_event(malformed)

        malformed = event()
        malformed["provenance"] = []
        with self.assertRaises(ICRHError):
            validate_event(malformed)
    def test_unhashable_action_state_is_rejected_as_icrh_error(self):
        with self.assertRaises(ICRHError):
            event("action.state_changed", {"state": ["verified"]})

    def test_non_object_chained_event_is_rejected_as_icrh_error(self):
        package = seal_package([event()])
        package["events"][0] = ["not", "an", "event-envelope"]
        refresh_package_checksum(package)
        with self.assertRaisesRegex(ICRHError, "Malformed chained event"):
            verify_package(package)

    def test_boolean_event_count_is_not_accepted_as_integer_count(self):
        package = seal_package([event()])
        package["event_count"] = True
        refresh_package_checksum(package)
        with self.assertRaisesRegex(ICRHError, "event_count mismatch"):
            verify_package(package)

    def test_invalid_package_timestamp_is_rejected(self):
        for timestamp in ("yesterday", "2026-12-26T12:00:00"):
            package = seal_package([event()])
            package["created_at"] = timestamp
            refresh_package_checksum(package)
            with self.subTest(timestamp=timestamp):
                with self.assertRaisesRegex(ICRHError, "created_at"):
                    verify_package(package)

    def test_event_timestamp_requires_explicit_timezone(self):
        malformed = event()
        malformed["occurred_at"] = "2026-12-26T12:00:00"
        with self.assertRaisesRegex(ICRHError, "occurred_at"):
            validate_event(malformed)

    def test_blank_links_and_evidence_references_are_rejected(self):
        malformed = event()
        malformed["links"] = ["   "]
        with self.assertRaisesRegex(ICRHError, "links"):
            validate_event(malformed)

        malformed = event()
        malformed["evidence_refs"] = [""]
        with self.assertRaisesRegex(ICRHError, "evidence_refs"):
            validate_event(malformed)

    def test_missing_or_empty_evidence_id_is_not_counted_as_registered(self):
        ledger = EventLedger()
        ledger.append(event("evidence.registered", {}))
        ledger.append(event("evidence.registered", {"evidence_id": ""}))
        ledger.append(event("evidence.registered", {"evidence_id": None}))
        ledger.append(event("evidence.registered", {"evidence_id": 42}))
        ledger.append(event("evidence.registered", {"evidence_id": "   "}))
        report = ledger.reconstruction_report(["receipt-1"])
        self.assertEqual(report["evidence_registered"], 0)
        self.assertEqual(report["required_evidence_missing"], ["receipt-1"])
        self.assertEqual(report["evidence_availability"], "partial")

    def test_invalid_required_evidence_input_is_rejected_as_icrh_error(self):
        ledger = EventLedger()
        for invalid in ("receipt-1", ["", "receipt-1"], ["   "], [["nested"]], [{"id": "receipt-1"}]):
            with self.subTest(invalid=invalid):
                with self.assertRaisesRegex(ICRHError, "required_evidence"):
                    ledger.reconstruction_report(invalid)
        self.assertEqual(ledger.reconstruction_report([])["evidence_availability"], "complete")

    def test_export_round_trip(self):
        ledger = EventLedger()
        ledger.append(event())
        package = ledger.export()
        second = EventLedger()
        second.ingest(package)
        self.assertEqual(second.events(), ledger.events())

    def test_sqlite_ledger_rejects_memory_database_without_wal_durability(self):
        # SQLite reports journal_mode=memory for :memory: databases even when
        # asked for WAL. The durable ledger must not silently accept that mode.
        with self.assertRaisesRegex(sqlite3.DatabaseError, "WAL"):
            SQLiteEventLedger(":memory:")

    def test_sqlite_ledger_persists_idempotently_and_exports_database_rows(self):
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, "events.sqlite3")
            first = event(event_id="44444444-4444-4444-8444-444444444444")
            second = event(
                payload={"claim": "SQLite persistence survives restart"},
                event_id="55555555-5555-4555-8555-555555555555",
            )
            with SQLiteEventLedger(path) as ledger:
                self.assertEqual(ledger.append(first), "appended")
                self.assertEqual(ledger.append(first), "duplicate-no-op")
                self.assertEqual(ledger.events(), [first])
                exported = ledger.export()
                self.assertEqual(verify_package(exported)["event_count"], 1)
            with SQLiteEventLedger(path) as reopened:
                self.assertEqual(reopened.events(), [first])
                self.assertEqual(reopened.append(first), "duplicate-no-op")
                self.assertEqual(reopened.append(second), "appended")
                package = reopened.export()
                self.assertEqual(verify_package(package)["event_count"], 2)
            with SQLiteEventLedger(path) as final:
                self.assertEqual(final.events(), [first, second])

    def test_sqlite_package_ingestion_is_atomic_on_event_id_collision(self):
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, "events.sqlite3")
            first = event(event_id="66666666-6666-4666-8666-666666666666")
            conflict = event(
                payload={"claim": "different content"},
                event_id=first["event_id"],
            )
            another = event(event_id="77777777-7777-4777-8777-777777777777")
            with SQLiteEventLedger(path) as ledger:
                ledger.append(first)
                with self.assertRaises(ICRHError):
                    ledger.ingest(seal_package([another, conflict]))
                self.assertEqual(ledger.events(), [first])


    def test_sqlite_ledger_survives_close_and_reopen(self):
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "continuity.sqlite3")
            first = event()
            with SQLiteEventLedger(path) as ledger:
                self.assertEqual(ledger.append(first), "appended")
                self.assertEqual(ledger.events(), [first])
            with SQLiteEventLedger(path) as reopened:
                self.assertEqual(reopened.events(), [first])
                self.assertEqual(verify_package(reopened.export())["event_count"], 1)
                self.assertEqual(reopened.reconstruction_report()["record_count"], 1)

    def test_sqlite_ingestion_is_idempotent_after_restart(self):
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "continuity.sqlite3")
            package = seal_package([event(), event("note.recorded", {"note": "second"})])
            with SQLiteEventLedger(path) as ledger:
                self.assertEqual(ledger.ingest(package), {"added": 2, "duplicates": 0})
            with SQLiteEventLedger(path) as reopened:
                self.assertEqual(reopened.ingest(package), {"added": 0, "duplicates": 2})
                self.assertEqual(len(reopened.events()), 2)

    def test_sqlite_package_collision_is_atomic(self):
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "continuity.sqlite3")
            first = event(event_id="44444444-4444-4444-8444-444444444444")
            conflict = event(payload={"claim": "changed"}, event_id=first["event_id"])
            another = event(event_id="55555555-5555-4555-8555-555555555555")
            with SQLiteEventLedger(path) as ledger:
                ledger.append(first)
                with self.assertRaisesRegex(ICRHError, "package not ingested"):
                    ledger.ingest(seal_package([another, conflict]))
                self.assertEqual(ledger.events(), [first])

    def test_sqlite_database_rejects_event_updates_and_deletes(self):
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "continuity.sqlite3")
            original = event()
            with SQLiteEventLedger(path) as ledger:
                ledger.append(original)
            connection = sqlite3.connect(path)
            try:
                with self.assertRaisesRegex(sqlite3.IntegrityError, "append-only"):
                    connection.execute(
                        "UPDATE events SET event_json = replace(event_json, ?, ?)",
                        ("Example claim", "Tampered claim"),
                    )
                connection.rollback()
                with self.assertRaisesRegex(sqlite3.IntegrityError, "append-only"):
                    connection.execute("DELETE FROM events")
                connection.rollback()
            finally:
                connection.close()
            with SQLiteEventLedger(path) as reopened:
                self.assertEqual(reopened.events(), [original])

    def test_sqlite_v1_database_migrates_append_only_guards(self):
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "legacy.sqlite3")
            original = event()
            with SQLiteEventLedger(path) as ledger:
                ledger.append(original)
            connection = sqlite3.connect(path)
            try:
                connection.execute("DROP TRIGGER events_no_update")
                connection.execute("DROP TRIGGER events_no_delete")
                connection.execute("PRAGMA user_version = 1")
                connection.commit()
            finally:
                connection.close()
            with SQLiteEventLedger(path) as migrated:
                self.assertEqual(migrated.events(), [original])
            connection = sqlite3.connect(path)
            try:
                with self.assertRaisesRegex(sqlite3.IntegrityError, "append-only"):
                    connection.execute("DELETE FROM events")
            finally:
                connection.close()

    def test_sqlite_detects_tampering_after_trigger_bypass(self):
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "tampered.sqlite3")
            original = event()
            with SQLiteEventLedger(path) as ledger:
                ledger.append(original)
            connection = sqlite3.connect(path)
            try:
                # Simulate a database owner bypassing the ordinary mutation guard.
                connection.execute("DROP TRIGGER events_no_update")
                connection.execute(
                    "UPDATE events SET event_json = replace(event_json, ?, ?)",
                    ("Example claim", "Tampered claim"),
                )
                connection.commit()
            finally:
                connection.close()
            with SQLiteEventLedger(path) as reopened:
                with self.assertRaisesRegex(ICRHError, "integrity"):
                    reopened.events()

    def test_sqlite_concurrent_connections_deduplicate_the_same_event(self):
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "continuity.sqlite3")
            # Initialize the schema before the two independent writer connections race.
            with SQLiteEventLedger(path):
                pass
            item = event()
            barrier = Barrier(2)

            def append_from_independent_connection():
                with SQLiteEventLedger(path) as ledger:
                    barrier.wait(timeout=3)
                    return ledger.append(item)

            with ThreadPoolExecutor(max_workers=2) as executor:
                futures = [
                    executor.submit(append_from_independent_connection)
                    for _ in range(2)
                ]
                results = [future.result(timeout=10) for future in futures]

            self.assertCountEqual(results, ["appended", "duplicate-no-op"])
            with SQLiteEventLedger(path) as reopened:
                self.assertEqual(reopened.events(), [item])

    def test_sqlite_concurrent_connections_deduplicate_same_package_ingestion(self):
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "concurrent-ingest.sqlite3")
            package = seal_package([
                event(event_id="88888888-8888-4888-8888-888888888888"),
                event("note.recorded", {"note": "shared import"},
                      event_id="99999999-9999-4999-8999-999999999999"),
            ])
            with SQLiteEventLedger(path):
                pass
            barrier = Barrier(2)

            def ingest_from_independent_connection():
                with SQLiteEventLedger(path) as ledger:
                    barrier.wait(timeout=3)
                    return ledger.ingest(package)

            with ThreadPoolExecutor(max_workers=2) as executor:
                futures = [
                    executor.submit(ingest_from_independent_connection)
                    for _ in range(2)
                ]
                results = [future.result(timeout=10) for future in futures]

            self.assertCountEqual(
                results,
                [{"added": 2, "duplicates": 0},
                 {"added": 0, "duplicates": 2}],
            )
            with SQLiteEventLedger(path) as reopened:
                self.assertEqual(
                    reopened.events(),
                    [item["event"] for item in package["events"]],
                )

    def test_sqlite_concurrent_conflicting_package_imports_are_atomic(self):
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "concurrent-collision.sqlite3")
            shared_id = "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa"
            package_a = seal_package([
                event(payload={"claim": "writer A"}, event_id=shared_id),
                event("note.recorded", {"note": "A companion"},
                      event_id="bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb"),
            ])
            package_b = seal_package([
                event(payload={"claim": "writer B"}, event_id=shared_id),
                event("note.recorded", {"note": "B companion"},
                      event_id="cccccccc-cccc-4ccc-8ccc-cccccccccccc"),
            ])
            with SQLiteEventLedger(path):
                pass
            barrier = Barrier(2)

            def ingest_from_independent_connection(package):
                with SQLiteEventLedger(path) as ledger:
                    barrier.wait(timeout=3)
                    try:
                        return ledger.ingest(package)
                    except ICRHError as exc:
                        return str(exc)

            with ThreadPoolExecutor(max_workers=2) as executor:
                futures = [
                    executor.submit(ingest_from_independent_connection, package_a),
                    executor.submit(ingest_from_independent_connection, package_b),
                ]
                results = [future.result(timeout=10) for future in futures]

            accepted = [result for result in results if isinstance(result, dict)]
            rejected = [result for result in results if isinstance(result, str)]
            self.assertEqual(len(accepted), 1)
            self.assertEqual(accepted[0], {"added": 2, "duplicates": 0})
            self.assertEqual(len(rejected), 1)
            self.assertIn("event_id collision", rejected[0])

            with SQLiteEventLedger(path) as reopened:
                persisted = reopened.events()
            accepted_events = [
                [item["event"] for item in package["events"]]
                for package in (package_a, package_b)
            ]
            self.assertIn(persisted, accepted_events)


    def test_sqlite_concurrent_processes_append_distinct_events_without_loss(self):
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "multi-process.sqlite3")
            # Separate schema creation from the writer race: this test measures
            # concurrent transactions, not the already-covered first-open race.
            with SQLiteEventLedger(path):
                pass

            items = [
                event(event_id=f"{index:08x}-aaaa-4aaa-8aaa-{index:012x}")
                for index in range(1, 5)
            ]
            context = multiprocessing.get_context("spawn")
            barrier = context.Barrier(len(items))
            results_queue = context.Queue()
            processes = [
                context.Process(
                    target=_append_event_in_process,
                    args=(path, json.dumps(item), barrier, results_queue),
                )
                for item in items
            ]
            try:
                for process in processes:
                    process.start()
                results = [results_queue.get(timeout=20) for _ in processes]
                for process in processes:
                    process.join(timeout=20)
                    self.assertFalse(process.is_alive(), "SQLite writer process did not exit")
                    self.assertEqual(process.exitcode, 0)
            finally:
                for process in processes:
                    if process.is_alive():
                        process.terminate()
                        process.join(timeout=5)
                results_queue.close()
                results_queue.join_thread()

            self.assertEqual(results, ["appended"] * len(items))
            with SQLiteEventLedger(path) as reopened:
                persisted = reopened.events()
                self.assertCountEqual(
                    [item["event_id"] for item in persisted],
                    [item["event_id"] for item in items],
                )
                self.assertEqual(verify_package(reopened.export())["event_count"], len(items))

    def test_sqlite_concurrent_processes_deduplicate_same_event_id(self):
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "multi-process-duplicate.sqlite3")
            with SQLiteEventLedger(path):
                pass
            item = event(event_id="dddddddd-dddd-4ddd-8ddd-dddddddddddd")
            process_count = 4
            context = multiprocessing.get_context("spawn")
            barrier = context.Barrier(process_count)
            results_queue = context.Queue()
            processes = [
                context.Process(
                    target=_append_event_in_process,
                    args=(path, json.dumps(item), barrier, results_queue),
                )
                for _ in range(process_count)
            ]
            try:
                for process in processes:
                    process.start()
                results = [results_queue.get(timeout=20) for _ in processes]
                for process in processes:
                    process.join(timeout=20)
                    self.assertFalse(process.is_alive(), "SQLite writer process did not exit")
                    self.assertEqual(process.exitcode, 0)
            finally:
                for process in processes:
                    if process.is_alive():
                        process.terminate()
                        process.join(timeout=5)
                results_queue.close()
                results_queue.join_thread()

            self.assertCountEqual(
                results,
                ["appended"] + ["duplicate-no-op"] * (process_count - 1),
            )
            with SQLiteEventLedger(path) as reopened:
                self.assertEqual(reopened.events(), [item])
                self.assertEqual(verify_package(reopened.export())["event_count"], 1)


    def test_sqlite_concurrent_processes_reject_conflicting_package_imports_atomically(self):
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "multi-process-collision.sqlite3")
            with SQLiteEventLedger(path):
                pass

            shared_id = "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa"
            package_a = seal_package([
                event(payload={"claim": "writer A"}, event_id=shared_id),
                event("note.recorded", {"note": "A companion"},
                      event_id="bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb"),
            ])
            package_b = seal_package([
                event(payload={"claim": "writer B"}, event_id=shared_id),
                event("note.recorded", {"note": "B companion"},
                      event_id="cccccccc-cccc-4ccc-8ccc-cccccccccccc"),
            ])

            context = multiprocessing.get_context("spawn")
            barrier = context.Barrier(2)
            results_queue = context.Queue()
            processes = [
                context.Process(
                    target=_ingest_package_in_process,
                    args=(path, json.dumps(package), barrier, results_queue),
                )
                for package in (package_a, package_b)
            ]
            try:
                for process in processes:
                    process.start()
                results = [results_queue.get(timeout=20) for _ in processes]
                for process in processes:
                    process.join(timeout=20)
                    self.assertFalse(process.is_alive(), "SQLite ingestion process did not exit")
                    self.assertEqual(process.exitcode, 0)
            finally:
                for process in processes:
                    if process.is_alive():
                        process.terminate()
                        process.join(timeout=5)
                results_queue.close()
                results_queue.join_thread()

            accepted = [result for result in results if isinstance(result, dict)]
            rejected = [result for result in results if isinstance(result, str)]
            self.assertEqual(accepted, [{"added": 2, "duplicates": 0}])
            self.assertEqual(len(rejected), 1)
            self.assertIn("event_id collision: package not ingested", rejected[0])

            with SQLiteEventLedger(path) as reopened:
                persisted = reopened.events()
                expected = [
                    [item["event"] for item in package["events"]]
                    for package in (package_a, package_b)
                ]
                self.assertIn(persisted, expected)
                self.assertEqual(verify_package(reopened.export())["event_count"], 2)

    def test_sqlite_rejects_newer_unknown_schema(self):
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "future.sqlite3")
            connection = sqlite3.connect(path)
            try:
                connection.execute("PRAGMA user_version = 99")
                connection.commit()
            finally:
                connection.close()
            with self.assertRaisesRegex(ICRHError, "newer"):
                SQLiteEventLedger(path)

    def test_sqlite_use_after_close_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "closed.sqlite3")
            ledger = SQLiteEventLedger(path)
            ledger.close()
            ledger.close()
            with self.assertRaisesRegex(ICRHError, "closed"):
                ledger.events()
            with self.assertRaisesRegex(ICRHError, "closed"):
                ledger.export()


    def test_sqlite_concurrent_processes_deduplicate_same_package_ingestion(self):
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "multi-process-package-replay.sqlite3")
            package = seal_package([
                event(event_id="eeeeeeee-eeee-4eee-8eee-eeeeeeeeeeee"),
                event(
                    "note.recorded",
                    {"note": "same package delivered by independent processes"},
                    event_id="ffffffff-ffff-4fff-8fff-ffffffffffff",
                ),
            ])
            # Isolate package-transaction concurrency from first-open setup;
            # first-open concurrency has its own process-level regression.
            with SQLiteEventLedger(path):
                pass

            process_count = 4
            context = multiprocessing.get_context("spawn")
            barrier = context.Barrier(process_count)
            results_queue = context.Queue()
            processes = [
                context.Process(
                    target=_ingest_package_in_process,
                    args=(path, json.dumps(package), barrier, results_queue),
                )
                for _ in range(process_count)
            ]
            try:
                for process in processes:
                    process.start()
                results = [
                    results_queue.get(timeout=30)
                    for _ in range(process_count)
                ]
                for process in processes:
                    process.join(timeout=20)
                    self.assertFalse(
                        process.is_alive(),
                        "SQLite package-ingestion process did not exit",
                    )
                    self.assertEqual(process.exitcode, 0)
            finally:
                for process in processes:
                    if process.is_alive():
                        process.terminate()
                        process.join(timeout=5)
                results_queue.close()
                results_queue.join_thread()

            self.assertCountEqual(
                results,
                [{"added": 2, "duplicates": 0}]
                + [{"added": 0, "duplicates": 2}] * (process_count - 1),
            )
            with SQLiteEventLedger(path) as reopened:
                persisted = reopened.events()
                self.assertEqual(
                    persisted,
                    [item["event"] for item in package["events"]],
                )
                self.assertEqual(
                    verify_package(reopened.export())["event_count"],
                    2,
                )


if __name__ == "__main__":
    unittest.main()
