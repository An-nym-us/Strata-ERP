"""SQLite work state: streamed rows, mappings, upload checkpoints and verification results."""

from __future__ import annotations

import json
import os
import shutil
import sqlite3
import time

STAGING_NAME = "staging.sqlite3"
SCHEMA_VERSION = "1"


def staging_path(work: str) -> str:
    return os.path.join(work, STAGING_NAME)


def _remove_old_staging(work: str) -> None:
    for suffix in ("", "-wal", "-shm", "-journal"):
        path = staging_path(work) + suffix
        if os.path.exists(path):
            os.remove(path)


def reset_staging(work: str) -> sqlite3.Connection:
    """Start a fresh check; old derived state and not_carried files belong to another backup."""
    os.makedirs(work, exist_ok=True)
    _remove_old_staging(work)
    not_carried = os.path.join(work, "not_carried")
    if os.path.isdir(not_carried):
        shutil.rmtree(not_carried)
    connection = sqlite3.connect(staging_path(work), timeout=30)
    connection.row_factory = sqlite3.Row
    connection.execute("PRAGMA foreign_keys=OFF")
    connection.execute("PRAGMA journal_mode=DELETE")
    connection.execute("PRAGMA synchronous=NORMAL")
    _create_schema(connection)
    return connection


def open_staging(work: str) -> sqlite3.Connection:
    path = staging_path(work)
    if not os.path.isfile(path):
        raise FileNotFoundError(f"there is no checked backup in this work folder: {work}")
    connection = sqlite3.connect(path, timeout=30)
    connection.row_factory = sqlite3.Row
    connection.execute("PRAGMA foreign_keys=OFF")
    connection.execute("PRAGMA journal_mode=DELETE")
    connection.execute("PRAGMA synchronous=NORMAL")
    _create_schema(connection)
    return connection


