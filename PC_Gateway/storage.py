from __future__ import annotations

import json
import sqlite3
import threading

from pathlib import Path
from typing import Any


class TelemetryStore:
    """SQLite store for telemetry history and command audit history."""

    def __init__(
        self,
        database_path: str,
    ) -> None:

        self.path = Path(database_path)

        self._connection: sqlite3.Connection | None = None

        self._lock = threading.RLock()

    # ==========================================
    # OPEN DATABASE
    # ==========================================

    def open(self) -> None:

        self.path.parent.mkdir(
            parents=True,
            exist_ok=True,
        )

        with self._lock:

            self._connection = sqlite3.connect(
                self.path,
                check_same_thread=False,
                timeout=10.0,
            )

            self._connection.row_factory = sqlite3.Row

            self._connection.execute(
                "PRAGMA journal_mode=WAL"
            )

            self._connection.execute(
                "PRAGMA busy_timeout=5000"
            )

            self._connection.executescript(
                """
                CREATE TABLE IF NOT EXISTS telemetry (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    received_at TEXT NOT NULL,
                    sequence INTEGER,
                    sensor_valid INTEGER NOT NULL,
                    sensor_connected INTEGER NOT NULL,
                    distance_cm REAL,
                    water_level_cm REAL,
                    tank_height_cm REAL,
                    water_level_percent REAL,
                    alarm TEXT NOT NULL,
                    source_age_seconds REAL,
                    raw_json TEXT NOT NULL
                );

                CREATE INDEX IF NOT EXISTS idx_telemetry_received_at
                    ON telemetry(received_at);

                CREATE TABLE IF NOT EXISTS commands (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    created_at TEXT NOT NULL,
                    sequence INTEGER,
                    command TEXT NOT NULL,
                    requested_value REAL,
                    status TEXT NOT NULL,
                    result_json TEXT NOT NULL
                );
                """
            )

            self._connection.commit()

    def _db(self) -> sqlite3.Connection:

        if self._connection is None:

            raise RuntimeError(
                "TelemetryStore has not been opened"
            )

        return self._connection

    # ==========================================
    # INSERT TELEMETRY
    # ==========================================

    def insert_telemetry(
        self,
        data: dict[str, Any],
    ) -> None:

        serialized = json.dumps(
            data,
            ensure_ascii=False,
            allow_nan=False,
        )

        with self._lock:

            self._db().execute(
                """
                INSERT INTO telemetry (
                    received_at,
                    sequence,
                    sensor_valid,
                    sensor_connected,
                    distance_cm,
                    water_level_cm,
                    tank_height_cm,
                    water_level_percent,
                    alarm,
                    source_age_seconds,
                    raw_json
                )
                VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                """,
                (
                    data["received_at"],
                    data.get("sequence"),
                    int(bool(data.get("valid"))),
                    int(bool(data.get("connected"))),
                    data.get("distance_cm"),
                    data.get("water_level_cm"),
                    data.get("tank_height_cm"),
                    data.get("water_level_percent"),
                    str(data.get("alarm", "UNKNOWN")),
                    data.get("source_age_seconds"),
                    serialized,
                ),
            )

            self._db().commit()

    # ==========================================
    # INSERT COMMAND
    # ==========================================

    def insert_command(
        self,
        data: dict[str, Any],
    ) -> None:

        serialized = json.dumps(
            data,
            ensure_ascii=False,
            allow_nan=False,
        )

        with self._lock:

            self._db().execute(
                """
                INSERT INTO commands (
                    created_at,
                    sequence,
                    command,
                    requested_value,
                    status,
                    result_json
                )
                VALUES (?, ?, ?, ?, ?, ?)
                """,
                (
                    data.get("created_at"),
                    data.get("sequence"),
                    str(data.get("command", "setTankHeight")),
                    data.get("requested_value"),
                    str(data.get("status", "UNKNOWN")),
                    serialized,
                ),
            )

            self._db().commit()

    # ==========================================
    # QUERY HISTORY
    # ==========================================

    def get_history(
        self,
        limit: int = 100,
    ) -> list[dict[str, Any]]:

        with self._lock:

            rows = self._db().execute(
                """
                SELECT *
                FROM telemetry
                ORDER BY id DESC
                LIMIT ?
                """,
                (limit,),
            ).fetchall()

            return [
                dict(row)
                for row in rows
            ]

    def get_commands(
        self,
        limit: int = 100,
    ) -> list[dict[str, Any]]:

        with self._lock:

            rows = self._db().execute(
                """
                SELECT *
                FROM commands
                ORDER BY id DESC
                LIMIT ?
                """,
                (limit,),
            ).fetchall()

            return [
                dict(row)
                for row in rows
            ]

    # ==========================================
    # CLOSE DATABASE
    # ==========================================

    def close(self) -> None:

        with self._lock:

            if self._connection is not None:

                self._connection.close()

                self._connection = None