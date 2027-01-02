"""Upload staged rows in test mode then save batches, with idempotent resume and file pieces."""

from __future__ import annotations

import hashlib
import json
import os
import sqlite3
import time
import zipfile

from .backup import PIECE_BYTES, sha256_file
from .business import TWIN_FIELDS
from .errors import OperationError
from .mapping import TABLES
from .plan import api_key_for_command
from .plan_match import server_id_of
from .server import (
    BatchTooLarge,
    NetworkError,
    ServerError,
    StrataClient,
)
from .staging import add_issue, dumps, get_meta, open_staging, set_meta


def _server_id_for_link(connection: sqlite3.Connection, link: dict) -> int | None:
    target_table = str(link.get("table") or "")
    target_id = link.get("odoo_id")
    if not isinstance(target_id, int):
        return None
    plan = connection.execute(
        "SELECT status FROM plan_tables WHERE table_name=?", (target_table,)
    ).fetchone()
    if plan is None:
        return None
    if plan[0] == "matched_only":
        row = connection.execute(
            "SELECT server_id FROM matched_records WHERE table_name=? AND odoo_id=?", (target_table, target_id)
        ).fetchone()
        return int(row[0]) if row else None
    row = connection.execute(
        "SELECT state,server_id FROM upload_rows WHERE table_name=? AND odoo_id=?", (target_table, target_id)
    ).fetchone()
    if row and row[0] == "sent" and isinstance(row[1], int):
        return int(row[1])
    return None


def _links_resolved(connection: sqlite3.Connection, row: dict) -> bool:
    for link in json.loads(row["links_json"]):
        if _server_id_for_link(connection, link) is None:
            return False
    return True


def _result_failure(payload: dict, mode: str) -> str | None:
    failed = payload.get("failed")
    first_problem = None
    for problem in payload.get("problems") or []:
        if isinstance(problem, dict) and problem.get("warning") is True:
            continue
        if isinstance(problem, dict):
            first_problem = str(problem.get("message") or "the server refused a row")
        else:
            first_problem = str(problem)
        break
    if isinstance(failed, list) and failed:
        return first_problem or "the server marked at least one row as failed"
    if first_problem is not None:
        return first_problem
    if mode == "save" and payload.get("saved") is False:
        return "the server did not save the batch"
    return None


def _record_batch(connection: sqlite3.Connection, table: str, rows: list[dict], state: str, error: str = "") -> None:
    connection.execute(
        "INSERT INTO upload_batches(table_name,row_ids_json,state,error) VALUES(?,?,?,?)",
        (table, dumps([row["odoo_id"] for row in rows]), state, error[:2000]),
    )


def _mark_failed(connection: sqlite3.Connection, table: str, rows: list[dict], message: str, target_model: str) -> None:
    for row in rows:
        if row.get("existing_server_id") is not None:
            # One the server made by itself: it is there and linked to, only not renamed as in Odoo.
            connection.execute(
                "UPDATE upload_rows SET state='sent',server_id=existing_server_id,fields_json='{}',links_json='[]',error=? "
                "WHERE table_name=? AND odoo_id=?", (message[:2000], table, row["odoo_id"]),
            )
            add_issue(connection, "warning", "twin_unchanged",
                      f"{table}#{row['odoo_id']} stays as the server made it: {message}", table, row["odoo_id"], target_model)
            continue
        connection.execute(
            "UPDATE upload_rows SET state='failed',error=? WHERE table_name=? AND odoo_id=?",
            (message[:2000], table, row["odoo_id"]),
        )
        add_issue(
            connection,
            "warning",
            "upload_row_failed",
            f"{table}#{row['odoo_id']} was refused by Strata and left out: {message}",
            table,
            row["odoo_id"],
            target_model,
        )
    _record_batch(connection, table, rows, "failed", message)
    connection.commit()


