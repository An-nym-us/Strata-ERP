"""Read every uploaded record and file back and compare it with the checked backup."""

from __future__ import annotations

import hashlib
import json
import os
import sqlite3
from decimal import Decimal

from .backup import PIECE_BYTES, sha256_file
from .errors import OperationError
from .mapping import TABLES, TARGET_MODEL_FIELDS
from .plan import _field_spec, api_key_for_command
from .rules import FieldSpec
from .server import ServerError, StrataClient
from .staging import get_meta, open_staging, set_meta
from .values import parse_decimal


def _add_result(
    connection: sqlite3.Connection,
    severity: str,
    kind: str,
    message: str,
    table: str = "",
    odoo_id: int | None = None,
    column: str = "",
) -> None:
    connection.execute(
        "INSERT INTO verify_results(severity,kind,table_name,odoo_id,column_name,message) VALUES(?,?,?,?,?,?)",
        (severity, kind, table, odoo_id, column, message),
    )


def _id_of(value: object) -> int | None:
    if isinstance(value, dict):
        identifier = value.get("id")
        return identifier if isinstance(identifier, int) else None
    if isinstance(value, int):
        return value
    return None


def _ids_of(value: object) -> list[int]:
    if value is None:
        return []
    if not isinstance(value, list):
        value = [value]
    out: list[int] = []
    for item in value:
        identifier = _id_of(item)
        if identifier is not None:
            out.append(identifier)
    return out


def _resolve_expected_link(connection: sqlite3.Connection, link: dict) -> int | None:
    target_table = str(link.get("table") or "")
    target_id = link.get("odoo_id")
    if not isinstance(target_id, int):
        return None
    plan = connection.execute(
        "SELECT status FROM plan_tables WHERE table_name=?", (target_table,)
    ).fetchone()
    if plan and plan[0] == "matched_only":
        row = connection.execute(
            "SELECT server_id FROM matched_records WHERE table_name=? AND odoo_id=?", (target_table, target_id)
        ).fetchone()
        return int(row[0]) if row else None
    row = connection.execute(
        "SELECT state,server_id FROM upload_rows WHERE table_name=? AND odoo_id=?", (target_table, target_id)
    ).fetchone()
    return int(row[1]) if row and row[0] == "sent" and isinstance(row[1], int) else None


def _empty(value: object) -> bool:
    return value is None or value == "" or (isinstance(value, list) and not value)


def _compare_direct(expected: str, actual: object, spec: FieldSpec, field: str) -> str | None:
    if spec.type in ("char", "text", "html", "selection", "date", "datetime"):
        left = expected
        right = "" if actual is None else str(actual)
        if spec.type == "datetime":
            right = right.replace("T", " ")
        return None if left == right else f"field '{field}' reads back differently"
    if spec.type == "boolean":
        left = expected.lower() == "true"
        right = bool(actual) if actual is not None else False
        return None if left == right else f"field '{field}' reads back differently"
    if spec.type == "integer":
        if expected == "":
            return None if actual in (None, 0, False, "") else f"field '{field}' reads back differently"
        try:
            left_int = int(expected)
            right_int = int(actual)
        except (TypeError, ValueError):
            return f"field '{field}' reads back as a non-integer"
        return None if left_int == right_int else f"field '{field}' reads back differently"
    if spec.type in ("float", "monetary"):
        if expected == "":
            return None if actual in (None, "") else f"field '{field}' reads back differently"
        left_decimal = parse_decimal(expected)
        right_decimal = parse_decimal(str(actual)) if actual is not None else None
        if left_decimal is None or right_decimal is None or left_decimal != right_decimal:
            return f"field '{field}' reads back differently"
        return None
    if spec.type == "json":
        try:
            left_doc = json.loads(expected) if expected != "" else None
        except ValueError:
            left_doc = expected
        if isinstance(actual, str):
            try:
                actual = json.loads(actual)
            except ValueError:
                pass
        return None if left_doc == actual else f"field '{field}' reads back as different JSON"
    return None if str(expected) == str(actual) else f"field '{field}' reads back differently"


