"""First-open concurrency regressions for the durable ICRH reference ledger.

These tests start with no database file and let independent connections race
through schema initialization, first as threads and then as OS processes.
"""
import multiprocessing
import tempfile
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from threading import Barrier

from icrh import SQLiteEventLedger, new_event, verify_package


def _make_event(index, prefix=""):
    return new_event(
        "note.recorded",
        f"{prefix}bootstrap-worker-{index}",
        "agent",
        "external-assertion",
        {"note": f"{prefix}first-open append {index}"},
        event_id=f"00000000-0000-4000-8000-{index + 1:012x}",
        occurred_at="2026-12-27T18:00:00+00:00",
    )


def _process_first_open_append(path, index, start_event, result_queue):
    try:
        if not start_event.wait(timeout=15):
            raise TimeoutError("concurrent-open release signal was not received")
        item = _make_event(index + 100, prefix="process-")
        with SQLiteEventLedger(path) as ledger:
            outcome = ledger.append(item)
        result_queue.put(("ok", item["event_id"], outcome))
    except BaseException as exc:
        result_queue.put(("error", type(exc).__name__, str(exc)))
        raise


class SQLiteBootstrapConcurrencyTests(unittest.TestCase):
    def test_concurrent_first_open_initializes_once_and_preserves_all_appends(self):
        worker_count = 8
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "first-open.sqlite3")
            barrier = Barrier(worker_count)

            def open_and_append(index):
                barrier.wait(timeout=5)
                item = _make_event(index)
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
                report = verify_package(reopened.export())
                self.assertEqual(report["integrity"], "passed")
                self.assertEqual(report["event_count"], worker_count)

    def test_concurrent_process_first_open_preserves_all_appends(self):
        worker_count = 4
        context = multiprocessing.get_context("spawn")
        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "process-first-open.sqlite3")
            start_event = context.Event()
            result_queue = context.Queue()
            processes = [
                context.Process(
                    target=_process_first_open_append,
                    args=(path, index, start_event, result_queue),
                )
                for index in range(worker_count)
            ]

            try:
                for process in processes:
                    process.start()
                start_event.set()
                results = [
                    result_queue.get(timeout=40)
                    for _ in range(worker_count)
                ]
                for process in processes:
                    process.join(timeout=20)
                self.assertTrue(
                    all(not process.is_alive() for process in processes),
                    "a first-open worker process did not terminate",
                )
                self.assertTrue(
                    all(process.exitcode == 0 for process in processes),
                    f"worker exit codes: {[p.exitcode for p in processes]}",
                )
            finally:
                for process in processes:
                    if process.is_alive():
                        process.terminate()
                        process.join(timeout=5)
                result_queue.close()
                result_queue.join_thread()

            self.assertEqual(len(results), worker_count)
            self.assertTrue(
                all(result[0] == "ok" and result[2] == "appended" for result in results),
                f"process results: {results}",
            )

            with SQLiteEventLedger(path) as reopened:
                events = reopened.events()
                self.assertEqual(len(events), worker_count)
                self.assertEqual(
                    {item["event_id"] for item in events},
                    {result[1] for result in results},
                )
                report = verify_package(reopened.export())
                self.assertEqual(report["integrity"], "passed")
                self.assertEqual(report["event_count"], worker_count)


if __name__ == "__main__":
    unittest.main()