def _mark_sent(connection: sqlite3.Connection, table: str, rows: list[dict], ids: list[int]) -> None:
    for row, server_id in zip(rows, ids):
        connection.execute(
            "UPDATE upload_rows SET state='sent',server_id=?,error='' WHERE table_name=? AND odoo_id=?",
            (server_id, table, row["odoo_id"]),
        )
    _record_batch(connection, table, rows, "saved")
    connection.commit()


def _build_request(
    connection: sqlite3.Connection, rows: list[dict]
) -> tuple[list[str], list[list[str]]]:
    direct_fields: list[str] = []
    link_fields: list[str] = []
    seen: set[str] = set()
    link_seen: set[str] = set()
    for row in rows:
        for name in json.loads(row["fields_json"]):
            if name not in seen:
                seen.add(name)
                direct_fields.append(name)
        for link in json.loads(row["links_json"]):
            name = str(link["field"])
            if name not in link_seen:
                link_seen.add(name)
                link_fields.append(name)
    use_numeric_identity = rows[0].get("existing_server_id") is not None
    identity_field = ".id" if use_numeric_identity else "id"
    fields = [identity_field] + direct_fields + [name + "/.id" for name in link_fields if name not in seen]
    out_rows: list[list[str]] = []
    for row in rows:
        direct = json.loads(row["fields_json"])
        links = json.loads(row["links_json"])
        link_values: dict[str, list[str]] = {}
        for link in links:
            server_id = _server_id_for_link(connection, link)
            if server_id is None:
                raise ServerError(f"link target for {row['table_name']}#{row['odoo_id']} is no longer on the server")
            link_values.setdefault(str(link["field"]), []).append(str(server_id))
        identity = (
            str(row["existing_server_id"]) if use_numeric_identity else str(row["external_id"])
        )
        cells: list[str] = [identity]
        for name in direct_fields:
            cells.append(direct.get(name, ""))
        for name in fields[1 + len(direct_fields) :]:
            base = name[:-4] if name.endswith("/.id") else name
            cells.append(",".join(link_values.get(base, [])))
        out_rows.append(cells)
    return fields, out_rows


class _UploadState:
    def __init__(self, connection: sqlite3.Connection, client: StrataClient, target_model: str, stop_after=None) -> None:
        self.connection = connection
        self.client = client
        self.target_model = target_model
        self.stop_after = stop_after
        self.saved_batches = 0