def _table_fields(connection: sqlite3.Connection, table: str, target_model: str) -> list[str]:
    fields: set[str] = {"id"}
    for row in connection.execute(
        "SELECT DISTINCT j.key FROM upload_rows u, json_each(u.fields_json) j WHERE u.table_name=?",
        (table,),
    ):
        fields.add(str(row[0]))
    for row in connection.execute(
        "SELECT DISTINCT json_extract(j.value,'$.field') FROM upload_rows u, json_each(u.links_json) j "
        "WHERE u.table_name=?",
        (table,),
    ):
        if row[0] is not None:
            fields.add(str(row[0]))
    for row in connection.execute(
        "SELECT DISTINCT target_field FROM attachment_targets WHERE target_table=? AND state IN ('uploaded','verified')",
        (table,),
    ):
        fields.add(str(row[0]))
    for row in connection.execute(
        "SELECT DISTINCT target_field FROM relation_links WHERE source_table=? AND state IN ('sent','failed')",
        (table,),
    ):
        fields.add(str(row[0]))
    return sorted(fields)


def _peoples_own(table: str, row: dict) -> bool:
    """Whether a record belongs to nothing (a task without a project): then only the people named on it may see it."""
    rule = TABLES.get(table)
    owners = {item.target for item in rule.fields if item.belongs} if rule else set()
    return bool(owners) and not owners & {link["field"] for link in json.loads(row["links_json"])}


