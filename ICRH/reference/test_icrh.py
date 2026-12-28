import copy
import unittest
from icrh import EventLedger, ICRHError, new_event, seal_package, verify_package


def event(event_type="claim.recorded", payload=None, event_id=None):
    return new_event(
        event_type, "founder-1", "human", "founder-provided",
        payload or {"claim": "Example claim", "status": "asserted"},
        event_id=event_id,
        occurred_at="2026-12-26T12:00:00+00:00",
    )


class ICRHTests(unittest.TestCase):
    def test_package_integrity_and_scope(self):
        report = verify_package(seal_package([event()]))
        self.assertEqual(report["integrity"], "passed")
        self.assertEqual(report["semantic_truth"], "not_established_by_integrity_check")

    def test_tampering_is_detected(self):
        package = seal_package([event()])
        package["events"][0]["event"]["payload"]["claim"] = "tampered"
        with self.assertRaises(ICRHError):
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

    def test_export_round_trip(self):
        ledger = EventLedger()
        ledger.append(event())
        package = ledger.export()
        second = EventLedger()
        second.ingest(package)
        self.assertEqual(second.events(), ledger.events())


if __name__ == "__main__":
    unittest.main()
