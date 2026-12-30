"""Write the one-JSON-line-per-row safety net for tables, fields and rows not carried."""

from __future__ import annotations

import hashlib
import json
import os
import re
import shutil
import sqlite3

from .mapping import is_secret_table
from .staging import dumps

_SAFE = re.compile(r"[^A-Za-z0-9_.-]+")


def file_name_for_table(table: str) -> str:
    """A file name inside not_carried that never carries a path separator or escapes the folder."""
    safe = _SAFE.sub("_", table).strip(".")
    if not safe:
        safe = "table"
    if safe != table or table.startswith("."):
        digest = hashlib.sha1(table.encode("utf-8")).hexdigest()[:8]
        safe = f"{safe}_{digest}"
    return safe + ".jsonl"


def _write_rows(
    target: str,
    connection: sqlite3.Connection,
    table: str,
    where: str,
    params: tuple,
    columns: list[str] | None,
    reason: str,
) -> bool:
    wrote = False
    temp = target + ".tmp"
    with open(temp, "w", encoding="utf-8", newline="\n") as handle:
        cursor = connection.execute(
            f"SELECT row_no, odoo_id, data_json FROM staged_rows WHERE table_name=? {where} ORDER BY row_no",
            (table, *params),
        )
        for row_no, odoo_id, data_json in cursor:
            values = json.loads(data_json)
            if columns is not None:
                values = {key: values.get(key) for key in columns if key in values and values.get(key) not in (None, "")}
                if not values:
                    continue
            record = {
                "table": table,
                "odoo_id": odoo_id,
                "row": row_no,
                "reason": reason,
                "values": values,
            }
            handle.write(dumps(record) + "\n")
            wrote = True
    if wrote:
        os.replace(temp, target)
    else:
        os.remove(temp)
    return wrote


def _write_special_values(target: str, connection: sqlite3.Connection, table: str, reason_for: str) -> bool:
    rows = connection.execute(
        "SELECT odoo_id, reason, values_json FROM left_out_values WHERE table_name=? ORDER BY odoo_id",
        (table,),
    ).fetchall()
    if not rows:
        return False
    with open(target, "a", encoding="utf-8", newline="\n") as handle:
        for odoo_id, reason, values_json in rows:
            handle.write(
                dumps(
                    {
                        "table": table,
                        "odoo_id": odoo_id,
                        "reason": reason or reason_for,
                        "values": json.loads(values_json),
                    }
                )
                + "\n"
            )
    return True


def rewrite_not_carried(connection: sqlite3.Connection, work: str) -> list[str]:
    """Rebuild not_carried from current plan and check findings; return relative file names."""
    folder = os.path.join(work, "not_carried")
    if os.path.isdir(folder):
        shutil.rmtree(folder)
    os.makedirs(folder, exist_ok=True)
    written: list[str] = []
    tables = connection.execute(
        """
        SELECT t.name, t.status, t.reason, p.status, p.reason
        FROM dump_tables t LEFT JOIN plan_tables p ON p.table_name=t.name
        ORDER BY t.name
        """
    ).fetchall()
    for table, dump_status, dump_reason, plan_status, plan_reason in tables:
        if is_secret_table(table):
            continue
        effective = plan_status or dump_status
        reason = plan_reason or dump_reason
        filename = file_name_for_table(table)
        target = os.path.join(folder, filename)
        made = False
        if effective in ("left_out", "unknown") and dump_status != "computed":
            made = _write_rows(target, connection, table, "", (), None, reason)
        elif effective in ("carried", "matched_only") or (effective == "computed" and not table.startswith("ir_")):
            unknown_columns = [
                row[0]
                for row in connection.execute(
                    "SELECT column_name FROM dump_columns WHERE table_name=? "
                    "AND column_name NOT IN ('create_uid','create_date','write_uid','write_date') "
                    "AND group_name IN ('unknown','left_out') AND secret=0 ORDER BY position",
                    (table,),
                )
            ]
            if unknown_columns:
                made = _write_rows(
                    target, connection, table, "", (), unknown_columns, reason or "custom field left out"
                )
            rejected = connection.execute(
                "SELECT odoo_id, row_no, reason FROM left_out_rows WHERE table_name=? ORDER BY row_no",
                (table,),
            ).fetchall()
            if rejected:
                mode = "a" if made else "w"
                with open(target, mode, encoding="utf-8", newline="\n") as handle:
                    for odoo_id, row_no, why in rejected:
                        row = connection.execute(
                            "SELECT data_json FROM staged_rows WHERE table_name=? AND row_no=?",
                            (table, row_no),
                        ).fetchone()
                        values = json.loads(row[0]) if row else {}
                        handle.write(
                            dumps(
                                {
                                    "table": table,
                                    "odoo_id": odoo_id,
                                    "row": row_no,
                                    "reason": why,
                                    "values": values,
                                }
                            )
                            + "\n"
                        )
                made = True
            made = _write_special_values(target, connection, table, reason) or made
        if made:
            written.append(filename)
        elif os.path.exists(target):
            os.remove(target)
    return written