_SCHEMA_SQL = """

        CREATE TABLE IF NOT EXISTS meta (
            key TEXT PRIMARY KEY,
            value TEXT NOT NULL
        );
        CREATE TABLE IF NOT EXISTS dump_tables (
            name TEXT PRIMARY KEY,
            app TEXT,
            app_group TEXT,
            row_count INTEGER NOT NULL DEFAULT 0,
            staged_count INTEGER NOT NULL DEFAULT 0,
            nonempty_rows INTEGER NOT NULL DEFAULT 0,
            status TEXT NOT NULL DEFAULT '',
            reason TEXT NOT NULL DEFAULT '',
            target_model TEXT,
            order_no INTEGER NOT NULL DEFAULT 1000,
            special TEXT NOT NULL DEFAULT ''
        );
        CREATE TABLE IF NOT EXISTS dump_columns (
            table_name TEXT NOT NULL,
            column_name TEXT NOT NULL,
            position INTEGER NOT NULL,
            sql_type TEXT NOT NULL,
            data_type TEXT NOT NULL,
            app TEXT NOT NULL DEFAULT '',
            app_group TEXT NOT NULL DEFAULT '',
            group_name TEXT NOT NULL DEFAULT '',
            reason TEXT NOT NULL DEFAULT '',
            secret INTEGER NOT NULL DEFAULT 0,
            was_unknown INTEGER NOT NULL DEFAULT 0,
            PRIMARY KEY (table_name, column_name)
        );
        CREATE TABLE IF NOT EXISTS staged_rows (
            table_name TEXT NOT NULL,
            row_no INTEGER NOT NULL,
            odoo_id INTEGER,
            data_json TEXT NOT NULL,
            PRIMARY KEY (table_name, row_no)
        );
        CREATE INDEX IF NOT EXISTS idx_staged_odoo_id ON staged_rows(table_name, odoo_id);
        CREATE UNIQUE INDEX IF NOT EXISTS idx_staged_odoo_id_unique ON staged_rows(table_name, odoo_id) WHERE odoo_id IS NOT NULL;
        CREATE TABLE IF NOT EXISTS issues (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            severity TEXT NOT NULL,
            kind TEXT NOT NULL,
            table_name TEXT NOT NULL DEFAULT '',
            odoo_id INTEGER,
            column_name TEXT NOT NULL DEFAULT '',
            message TEXT NOT NULL
        );
        CREATE TABLE IF NOT EXISTS column_stats (
            table_name TEXT NOT NULL,
            column_name TEXT NOT NULL,
            value_count INTEGER NOT NULL DEFAULT 0,
            empty_count INTEGER NOT NULL DEFAULT 0,
            numeric_count INTEGER NOT NULL DEFAULT 0,
            sum_text TEXT NOT NULL DEFAULT '',
            min_text TEXT NOT NULL DEFAULT '',
            max_text TEXT NOT NULL DEFAULT '',
            PRIMARY KEY (table_name, column_name)
        );
        CREATE TABLE IF NOT EXISTS archive_files (
            entry_name TEXT PRIMARY KEY,
            relative_name TEXT NOT NULL,
            base_name TEXT NOT NULL,
            size INTEGER NOT NULL,
            sha1 TEXT NOT NULL,
            sha256 TEXT NOT NULL,
            status TEXT NOT NULL DEFAULT '',
            reason TEXT NOT NULL DEFAULT ''
        );
        CREATE TABLE IF NOT EXISTS attachments (
            id INTEGER PRIMARY KEY,
            name TEXT NOT NULL DEFAULT '',
            res_model TEXT NOT NULL DEFAULT '',
            res_field TEXT NOT NULL DEFAULT '',
            res_id INTEGER,
            store_fname TEXT NOT NULL DEFAULT '',
            checksum TEXT NOT NULL DEFAULT '',
            file_size INTEGER,
            type TEXT NOT NULL DEFAULT '',
            url TEXT NOT NULL DEFAULT '',
            status TEXT NOT NULL DEFAULT '',
            reason TEXT NOT NULL DEFAULT ''
        );
        CREATE TABLE IF NOT EXISTS attachment_targets (
            attachment_id INTEGER NOT NULL,
            seq INTEGER NOT NULL,
            target_table TEXT NOT NULL,
            target_odoo_id INTEGER,
            target_model TEXT NOT NULL,
            target_field TEXT NOT NULL,
            mode TEXT NOT NULL,
            state TEXT NOT NULL DEFAULT 'pending',
            stratum_id INTEGER,
            uploaded_id INTEGER,
            uploaded_size INTEGER,
            uploaded_sha256 TEXT NOT NULL DEFAULT '',
            attachment_name TEXT NOT NULL DEFAULT '',
            attachment_sha256 TEXT NOT NULL DEFAULT '',
            attachment_size INTEGER NOT NULL DEFAULT 0,
            zip_entry TEXT NOT NULL DEFAULT '',
            error TEXT NOT NULL DEFAULT '',
            PRIMARY KEY (attachment_id, seq)
        );
        CREATE TABLE IF NOT EXISTS links (
            source_table TEXT NOT NULL,
            source_id INTEGER NOT NULL,
            column_name TEXT NOT NULL,
            target_table TEXT NOT NULL,
            target_id INTEGER NOT NULL
        );
        CREATE TABLE IF NOT EXISTS broken_links (
            source_table TEXT NOT NULL,
            source_id INTEGER NOT NULL,
            column_name TEXT NOT NULL,
            target_table TEXT NOT NULL,
            target_id INTEGER NOT NULL
        );
        CREATE TABLE IF NOT EXISTS loop_nodes (
            table_name TEXT NOT NULL,
            odoo_id INTEGER NOT NULL,
            PRIMARY KEY (table_name, odoo_id)
        );
        CREATE TABLE IF NOT EXISTS plan_tables (
            table_name TEXT PRIMARY KEY,
            status TEXT NOT NULL,
            target_model TEXT NOT NULL DEFAULT '',
            reason TEXT NOT NULL DEFAULT '',
            order_no INTEGER NOT NULL DEFAULT 1000,
            mode TEXT NOT NULL DEFAULT '',
            special TEXT NOT NULL DEFAULT ''
        );
        CREATE TABLE IF NOT EXISTS plan_fields (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            table_name TEXT NOT NULL,
            source_column TEXT NOT NULL,
            target_field TEXT NOT NULL,
            target_model TEXT NOT NULL,
            kind TEXT NOT NULL,
            target_table TEXT NOT NULL DEFAULT '',
            transform TEXT NOT NULL DEFAULT '',
            max_size INTEGER,
            digits INTEGER,
            choices_json TEXT NOT NULL DEFAULT '',
            required INTEGER NOT NULL DEFAULT 0,
            selected INTEGER NOT NULL DEFAULT 1
        );
        CREATE TABLE IF NOT EXISTS matched_records (
            table_name TEXT NOT NULL,
            odoo_id INTEGER NOT NULL,
            target_model TEXT NOT NULL,
            server_id INTEGER NOT NULL,
            PRIMARY KEY (table_name, odoo_id)
        );
        CREATE TABLE IF NOT EXISTS twins (
            table_name TEXT NOT NULL,
            odoo_id INTEGER NOT NULL,
            owner_table TEXT NOT NULL,
            owner_id INTEGER NOT NULL,
            column_name TEXT NOT NULL,
            PRIMARY KEY (table_name, odoo_id)
        );
        CREATE TABLE IF NOT EXISTS upload_rows (
            table_name TEXT NOT NULL,
            odoo_id INTEGER NOT NULL,
            row_no INTEGER NOT NULL,
            external_id TEXT NOT NULL,
            target_model TEXT NOT NULL,
            fields_json TEXT NOT NULL,
            links_json TEXT NOT NULL,
            order_key INTEGER NOT NULL DEFAULT 0,
            existing_server_id INTEGER,
            state TEXT NOT NULL DEFAULT 'pending',
            server_id INTEGER,
            error TEXT NOT NULL DEFAULT '',
            PRIMARY KEY (table_name, odoo_id)
        );
        CREATE TABLE IF NOT EXISTS upload_batches (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            table_name TEXT NOT NULL,
            row_ids_json TEXT NOT NULL,
            state TEXT NOT NULL DEFAULT 'sending',
            error TEXT NOT NULL DEFAULT ''
        );
        CREATE TABLE IF NOT EXISTS relation_links (
            rel_table TEXT NOT NULL,
            source_table TEXT NOT NULL,
            source_id INTEGER NOT NULL,
            source_column TEXT NOT NULL,
            target_table TEXT NOT NULL,
            target_id INTEGER NOT NULL,
            target_column TEXT NOT NULL,
            target_model TEXT NOT NULL,
            target_field TEXT NOT NULL,
            mode TEXT NOT NULL,
            state TEXT NOT NULL DEFAULT 'pending',
            error TEXT NOT NULL DEFAULT '',
            PRIMARY KEY (rel_table, source_table, source_id, target_table, target_id, target_field)
        );
        CREATE TABLE IF NOT EXISTS left_out_rows (
            table_name TEXT NOT NULL,
            odoo_id INTEGER,
            row_no INTEGER NOT NULL,
            reason TEXT NOT NULL,
            PRIMARY KEY (table_name, row_no)
        );
        CREATE TABLE IF NOT EXISTS left_out_values (
            table_name TEXT NOT NULL,
            odoo_id INTEGER,
            reason TEXT NOT NULL,
            values_json TEXT NOT NULL
        );
        CREATE TABLE IF NOT EXISTS verify_results (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            severity TEXT NOT NULL,
            kind TEXT NOT NULL,
            table_name TEXT NOT NULL DEFAULT '',
            odoo_id INTEGER,
            column_name TEXT NOT NULL DEFAULT '',
            message TEXT NOT NULL
        );
        CREATE TABLE IF NOT EXISTS verify_table_counts (
            table_name TEXT PRIMARY KEY,
            rows_read INTEGER NOT NULL,
            rows_staged INTEGER NOT NULL,
            rows_sent INTEGER NOT NULL,
            rows_server INTEGER NOT NULL,
            rows_left_out INTEGER NOT NULL DEFAULT 0
        );
        """