class _Verifier:
    def __init__(self, connection: sqlite3.Connection, client: StrataClient) -> None:
        self.connection = connection
        self.client = client
        self._details: dict[str, dict] = {}
        self.errors = 0
        self.trimmed = 0
        self.anew: dict[str, int] = {}  # by table and field: what the server works out from a record's links
        self.filled: dict[str, int] = {}  # by table and field: what was empty in Odoo and is not here

    def spec(self, model: str, field: str) -> FieldSpec:
        detail = self._details.get(model)
        if detail is None:
            try:
                detail = self.client.model(model)
            except ServerError:
                detail = {}
            self._details[model] = detail
        for item in detail.get("fields") or []:
            if isinstance(item, dict) and item.get("name") == field:
                return _field_spec(item)
        return TARGET_MODEL_FIELDS.get(model, {}).get(field, FieldSpec("char"))

    def _read_back(self, model: str, ids: list[int], fields: list[str]) -> list[dict]:
        """The records there are; one that is gone or closed to this key has the server refuse the others with it."""
        try:
            return self.client.read(model, ids, fields)
        except ServerError as error:
            if error.status != 403:
                raise
        half = len(ids) // 2
        return self._read_back(model, ids[:half], fields) + self._read_back(model, ids[half:], fields) if half else []

    def read_table(self, table: str, target_model: str) -> None:
        connection = self.connection
        if connection.execute("SELECT 1 FROM upload_rows WHERE table_name=? LIMIT 1", (table,)).fetchone() is None:
            return
        for row in connection.execute(
            "SELECT odoo_id,state,error FROM upload_rows WHERE table_name=? "
            "AND (state!='sent' OR server_id IS NULL) ORDER BY odoo_id",
            (table,),
        ):
            self.errors += 1
            _add_result(connection, "error", "row_not_sent",
                        f"{table}#{row['odoo_id']} was not uploaded: {row['error'] or row['state']}",
                        table, row["odoo_id"], target_model)
        fields = _table_fields(connection, table, target_model)
        follows = {item.target for item in TABLES[table].fields if item.follows} if table in TABLES else set()
        sums: dict[str, dict] = {}
        server_count = closed = 0
        cursor = connection.execute(
            "SELECT * FROM upload_rows WHERE table_name=? AND state='sent' AND server_id IS NOT NULL "
            "ORDER BY odoo_id",
            (table,),
        )
        while True:
            batch = cursor.fetchmany(100)
            if not batch:
                break
            ids = [int(row["server_id"]) for row in batch]
            records: dict[int, dict] = {}
            try:
                answer = self._read_back(target_model, ids, fields)
            except ServerError as error:
                self.errors += 1
                _add_result(connection, "error", "read_failed",
                            f"could not read back {target_model}: {error.message}", table)
                continue
            for record in answer:
                identifier = record.get("id")
                if isinstance(identifier, int):
                    records[identifier] = record
            for raw_row in batch:
                row = dict(raw_row)
                server_id = int(row["server_id"])
                record = records.get(server_id)
                if record is None and _peoples_own(table, row):
                    closed += 1
                    continue
                if record is None:
                    self.errors += 1
                    _add_result(connection, "error", "missing_record",
                                f"{table}#{row['odoo_id']} is missing on the server as {target_model}#{server_id}",
                                table, row["odoo_id"])
                    continue
                server_count += 1
                expected_fields = json.loads(row["fields_json"])
                for field, expected in expected_fields.items():
                    spec = self.spec(target_model, field)
                    problem = _compare_direct(expected, record.get(field), spec, field)
                    if problem is not None and spec.type in ("char", "text", "html") and expected.strip() == record.get(field):
                        self.trimmed += 1  # the server's import takes the blanks around a text away
                        continue
                    if problem is not None and (expected == "" or field in follows):
                        # Nothing is written for an empty cell of a new record: its default counts.
                        counts, place = self.filled if expected == "" else self.anew, f"{table}.{field}"
                        counts[place] = counts.get(place, 0) + 1
                        continue
                    if problem is not None:
                        self.errors += 1
                        _add_result(connection, "error", "value_differs",
                                    f"{table}#{row['odoo_id']} {problem}", table, row["odoo_id"], field)
                self._check_links(table, row, record)
                self._check_relations(table, row, record)
                self._check_files(table, row, record)
                self._collect_sums(table, target_model, server_id, record, sums, expected_fields)
        if closed:
            _add_result(connection, "warning", "closed_to_key",
                        f"{closed} record(s) of '{table}' could not be compared: only the people named on them may see them.", table)
        dump_row = connection.execute(
            "SELECT row_count,staged_count FROM dump_tables WHERE name=?", (table,)
        ).fetchone()
        sent_count = int(connection.execute(
            "SELECT COUNT(*) FROM upload_rows WHERE table_name=? AND state='sent'", (table,)
        ).fetchone()[0])
        left_count = int(connection.execute(
            "SELECT COUNT(*) FROM left_out_rows WHERE table_name=?", (table,)
        ).fetchone()[0])
        connection.execute(
            "INSERT OR REPLACE INTO verify_table_counts(table_name,rows_read,rows_staged,rows_sent,rows_server,rows_left_out) "
            "VALUES(?,?,?,?,?,?)",
            (
                table,
                int(dump_row[0]) if dump_row else 0,
                int(dump_row[1]) if dump_row else 0,
                sent_count,
                server_count,
                left_count,
            ),
        )
        connection.commit()
        self._compare_sums(table, sums, closed)

    def _check_links(self, table: str, row: dict, record: dict) -> None:
        connection = self.connection
        expected: dict[str, list[int]] = {}
        for link in json.loads(row["links_json"]):
            field = str(link["field"])
            target_id = _resolve_expected_link(connection, link)
            if target_id is None:
                self.errors += 1
                _add_result(connection, "error", "link_unresolved",
                            f"{table}#{row['odoo_id']} link '{field}' has no uploaded target", table,
                            row["odoo_id"], field)
                continue
            expected.setdefault(field, []).append(target_id)
            value = record.get(field)
            if link.get("multiple"):
                actual_ids = _ids_of(value)
                if target_id not in actual_ids:
                    self.errors += 1
                    _add_result(connection, "error", "link_differs",
                                f"{table}#{row['odoo_id']} field '{field}' does not hold target record {target_id}",
                                table, row["odoo_id"], field)
            else:
                actual_id = _id_of(value)
                if actual_id != target_id:
                    self.errors += 1
                    _add_result(connection, "error", "link_differs",
                                f"{table}#{row['odoo_id']} field '{field}' holds {actual_id}, expected {target_id}",
                                table, row["odoo_id"], field)

    def _check_relations(self, table: str, row: dict, record: dict) -> None:
        connection = self.connection
        for relation in connection.execute(
            "SELECT * FROM relation_links WHERE source_table=? AND source_id=? AND state IN ('sent','failed')",
            (table, row["odoo_id"]),
        ).fetchall():
            if relation["state"] == "failed":
                self.errors += 1
                _add_result(connection, "error", "relation_failed",
                            f"{table}#{row['odoo_id']} field '{relation['target_field']}' relation was not applied: "
                            f"{relation['error']}", table, row["odoo_id"], relation["target_field"])
                continue
            target_table = str(relation["target_table"])
            field = str(relation["target_field"])
            if relation["mode"] == "none":
                if _ids_of(record.get(field)):
                    self.errors += 1
                    _add_result(connection, "error", "relation_differs",
                                f"{table}#{row['odoo_id']} field '{field}' is empty in Odoo and is not here", table, row["odoo_id"], field)
                continue
            target_id = _resolve_expected_link(connection, {"table": target_table, "odoo_id": relation["target_id"]})
            if target_id is None or target_id not in _ids_of(record.get(field)):
                self.errors += 1
                _add_result(connection, "error", "relation_differs",
                            f"{table}#{row['odoo_id']} field '{field}' does not hold relation target {target_table}#{relation['target_id']}",
                            table, row["odoo_id"], field)

    def _check_files(self, table: str, row: dict, record: dict) -> None:
        connection = self.connection
        targets = connection.execute(
            "SELECT target_field,mode,uploaded_id,state FROM attachment_targets "
            "WHERE target_table=? AND target_odoo_id=? AND state IN ('uploaded','verified')",
            (table, row["odoo_id"]),
        ).fetchall()
        by_field: dict[str, list[tuple[int, str]]] = {}
        for target_field, mode, uploaded_id, _state in targets:
            if isinstance(uploaded_id, int):
                by_field.setdefault(str(target_field), []).append((uploaded_id, str(mode)))
        for field, wanted in by_field.items():
            value = record.get(field)
            actual_ids = _ids_of(value) if any(mode == "add" for _id, mode in wanted) else [_id_of(value)]
            for uploaded_id, mode in wanted:
                if mode == "add" and uploaded_id not in actual_ids:
                    self.errors += 1
                    _add_result(connection, "error", "file_not_attached",
                                f"{table}#{row['odoo_id']} field '{field}' does not list uploaded file {uploaded_id}",
                                table, row["odoo_id"], field)
                elif mode != "add" and actual_ids and actual_ids[0] != uploaded_id:
                    self.errors += 1
                    _add_result(connection, "error", "file_not_attached",
                                f"{table}#{row['odoo_id']} field '{field}' does not hold uploaded file {uploaded_id}",
                                table, row["odoo_id"], field)

    def _collect_sums(
        self,
        table: str,
        target_model: str,
        server_id: int,
        record: dict,
        sums: dict[str, dict],
        expected_fields: dict[str, str],
    ) -> None:
        spec = None
        for field in expected_fields:
            spec = self.spec(target_model, field)
            if spec.type not in ("integer", "float", "monetary"):
                continue
            bucket = sums.setdefault(field, {"sum": Decimal(0), "min": None, "max": None, "empty": 0, "count": 0})
            value = record.get(field)
            if _empty(value):
                bucket["empty"] += 1
                continue
            number = parse_decimal(str(value))
            if number is None:
                continue
            bucket["sum"] += number
            bucket["count"] += 1
            bucket["min"] = number if bucket["min"] is None else min(bucket["min"], number)
            bucket["max"] = number if bucket["max"] is None else max(bucket["max"], number)

    def _compare_sums(self, table: str, sums: dict[str, dict], closed: int) -> None:
        connection = self.connection
        plan_fields = [dict(row) for row in connection.execute(
            "SELECT * FROM plan_fields WHERE table_name=? AND selected=1", (table,)
        )]
        left_out = int(connection.execute(
            "SELECT COUNT(*) FROM left_out_rows WHERE table_name=?", (table,)
        ).fetchone()[0])
        sent_count = int(connection.execute(
            "SELECT COUNT(*) FROM upload_rows WHERE table_name=? AND state='sent'", (table,)
        ).fetchone()[0])
        found_there = connection.execute(
            "SELECT 1 FROM upload_rows WHERE table_name=? AND existing_server_id IS NOT NULL LIMIT 1", (table,)
        ).fetchone()
        dump_row = connection.execute(
            "SELECT row_count,staged_count FROM dump_tables WHERE name=?", (table,)
        ).fetchone()
        read = int(dump_row[0]) if dump_row else 0
        staged = int(dump_row[1]) if dump_row else 0
        count_row = connection.execute(
            "SELECT rows_server FROM verify_table_counts WHERE table_name=?", (table,)
        ).fetchone()
        server_had = int(count_row[0]) if count_row is not None else None
        if dump_row is None:
            pass  # rows one of Odoo's became besides: they are counted by what was sent
        elif read != staged:
            self.errors += 1
            _add_result(connection, "error", "count_mismatch",
                        f"{table}: read {read}, staged {staged}; counts do not agree", table)
        elif server_had is not None and server_had + closed != sent_count:
            self.errors += 1
            _add_result(connection, "error", "count_mismatch",
                        f"{table}: sent {sent_count}, but the server has {server_had} of them; counts do not agree",
                        table)
        elif read != sent_count + left_out:
            if left_out:
                _add_result(connection, "notice", "counts_with_left_out",
                            f"{table}: read {read}, staged {staged}, sent {sent_count}, left out by plan {left_out}",
                            table)
            else:
                self.errors += 1
                _add_result(connection, "error", "count_mismatch",
                            f"{table}: read {read}, staged {staged}, sent {sent_count}; counts do not agree",
                            table)
        for field in sums:
            source = next((item for item in plan_fields if item["target_field"] == field), None)
            if source is None or source["transform"] == "inverse":
                # No column of the backup has this sum: every single value was compared above.
                continue
            source_table, source_column = table, source["source_column"]
            stat = connection.execute(
                "SELECT value_count,numeric_count,sum_text,min_text,max_text,empty_count FROM column_stats "
                "WHERE table_name=? AND column_name=?", (source_table, source_column)
            ).fetchone()
            bucket = sums[field]
            if stat is None or not stat[2]:
                continue
            before_sum = parse_decimal(str(stat[2])) or Decimal(0)
            after_sum = bucket["sum"]
            before_min = parse_decimal(str(stat[3])) if stat[3] else None
            before_max = parse_decimal(str(stat[4])) if stat[4] else None
            message = (
                f"{source_table}.{source_column} -> {field}: before sum={before_sum} min={before_min} max={before_max} "
                f"empty={stat[5]}; after sum={after_sum} min={bucket['min']} max={bucket['max']} empty={bucket['empty']}"
            )
            mismatch = before_sum != after_sum
            if mismatch and not left_out and not found_there:
                self.errors += 1
                _add_result(connection, "error", "sum_mismatch", message, table, column=field)
            else:
                _add_result(connection, "notice", "numeric_sums", message, table, column=field)


