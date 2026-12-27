"""First-open concurrency regression for the durable ICRH reference ledger.

Unlike the existing independent-connection tests, this starts with no database
file and lets multiple connections race through schema initialization together.
"""
import tempfile
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from threading import Barrier

from icrh import SQLiteEventLedger, new_event, verify_package


class SQLiteBootstrapConcurrencyTests(unittest.TestCase):
    def test_concurrent_first_open_initializes_once_and_preserves_all_appends(self):
        worker_count = 8
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "first-open.sqlite3")
            barrier = Barrier(worker_count)

            def open_and_append(index):
                barrier.wait(timeout=5)
                item = new_event(
                    "note.recorded",
                    f"bootstrap-worker-{index}",
                    "agent",
                    "external-assertion",
                    {"note": f"first-open append {index}"},
                    event_id=f"00000000-0000-4000-8000-{index + 1:012x}",
                    occurred_at="2026-12-27T18:00:00+00:00",
                )
                with SQLiteEventLedger(path) as ledger:
                    return item["event_id"], ledger.append(item)

            with ThreadPoolExecutor(max_workers=worker_count) as executor:
                futures = [
                    executor.submit(open_and_append, index)
                    for index in range(worker_count)
                ]
                results = [future.result(timeout=20) for future in futures]

            self.assertEqual(len(results), worker_count)
            self.assertEqual(
                [result for _, result in results],
                ["appended"] * worker_count,
            )

            with SQLiteEventLedger(path) as reopened:
                events = reopened.events()
                self.assertEqual(len(events), worker_count)
                self.assertEqual(
                    {item["event_id"] for item in events},
                    {event_id for event_id, _ in results},
                )
                exported = reopened.export()
                report = verify_package(exported)
                self.assertEqual(report["integrity"], "passed")
                self.assertEqual(report["event_count"], worker_count)


if __name__ == "__main__":
    unittest.main()