def _create_schema(connection: sqlite3.Connection) -> None:
    connection.executescript(_SCHEMA_SQL)
    connection.commit()
    meta = connection.execute("SELECT value FROM meta WHERE key='schema_version'").fetchone()
    if meta is None:
        connection.execute("INSERT OR REPLACE INTO meta(key,value) VALUES('schema_version',?)", (SCHEMA_VERSION,))
        connection.commit()


def get_meta(connection: sqlite3.Connection, key: str, default: str = "") -> str:
    row = connection.execute("SELECT value FROM meta WHERE key=?", (key,)).fetchone()
    return str(row[0]) if row is not None else default


def set_meta(connection: sqlite3.Connection, key: str, value: object) -> None:
    connection.execute("INSERT OR REPLACE INTO meta(key,value) VALUES(?,?)", (key, str(value)))


def add_issue(
    connection: sqlite3.Connection,
    severity: str,
    kind: str,
    message: str,
    table_name: str = "",
    odoo_id: int | None = None,
    column_name: str = "",
) -> None:
    """Record a finding; messages never contain a value read from a secret column."""
    connection.execute(
        "INSERT INTO issues(severity,kind,table_name,odoo_id,column_name,message) VALUES(?,?,?,?,?,?)",
        (severity, kind, table_name, odoo_id, column_name, message),
    )


def count_issues(connection: sqlite3.Connection) -> tuple[int, int]:
    errors = connection.execute("SELECT COUNT(*) FROM issues WHERE severity='error'").fetchone()[0]
    warnings = connection.execute(
        "SELECT COUNT(*) FROM issues WHERE severity='warning'"
    ).fetchone()[0]
    return int(errors), int(warnings)


def committed_at() -> str:
    return time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())


def dumps(value: object) -> str:
    return json.dumps(value, ensure_ascii=False, separators=(",", ":"))