def _verify_files(connection: sqlite3.Connection, client: StrataClient) -> None:
    for row in connection.execute(
        "SELECT * FROM attachment_targets WHERE state IN ('uploaded','verified','failed') ORDER BY attachment_id,seq"
    ).fetchall():
        if row["state"] == "failed":
            _add_result(connection, "error", "attachment_not_uploaded",
                        f"attachment #{row['attachment_id']} ('{row['attachment_name']}') was not uploaded: {row['error']}",
                        "ir_attachment", row["attachment_id"])
            continue
        file_id = row["uploaded_id"]
        if not isinstance(file_id, int):
            _add_result(connection, "error", "attachment_not_uploaded",
                        f"attachment #{row['attachment_id']} ('{row['attachment_name']}') has no uploaded file id",
                        "ir_attachment", row["attachment_id"])
            continue
        try:
            digest = hashlib.sha256()
            size = 0
            for piece in client.iter_file_content(file_id, PIECE_BYTES):
                digest.update(piece)
                size += len(piece)
            actual = digest.hexdigest()
            if actual != row["attachment_sha256"] or size != row["attachment_size"]:
                _add_result(connection, "error", "file_content_differs",
                            f"attachment #{row['attachment_id']} ('{row['attachment_name']}') file {file_id} "
                            "reads back with a different SHA-256 or size", "ir_attachment", row["attachment_id"])
            else:
                connection.execute(
                    "UPDATE attachment_targets SET state='verified',error='' WHERE attachment_id=? AND seq=?",
                    (row["attachment_id"], row["seq"]),
                )
        except ServerError as error:
            _add_result(connection, "error", "file_read_failed",
                        f"attachment #{row['attachment_id']} file {file_id} could not be read back: {error.message}",
                        "ir_attachment", row["attachment_id"])
    connection.commit()