def _process_batch(
    state: _UploadState, table: str, rows: list[dict], target_model: str
) -> None:
    connection = state.connection
    client = state.client
    if not rows:
        return
    identities = {row.get("existing_server_id") is not None for row in rows}
    if len(identities) > 1:
        for numeric in (True, False):
            group = [row for row in rows if (row.get("existing_server_id") is not None) == numeric]
            if group:
                _process_batch(state, table, group, target_model)
        return
    try:
        fields, cells = _build_request(connection, rows)
    except ServerError as error:
        _mark_failed(connection, table, rows, error.message, target_model)
        return
    try:
        test_result = client.import_rows(target_model, fields, cells, "test")
    except BatchTooLarge:
        if len(rows) > 1:
            half = len(rows) // 2
            _process_batch(state, table, rows[:half], target_model)
            _process_batch(state, table, rows[half:], target_model)
        else:
            _mark_failed(connection, table, rows, "the row's request is larger than Strata's body limit", target_model)
        return
    except NetworkError:
        raise
    except ServerError as error:
        if error.status in (429, 503):
            raise NetworkError(error.message) from error
        if len(rows) > 1:
            half = len(rows) // 2
            _process_batch(state, table, rows[:half], target_model)
            _process_batch(state, table, rows[half:], target_model)
        else:
            _mark_failed(connection, table, rows, error.message, target_model)
        return
    failure = _result_failure(test_result, "test")
    if failure is not None:
        if len(rows) > 1:
            half = len(rows) // 2
            _process_batch(state, table, rows[:half], target_model)
            _process_batch(state, table, rows[half:], target_model)
        else:
            _mark_failed(connection, table, rows, failure, target_model)
        return
    try:
        save_result = client.import_rows(target_model, fields, cells, "save")
    except BatchTooLarge:
        if len(rows) > 1:
            half = len(rows) // 2
            _process_batch(state, table, rows[:half], target_model)
            _process_batch(state, table, rows[half:], target_model)
        else:
            _mark_failed(connection, table, rows, "the row's request is larger than Strata's body limit", target_model)
        return
    except NetworkError:
        raise
    except ServerError as error:
        if error.status in (429, 503):
            raise NetworkError(error.message) from error
        if len(rows) > 1:
            half = len(rows) // 2
            _process_batch(state, table, rows[:half], target_model)
            _process_batch(state, table, rows[half:], target_model)
        else:
            _mark_failed(connection, table, rows, error.message, target_model)
        return
    failure = _result_failure(save_result, "save")
    ids = save_result.get("ids")
    if failure is None and (not isinstance(ids, list) or len(ids) != len(rows) or not all(isinstance(item, int) for item in ids)):
        bad_answer = f"the server answered with {len(ids) if isinstance(ids, list) else 0} ids for {len(rows)} rows"
        # Saving again with the same external ids is safe and recovers a lost or damaged answer.
        try:
            retry_result = client.import_rows(target_model, fields, cells, "save")
        except NetworkError:
            raise
        except ServerError as error:
            if error.status in (429, 503):
                raise NetworkError(error.message) from error
            retry_result = {}
        retry_failure = _result_failure(retry_result, "save")
        retry_ids = retry_result.get("ids")
        if (
            retry_failure is None
            and isinstance(retry_ids, list)
            and len(retry_ids) == len(rows)
            and all(isinstance(item, int) for item in retry_ids)
        ):
            save_result, ids = retry_result, retry_ids
        else:
            failure = bad_answer
    if failure is not None:
        if len(rows) > 1:
            half = len(rows) // 2
            _process_batch(state, table, rows[:half], target_model)
            _process_batch(state, table, rows[half:], target_model)
        else:
            _mark_failed(connection, table, rows, failure, target_model)
        return
    _mark_sent(connection, table, rows, ids)
    state.saved_batches += 1
    if state.stop_after is not None and state.saved_batches >= state.stop_after:
        raise OperationError("upload stopped after the requested number of saved batches; run upload again to resume")


def _pending_count(connection: sqlite3.Connection, table: str) -> int:
    return int(connection.execute(
        "SELECT COUNT(*) FROM upload_rows WHERE table_name=? AND state='pending'", (table,)
    ).fetchone()[0])


def _upload_table(state: _UploadState, table: str, target_model: str, batch_size: int) -> None:
    connection = state.connection
    while _pending_count(connection, table):
        made_progress = False
        last_id: int | None = None
        while True:
            if last_id is None:
                chunk = connection.execute(
                    "SELECT * FROM upload_rows WHERE table_name=? AND state='pending' ORDER BY odoo_id LIMIT 200",
                    (table,),
                ).fetchall()
            else:
                chunk = connection.execute(
                    "SELECT * FROM upload_rows WHERE table_name=? AND state='pending' AND odoo_id>? "
                    "ORDER BY odoo_id LIMIT 200",
                    (table, last_id),
                ).fetchall()
            if not chunk:
                break
            last_id = chunk[-1]["odoo_id"]
            ready: list[dict] = []
            for record in chunk:
                row = dict(record)
                if not _links_resolved(connection, row):
                    continue
                ready.append(row)
                if len(ready) >= batch_size:
                    _process_batch(state, table, ready, target_model)
                    ready = []
                    made_progress = True
            if ready:
                _process_batch(state, table, ready, target_model)
                made_progress = True
        if not made_progress:
            pending = [dict(row) for row in connection.execute(
                "SELECT * FROM upload_rows WHERE table_name=? AND state='pending' ORDER BY odoo_id", (table,)
            )]
            for row in pending:
                _mark_failed(
                    connection, table, [row],
                    "a link target was refused or left out, so this row cannot be attached", target_model,
                )
            break


