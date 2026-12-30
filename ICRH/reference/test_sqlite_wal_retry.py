"""Regression tests for the bounded SQLite WAL initialization retry."""

import sqlite3
import unittest
from types import SimpleNamespace
from unittest.mock import patch

from icrh import _enable_wal_with_bounded_lock_retry


class FakeCursor:
    def __init__(self, row):
        self.row = row

    def fetchone(self):
        return self.row


class FakeConnection:
    def __init__(self, outcomes):
        self.outcomes = iter(outcomes)
        self.statements = []

    def execute(self, statement):
        self.statements.append(statement)
        outcome = next(self.outcomes)
        if isinstance(outcome, BaseException):
            raise outcome
        return FakeCursor(outcome)


def sqlite_error(message, code=None):
    error = sqlite3.OperationalError(message)
    if code is not None:
        error.sqlite_errorcode = code
    return error


class WalInitializationRetryTests(unittest.TestCase):
    def test_retries_busy_and_locked_codes_then_succeeds(self):
        connection = FakeConnection([
            sqlite_error("temporary contention", sqlite3.SQLITE_BUSY),
            sqlite_error("temporary table lock", sqlite3.SQLITE_LOCKED),
            ("wal",),
        ])

        with patch("icrh.time.monotonic", return_value=0.0), patch(
            "icrh.time.sleep"
        ) as sleep:
            _enable_wal_with_bounded_lock_retry(connection)

        self.assertEqual(
            connection.statements,
            ["PRAGMA journal_mode = WAL"] * 3,
        )
        self.assertEqual(
            [call.args[0] for call in sleep.call_args_list],
            [0.01, 0.02],
        )

    def test_retries_extended_busy_and_locked_result_codes(self):
        extended_busy = getattr(
            sqlite3, "SQLITE_BUSY_SNAPSHOT", sqlite3.SQLITE_BUSY | (2 << 8)
        )
        extended_locked = getattr(
            sqlite3, "SQLITE_LOCKED_SHAREDCACHE", sqlite3.SQLITE_LOCKED | (1 << 8)
        )
        connection = FakeConnection([
            sqlite_error("snapshot contention", extended_busy),
            sqlite_error("shared-cache contention", extended_locked),
            ("wal",),
        ])

        with patch("icrh.time.monotonic", return_value=0.0), patch(
            "icrh.time.sleep"
        ) as sleep:
            _enable_wal_with_bounded_lock_retry(connection)

        self.assertEqual(
            connection.statements,
            ["PRAGMA journal_mode = WAL"] * 3,
        )
        self.assertEqual(
            [call.args[0] for call in sleep.call_args_list],
            [0.01, 0.02],
        )

    def test_rejects_journal_mode_when_wal_is_unavailable(self):
        connection = FakeConnection([("memory",)])

        with self.assertRaisesRegex(sqlite3.DatabaseError, "WAL"):
            _enable_wal_with_bounded_lock_retry(connection)

        self.assertEqual(
            connection.statements,
            ["PRAGMA journal_mode = WAL"],
        )

    def test_non_lock_operational_error_fails_without_retry(self):
        failure = sqlite_error("disk I/O error", sqlite3.SQLITE_IOERR)
        connection = FakeConnection([failure])

        with patch("icrh.time.monotonic", return_value=0.0), patch(
            "icrh.time.sleep"
        ) as sleep:
            with self.assertRaises(sqlite3.OperationalError) as raised:
                _enable_wal_with_bounded_lock_retry(connection)

        self.assertIs(raised.exception, failure)
        self.assertEqual(len(connection.statements), 1)
        sleep.assert_not_called()

    def test_non_busy_sqlite_code_overrides_locked_message(self):
        failure = sqlite_error(
            "database is locked by an I/O failure",
            sqlite3.SQLITE_IOERR,
        )
        connection = FakeConnection([failure])

        with patch("icrh.time.monotonic", return_value=0.0), patch(
            "icrh.time.sleep"
        ) as sleep:
            with self.assertRaises(sqlite3.OperationalError) as raised:
                _enable_wal_with_bounded_lock_retry(connection)

        self.assertIs(raised.exception, failure)
        self.assertEqual(len(connection.statements), 1)
        sleep.assert_not_called()

    def test_locked_error_stops_at_deadline_and_preserves_failure(self):
        failure = sqlite_error("database is locked")
        connection = FakeConnection([failure, failure])

        with patch(
            "icrh.time.monotonic",
            side_effect=[0.0, 0.0, 5.0],
        ), patch("icrh.time.sleep") as sleep:
            with self.assertRaises(sqlite3.OperationalError) as raised:
                _enable_wal_with_bounded_lock_retry(connection)

        self.assertIs(raised.exception, failure)
        # Backoff consumed the deadline; no second SQLite attempt is allowed.
        self.assertEqual(len(connection.statements), 1)
        sleep.assert_called_once_with(0.01)


    def test_rejects_empty_or_malformed_journal_mode_response(self):
        for response in (None, (), (None,), (42,)):
            with self.subTest(response=response):
                connection = FakeConnection([response])
                with self.assertRaisesRegex(sqlite3.DatabaseError, "WAL"):
                    _enable_wal_with_bounded_lock_retry(connection)
                self.assertEqual(
                    connection.statements,
                    ["PRAGMA journal_mode = WAL"],
                )

    def test_accepts_case_insensitive_wal_confirmation(self):
        connection = FakeConnection([("WAL",)])

        _enable_wal_with_bounded_lock_retry(connection)

        self.assertEqual(
            connection.statements,
            ["PRAGMA journal_mode = WAL"],
        )



    def test_legacy_sqlite_module_without_result_code_constants_uses_message_fallback(self):
        connection = FakeConnection([
            sqlite_error("database is locked"),
            sqlite_error("database table is locked: events"),
            sqlite_error("database schema is locked: main"),
            ("wal",),
        ])
        legacy_sqlite = SimpleNamespace(OperationalError=sqlite3.OperationalError)

        with patch("icrh.sqlite3", legacy_sqlite), patch(
            "icrh.time.monotonic", return_value=0.0
        ), patch("icrh.time.sleep") as sleep:
            _enable_wal_with_bounded_lock_retry(connection)

        self.assertEqual(
            connection.statements,
            ["PRAGMA journal_mode = WAL"] * 4,
        )
        self.assertEqual(
            [call.args[0] for call in sleep.call_args_list],
            [0.01, 0.02, 0.04],
        )


    def test_legacy_sqlite_module_without_result_code_constants_does_not_retry_other_errors(self):
        failure = sqlite_error("disk I/O error")
        connection = FakeConnection([failure])
        legacy_sqlite = SimpleNamespace(OperationalError=sqlite3.OperationalError)

        with patch("icrh.sqlite3", legacy_sqlite), patch(
            "icrh.time.monotonic", return_value=0.0
        ), patch("icrh.time.sleep") as sleep:
            with self.assertRaises(sqlite3.OperationalError) as raised:
                _enable_wal_with_bounded_lock_retry(connection)

        self.assertIs(raised.exception, failure)
        self.assertEqual(len(connection.statements), 1)
        sleep.assert_not_called()


    def test_legacy_sqlite_module_does_not_retry_misleading_locked_substring(self):
        failure = sqlite_error("database is not locked")
        connection = FakeConnection([failure])
        legacy_sqlite = SimpleNamespace(OperationalError=sqlite3.OperationalError)

        with patch("icrh.sqlite3", legacy_sqlite), patch(
            "icrh.time.monotonic", return_value=0.0
        ), patch("icrh.time.sleep") as sleep:
            with self.assertRaises(sqlite3.OperationalError) as raised:
                _enable_wal_with_bounded_lock_retry(connection)

        self.assertIs(raised.exception, failure)
        self.assertEqual(len(connection.statements), 1)
        sleep.assert_not_called()


if __name__ == "__main__":
    unittest.main()