def run_verify(
    work: str,
    address: str,
    api_key: str | None = None,
    progress=None,
    client: StrataClient | None = None,
) -> int:
    """Read each carried record and file back, compare counts/sums/values; write reports."""
    from .report import write_reports

    progress = progress or (lambda _message: None)
    try:
        connection = open_staging(work)
    except FileNotFoundError as error:
        raise OperationError(str(error)) from error
    try:
        if get_meta(connection, "check_complete") != "1" or get_meta(connection, "check_accepted") != "1":
            raise OperationError("there is no passing check for this work folder; run check first")
        if get_meta(connection, "plan_complete") != "1":
            raise OperationError("no plan is recorded in this work folder; run plan and upload first")
        backup_path = get_meta(connection, "backup_path")
        if not backup_path or not os.path.isfile(backup_path):
            raise OperationError("the checked backup file is no longer at its checked path; run check again")
        if sha256_file(backup_path) != get_meta(connection, "backup_sha256"):
            raise OperationError("the backup file changed since check; run check again before verify")
        key = api_key_for_command(api_key)
        active = client or StrataClient(address, key)
        if get_meta(connection, "upload_complete") != "1":
            _add_result(connection, "error", "upload_incomplete", "upload has not finished, so verification cannot pass")
        verifier = _Verifier(connection, active)
        for table, target_model in connection.execute(
            "SELECT table_name,target_model FROM plan_tables WHERE status='carried' ORDER BY order_no,table_name"
        ).fetchall():
            if connection.execute("SELECT 1 FROM upload_rows WHERE table_name=? LIMIT 1", (table,)).fetchone():
                progress(f"Reading back {table} from {active.base}")
                verifier.read_table(table, target_model)
        if verifier.trimmed:
            _add_result(connection, "notice", "blanks_taken_away",
                        f"{verifier.trimmed} texts lost only the blanks before or after them; the server keeps none there.")
        for place, count in verifier.anew.items():
            _add_result(connection, "notice", "worked_out_anew",
                        f"{count} value(s) of '{place}' are others than in Odoo: the server works them out from what the record is linked to.")
        for place, count in verifier.filled.items():
            _add_result(connection, "warning", "filled_by_server",
                        f"{count} value(s) of '{place}' are empty in Odoo and were filled in by the server.")
        progress("Reading every uploaded file back and comparing SHA-256")
        _verify_files(connection, active)
        errors = connection.execute("SELECT COUNT(*) FROM verify_results WHERE severity='error'").fetchone()[0]
        exit_code = 0 if int(errors) == 0 else 1
        set_meta(connection, "verify_complete", "1")
        set_meta(connection, "verify_errors", int(errors))
        set_meta(connection, "verify_exit_code", exit_code)
        connection.commit()
        write_reports(connection, work, "verify", exit_code)
        return exit_code
    finally:
        connection.close()