def _pair_twins(connection: sqlite3.Connection, client: StrataClient, table: str) -> None:
    """Pair the places, operation types and routes a warehouse made for itself with Odoo's, now that it is there."""
    rule = TABLES.get(table)
    if rule is None or not rule.twins:
        return
    owners = {
        int(row["server_id"]): row for row in connection.execute(
            "SELECT odoo_id,server_id,existing_server_id FROM upload_rows WHERE table_name=? AND state='sent'", (table,)
        ).fetchall()
    }
    there = {
        str(item.get("name")) for item in client.model(str(rule.target_model)).get("fields") or [] if isinstance(item, dict)
    }
    columns = [column for column, _twin in rule.twins if column in there]
    if not owners or not columns:
        return
    for record in client.read(str(rule.target_model), sorted(owners), columns):
        owner = owners.get(record.get("id"))
        if owner is None:
            continue
        for column in columns:
            server_id = server_id_of(record.get(column))
            twin = connection.execute(
                "SELECT u.table_name,u.odoo_id,u.fields_json FROM twins t JOIN upload_rows u ON u.table_name=t.table_name "
                "AND u.odoo_id=t.odoo_id WHERE t.owner_table=? AND t.owner_id=? AND t.column_name=? AND u.state='pending'",
                (table, owner["odoo_id"], column),
            ).fetchone()
            if server_id is None or twin is None:
                continue
            # What stood on the server before is linked to and never changed; the parts of a new one get Odoo's names.
            wanted = () if owner["existing_server_id"] is not None else TWIN_FIELDS.get(twin["table_name"], ())
            cells = {name: cell for name, cell in json.loads(twin["fields_json"]).items() if name in wanted and cell != ""}
            if column == "view_location_id":
                cells = {}  # named after the warehouse's short name, by the server
            connection.execute(
                "UPDATE upload_rows SET existing_server_id=?,fields_json=?,links_json='[]',server_id=?,state=? "
                "WHERE table_name=? AND odoo_id=?",
                (server_id, dumps(cells), None if cells else server_id, "pending" if cells else "sent", twin["table_name"], twin["odoo_id"]),
            )
    connection.commit()


def _relation_failed(connection: sqlite3.Connection, group: sqlite3.Row, source_id: int, error: str, target_id: int | None = None) -> None:
    connection.execute(
        "UPDATE relation_links SET state='failed',error=? WHERE rel_table=? AND source_table=? AND source_id=? AND target_field=?"
        + ("" if target_id is None else " AND target_id=?"),
        (error[:2000], group["rel_table"], group["source_table"], source_id, group["target_field"], *(() if target_id is None else (target_id,))),
    )
    add_issue(connection, "warning", "relation_failed",
              f"{group['rel_table']} link of {group['source_table']}#{source_id} is left out: {error}",
              group["rel_table"], source_id, group["target_field"])


def _save_links(connection: sqlite3.Connection, client: StrataClient, group: sqlite3.Row, rows: list[tuple[int, int, str]]) -> None:
    """Give records their links: `rows` are Odoo's number, the server's, and the numbers linked to. As an import, which tells nobody."""
    problem = None
    try:
        result = client.import_rows(
            group["target_model"], [".id", f"{group['target_field']}/.id"], [[str(server_id), cell] for _id, server_id, cell in rows], "save"
        )
        problem = _result_failure(result, "save")
    except (BatchTooLarge, ServerError) as error:
        if isinstance(error, NetworkError) or getattr(error, "status", None) in (429, 503):
            raise NetworkError(str(error)) from error
        problem = str(error)
    if problem is not None and len(rows) > 1:
        half = len(rows) // 2
        _save_links(connection, client, group, rows[:half])
        _save_links(connection, client, group, rows[half:])
        return
    for source_id, _server_id, _cell in rows:
        if problem is not None:
            _relation_failed(connection, group, source_id, problem)
        else:
            connection.execute(
                "UPDATE relation_links SET state='sent',error='' WHERE rel_table=? AND source_table=? AND source_id=? AND target_field=? "
                "AND state='pending'", (group["rel_table"], group["source_table"], source_id, group["target_field"]),
            )
    connection.commit()


def _process_relations(connection: sqlite3.Connection, client: StrataClient, batch_size: int) -> None:
    """Write every record's links of one field at once, many records together."""
    for group in connection.execute(
        "SELECT DISTINCT rel_table,source_table,target_model,target_field FROM relation_links WHERE state='pending' ORDER BY rel_table,source_table"
    ).fetchall():
        links: dict[int, list[int]] = {}
        for row in connection.execute(
            "SELECT source_id,target_table,target_id,mode FROM relation_links WHERE rel_table=? AND source_table=? AND target_field=? "
            "AND state='pending' ORDER BY source_id,target_id", (group["rel_table"], group["source_table"], group["target_field"]),
        ).fetchall():
            of_record = links.setdefault(row["source_id"], [])
            if row["mode"] == "none":
                continue
            target = _server_id_for_link(connection, {"table": row["target_table"], "odoo_id": row["target_id"]})
            if target is None:
                _relation_failed(connection, group, row["source_id"], "the record it names is not on the server", row["target_id"])
            else:
                of_record.append(target)
        ready: list[tuple[int, int, str]] = []
        for source_id, targets in links.items():
            source = _server_id_for_link(connection, {"table": group["source_table"], "odoo_id": source_id})
            if source is None:
                _relation_failed(connection, group, source_id, "its record is not on the server")
            else:
                ready.append((source_id, source, ",".join(map(str, targets))))
        for start in range(0, len(ready), batch_size):
            _save_links(connection, client, group, ready[start:start + batch_size])
    connection.commit()


def _zip_chunk(path: str, entry_name: str, start: int, count: int) -> bytes:
    try:
        with zipfile.ZipFile(path) as archive:
            with archive.open(entry_name, "r") as handle:
                skipped = 0
                while skipped < start:
                    piece = handle.read(min(PIECE_BYTES, start - skipped))
                    if not piece:
                        raise ServerError("the backup zip ended before the recorded file offset")
                    skipped += len(piece)
                data = bytearray()
                while len(data) < count:
                    piece = handle.read(count - len(data))
                    if not piece:
                        break
                    data.extend(piece)
                return bytes(data)
    except (OSError, zipfile.BadZipFile, KeyError) as error:
        raise ServerError(f"could not read attachment data from the backup: {error}") from error


def _read_back_hash(client: StrataClient, file_id: int) -> tuple[str, int]:
    digest = hashlib.sha256()
    size = 0
    for piece in client.iter_file_content(file_id, PIECE_BYTES):
        digest.update(piece)
        size += len(piece)
    return digest.hexdigest(), size


def _mark_attachment_failed(connection: sqlite3.Connection, target: sqlite3.Row, message: str) -> None:
    connection.execute(
        "UPDATE attachment_targets SET state='failed',error=? WHERE attachment_id=? AND seq=?",
        (message[:2000], target["attachment_id"], target["seq"]),
    )
    add_issue(
        connection,
        "warning",
        "attachment_upload_failed",
        f"attachment #{target['attachment_id']} ('{target['attachment_name']}') to "
        f"{target['target_model']}#{target['target_odoo_id']}.{target['target_field']} is left out: {message}",
        "ir_attachment",
        target["attachment_id"],
        target["target_field"],
    )
    connection.commit()


def _file_that_is_there(client: StrataClient, target: dict, record_id: int) -> int | None:
    """The same file on the record already, from an earlier run: it is not added a second time."""
    records = client.read(target["target_model"], [record_id], [target["target_field"]])
    held = records[0].get(target["target_field"]) if records else None
    for item in held if isinstance(held, list) else [held]:
        if (
            isinstance(item, dict) and item.get("size") == int(target["attachment_size"]) and isinstance(item.get("id"), int)
            and _read_back_hash(client, item["id"])[0] == target["attachment_sha256"]
        ):
            return item["id"]
    return None


def _upload_attachment_targets(
    connection: sqlite3.Connection,
    client: StrataClient,
    backup_path: str,
    sleep=time.sleep,
) -> None:
    for raw_target in connection.execute(
        "SELECT * FROM attachment_targets WHERE state IN ('pending','uploading','attached_check') "
        "ORDER BY attachment_id,seq"
    ).fetchall():
        target = dict(raw_target)
        try:
            record_row = connection.execute(
                "SELECT state,server_id FROM upload_rows WHERE table_name=? AND odoo_id=?",
                (target["target_table"], target["target_odoo_id"]),
            ).fetchone()
            if not record_row or record_row[0] != "sent" or not isinstance(record_row[1], int):
                _mark_attachment_failed(connection, raw_target, "the target record is not on the server")
                continue
            record_id = int(record_row[1])
            file_id = target["uploaded_id"]
            size = int(target["attachment_size"])
            there = None if file_id else _file_that_is_there(client, target, record_id)
            if there is not None:
                connection.execute(
                    "UPDATE attachment_targets SET uploaded_id=?,uploaded_size=?,uploaded_sha256=?,state='uploaded',stratum_id=?,error='' "
                    "WHERE attachment_id=? AND seq=?",
                    (there, size, target["attachment_sha256"], record_id, target["attachment_id"], target["seq"]),
                )
                connection.commit()
                continue
            if not file_id:
                started = client.start_file(target["attachment_name"], size)
                file_id = int(started["id"])
                connection.execute(
                    "UPDATE attachment_targets SET uploaded_id=?,state='uploading' WHERE attachment_id=? AND seq=?",
                    (file_id, target["attachment_id"], target["seq"]),
                )
                connection.commit()
            piece_limit = PIECE_BYTES
            retries = 0
            while True:
                info = client.file_info(file_id)
                if info.get("ready"):
                    break
                received = int(info.get("received") or 0)
                if received >= size:
                    break
                wanted = min(piece_limit, size - received)
                data = _zip_chunk(backup_path, target["zip_entry"], received, wanted)
                if not data:
                    raise ServerError("the backup contains less file data than attachment_size declared")
                try:
                    client.send_file_piece(file_id, received, data)
                except NetworkError:
                    retries += 1
                    if retries > 5:
                        raise
                    sleep(min(1.0 * retries, 4.0))
                except ServerError as error:
                    if error.status == 409:
                        continue
                    raise
            actual_hash, actual_size = _read_back_hash(client, file_id)
            if actual_hash != target["attachment_sha256"] or actual_size != size:
                _mark_attachment_failed(connection, raw_target,
                                        "content read back from the server does not match the backup SHA-256/size")
                continue
            connection.execute(
                "UPDATE attachment_targets SET uploaded_size=?,uploaded_sha256=?,state='attached_check' "
                "WHERE attachment_id=? AND seq=?",
                (actual_size, actual_hash, target["attachment_id"], target["seq"]),
            )
            connection.commit()
            if target["mode"] == "single":
                client.write(target["target_model"], [record_id], {target["target_field"]: file_id})
            else:
                client.write(target["target_model"], [record_id], {target["target_field"]: {"add": [file_id]}})
            connection.execute(
                "UPDATE attachment_targets SET state='uploaded',stratum_id=?,error='' WHERE attachment_id=? AND seq=?",
                (record_id, target["attachment_id"], target["seq"]),
            )
            connection.commit()
        except NetworkError:
            raise
        except ServerError as error:
            if error.status in (429, 503):
                raise NetworkError(error.message) from error
            _mark_attachment_failed(connection, raw_target, error.message)
    connection.commit()


def confirm_upload(server: str, confirmation: str | None) -> None:
    """Require a typed yes naming the server before any save."""
    if confirmation is None:
        try:
            confirmation = input(f"Saving to {server}. Type YES to continue: ")
        except EOFError as error:
            raise OperationError("no confirmation was typed; nothing was saved") from error
    typed = confirmation.strip()
    if typed.casefold() == "yes":
        return
    if typed == server:
        return
    raise OperationError(
        f"not confirmed; type YES (the server is {server}) before saving. Nothing was saved."
    )


def _upload_error_counts(connection: sqlite3.Connection) -> tuple[int, int]:
    failed_rows = connection.execute("SELECT COUNT(*) FROM upload_rows WHERE state='failed'").fetchone()[0]
    failed_relations = connection.execute("SELECT COUNT(*) FROM relation_links WHERE state='failed'").fetchone()[0]
    failed_attachments = connection.execute("SELECT COUNT(*) FROM attachment_targets WHERE state='failed'").fetchone()[0]
    return int(failed_rows) + int(failed_relations) + int(failed_attachments), 0


def run_upload(
    work: str,
    address: str,
    api_key: str | None = None,
    company_name: str = "",
    confirmation: str | None = None,
    progress=None,
    client: StrataClient | None = None,
    batch_size: int = 50,
    stop_after_batches: int | None = None,
) -> int:
    """Test then save all staged carried rows and their files. Resume is always safe."""
    from .report import write_reports

    progress = progress or (lambda _message: None)
    try:
        connection = open_staging(work)
    except FileNotFoundError as error:
        raise OperationError(str(error)) from error
    try:
        if get_meta(connection, "check_complete") != "1":
            raise OperationError("no passing check is recorded in this work folder; run check first")
        if get_meta(connection, "check_accepted") != "1":
            raise OperationError(
                "the recorded check has blocking backup errors; upload refuses. Fix the backup and run check again."
            )
        backup_path = get_meta(connection, "backup_path")
        if backup_path:
            if not os.path.isfile(backup_path):
                raise OperationError("the checked backup file is no longer at its checked path; run check again")
            if sha256_file(backup_path) != get_meta(connection, "backup_sha256"):
                raise OperationError(
                    "the backup file changed since check (its SHA-256 differs); upload refuses. Run check again."
                )
        if get_meta(connection, "plan_complete") != "1":
            raise OperationError("run plan for this server before upload; nothing was sent")
        if int(get_meta(connection, "plan_errors", "0") or 0) > 0:
            raise OperationError("the saved plan has blocking errors; see report.html and fix them before upload")
        key = api_key_for_command(api_key)
        active_client = client or StrataClient(address, key)
        planned_server = json.loads(get_meta(connection, "plan_server", "{}") or "{}").get("address", "")
        if planned_server and planned_server != active_client.base:
            raise OperationError(
                f"the saved plan is for {planned_server}, not {active_client.base}; run plan for this server first"
            )
        progress(f"Upload will save rows to {active_client.base}; it asks for confirmation before the first save")
        confirm_upload(active_client.base, confirmation)
        state = _UploadState(connection, active_client, "", stop_after_batches)
        for table, target_model in connection.execute(
            "SELECT table_name,target_model FROM plan_tables WHERE status='carried' ORDER BY order_no,table_name"
        ).fetchall():
            pending = _pending_count(connection, table)
            if pending:
                progress(f"Uploading {table}: {pending} pending row(s) (test then save)")
            state.target_model = target_model
            _upload_table(state, table, target_model, max(1, batch_size))
            _pair_twins(connection, active_client, table)
        progress("Writing the links between records")
        _process_relations(connection, active_client, max(1, batch_size))
        progress("Uploading and verifying attachment files in pieces")
        _upload_attachment_targets(connection, active_client, backup_path)
        errors, warnings = _upload_error_counts(connection)
        exit_code = 0 if errors == 0 else 1
        set_meta(connection, "upload_complete", "1")
        set_meta(connection, "upload_errors", errors)
        set_meta(connection, "upload_exit_code", exit_code)
        connection.commit()
        write_reports(connection, work, "upload", exit_code)
        progress("Upload finished. Verify is still to be done: run verify against the same server.")
        return exit_code
    finally:
        connection.close()
