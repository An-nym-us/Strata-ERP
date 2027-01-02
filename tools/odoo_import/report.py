"""Build report.json and a standalone, script-free, fully escaped report.html."""

from __future__ import annotations

import html
import json
import os
import sqlite3

from .staging import committed_at, get_meta, set_meta

_GROUP_LABELS = {
    "odoo": "Odoo's own",
    "enterprise": "Enterprise",
    "custom": "Custom (probably)",
    "manual": "Made by hand",
    "unknown": "Unknown",
    "secret": "Secrets (never written)",
    "carried": "Carried",
    "computed": "Computed / merged",
    "left_out": "Left out",
}


def _all(connection: sqlite3.Connection, sql: str, params: tuple = ()) -> list[dict]:
    cursor = connection.execute(sql, params)
    columns = [item[0] for item in cursor.description]
    return [dict(zip(columns, row)) for row in cursor.fetchall()]


def _table_columns(connection: sqlite3.Connection, table: str) -> list[dict]:
    return _all(
        connection,
        "SELECT column_name,sql_type,data_type,app,app_group,group_name,reason,secret,was_unknown "
        "FROM dump_columns WHERE table_name=? ORDER BY position",
        (table,),
    )


def _plan_state(connection: sqlite3.Connection, table: str) -> tuple[str, str, str]:
    row = connection.execute(
        "SELECT status,target_model,reason FROM plan_tables WHERE table_name=?", (table,)
    ).fetchone()
    if row:
        return str(row[0]), str(row[1]), str(row[2])
    row = connection.execute(
        "SELECT status,target_model,reason FROM dump_tables WHERE name=?", (table,)
    ).fetchone()
    if row:
        return str(row[0]), str(row[1] or ""), str(row[2] or "")
    return "unknown", "", ""


def _group_of(status: str) -> str:
    """Collapse internal modes to the four report groups every table must belong to."""
    if status == "matched_only":
        return "carried"
    return status if status in ("carried", "computed", "left_out", "unknown") else "unknown"


def _upload_counts(connection: sqlite3.Connection) -> dict[str, dict[str, int]]:
    result: dict[str, dict[str, int]] = {}
    for table, state, count in connection.execute(
        "SELECT table_name,state,COUNT(*) FROM upload_rows GROUP BY table_name,state"
    ):
        result.setdefault(table, {})[state] = int(count)
    return result


def _sample_names(connection: sqlite3.Connection, table: str) -> list[str]:
    """Up to three escaped-in-HTML non-secret name samples for a readable report."""
    name_column = connection.execute(
        "SELECT secret FROM dump_columns WHERE table_name=? AND column_name='name'", (table,)
    ).fetchone()
    if name_column is None or name_column[0]:
        return []
    samples: list[str] = []
    for (raw,) in connection.execute(
        "SELECT json_extract(data_json,'$.name') FROM staged_rows WHERE table_name=? "
        "AND json_extract(data_json,'$.name') IS NOT NULL AND json_extract(data_json,'$.name')!='' "
        "ORDER BY row_no LIMIT 3",
        (table,),
    ):
        text = str(raw)
        if text.lstrip().startswith("{"):
            try:
                decoded = json.loads(text)
                if isinstance(decoded, dict):
                    text = str(decoded.get("en_US") or next((v for v in decoded.values() if v), text))
            except ValueError:
                pass
        samples.append(text[:120])
    return samples


def _build_tables(connection: sqlite3.Connection, upload_counts: dict[str, dict[str, int]]) -> list[dict]:
    tables: list[dict] = []
    dump_rows = _all(connection, "SELECT * FROM dump_tables ORDER BY name")
    verify_counts = {row["table_name"]: row for row in _all(connection, "SELECT * FROM verify_table_counts")}
    for row in dump_rows:
        table = row["name"]
        plan_status, plan_target, plan_reason = _plan_state(connection, table)
        state = plan_status or row["status"]
        matched = connection.execute(
            "SELECT COUNT(*) FROM matched_records WHERE table_name=?", (table,)
        ).fetchone()[0]
        states = upload_counts.get(table, {})
        planned = sum(states.values())
        sent = states.get("sent", 0)
        failed = states.get("failed", 0)
        if state in ("carried", "matched_only"):
            if state == "matched_only":
                carried = matched
            elif plan_status:
                carried = planned
            else:
                carried = int(row["row_count"])
            left_out = max(int(row["row_count"]) - int(carried), 0)
        elif state == "computed":
            carried, left_out = 0, 0
        else:
            carried, left_out = 0, int(row["row_count"])
        stats = _all(
            connection,
            "SELECT column_name,value_count,empty_count,numeric_count,sum_text,min_text,max_text "
            "FROM column_stats WHERE table_name=? ORDER BY column_name",
            (table,),
        )
        tables.append(
            {
                "table": table,
                "app": row["app"] or "",
                "app_group": row["app_group"] or "unknown",
                "dump_status": row["status"],
                "status": state,
                "group": _group_of(state),
                "reason": plan_reason or row["reason"],
                "target_model": plan_target or row["target_model"] or "",
                "rows_read": int(row["row_count"]),
                "rows_staged": int(row["staged_count"]),
                "rows_nonempty": int(row["nonempty_rows"]),
                "rows_carried": int(carried),
                "rows_left_out": int(left_out),
                "rows_planned": planned,
                "rows_sent": int(sent),
                "rows_server": int(verify_counts[table]["rows_server"]) if table in verify_counts else None,
                "rows_failed": int(failed),
                "rows_matched": int(matched),
                "computed": state == "computed",
                "samples": _sample_names(connection, table),
                "columns": _table_columns(connection, table),
                "stats": stats,
            }
        )
    return tables


def _issue_lists(connection: sqlite3.Connection) -> dict:
    items = _all(connection, "SELECT * FROM issues ORDER BY id")
    errors = sum(1 for item in items if item["severity"] == "error")
    warnings = sum(1 for item in items if item["severity"] == "warning")
    notices = sum(1 for item in items if item["severity"] == "notice")
    return {"errors": errors, "warnings": warnings, "notices": notices, "items": items}


def build_report(connection: sqlite3.Connection, command: str, exit_code: int | None = None) -> dict:
    """Collect all current state into one JSON-serializable report."""
    upload_counts = _upload_counts(connection)
    tables = _build_tables(connection, upload_counts)
    issues = _issue_lists(connection)
    archive_files = _all(connection, "SELECT * FROM archive_files ORDER BY entry_name")
    attachments = _all(
        connection,
        "SELECT id,name,res_model,res_field,res_id,store_fname,checksum,file_size,type,status,reason "
        "FROM attachments ORDER BY id",
    )
    targets = _all(connection, "SELECT * FROM attachment_targets ORDER BY attachment_id,seq")
    broken = _all(connection, "SELECT * FROM broken_links ORDER BY source_table,source_id,column_name")
    loops = _all(connection, "SELECT * FROM loop_nodes ORDER BY table_name,odoo_id")
    plan_tables = _all(connection, "SELECT * FROM plan_tables ORDER BY order_no,table_name")
    for plan_row in plan_tables:
        plan_row["group"] = _group_of(plan_row["status"])
    plan_fields = _all(connection, "SELECT * FROM plan_fields ORDER BY table_name,id")
    matched = _all(connection, "SELECT * FROM matched_records ORDER BY table_name,odoo_id")
    relations = _all(connection, "SELECT * FROM relation_links ORDER BY rel_table,source_id")
    upload_state_counts = _all(
        connection,
        "SELECT table_name,state,COUNT(*) AS count FROM upload_rows GROUP BY table_name,state "
        "ORDER BY table_name,state",
    )
    failed_rows = _all(
        connection,
        "SELECT table_name,odoo_id,external_id,target_model,error FROM upload_rows "
        "WHERE state='failed' ORDER BY table_name,odoo_id",
    )
    batches = _all(connection, "SELECT id,table_name,state,error FROM upload_batches ORDER BY id")
    verify_results = _all(connection, "SELECT * FROM verify_results ORDER BY id")
    if exit_code is None:
        exit_code = int(get_meta(connection, "last_exit_code", "0"))
    status = "ok" if issues["errors"] == 0 and issues["warnings"] == 0 else ("errors" if issues["errors"] else "warnings")
    if command == "verify" and verify_results:
        status = "errors" if any(item["severity"] == "error" for item in verify_results) else status
    group_summary: dict[str, dict] = {}
    for item in tables:
        key = item["app_group"]
        bucket = group_summary.setdefault(
            key, {"group": key, "tables": 0, "rows": 0, "columns": 0, "columns_with_values": 0}
        )
        bucket["tables"] += 1
        bucket["rows"] += item["rows_read"]
        bucket["columns"] += len(item["columns"])
        value_counts = {stat["column_name"]: stat["value_count"] for stat in item["stats"]}
        bucket["columns_with_values"] += sum(
            1 for col in item["columns"] if value_counts.get(col["column_name"], 0) > 0
        )
    statement_kinds = {}
    try:
        statement_kinds = json.loads(get_meta(connection, "parse_statement_kinds", "{}"))
    except ValueError:
        pass
    report = {
        "generated_at": committed_at(),
        "command": command,
        "status": status,
        "exit_code": exit_code,
        "backup": {
            "name": get_meta(connection, "backup_name", ""),
            "sha256": get_meta(connection, "backup_sha256", ""),
            "version": get_meta(connection, "manifest_version", ""),
            "entry_count": int(get_meta(connection, "archive_entry_count", "0") or 0),
            "parse_rows": int(get_meta(connection, "parse_rows", "0") or 0),
            "skipped_statements": int(get_meta(connection, "parse_skipped_statements", "0") or 0),
            "statement_kinds": statement_kinds,
            "check_accepted": get_meta(connection, "check_accepted", "0") == "1",
        },
        "issues": issues,
        "group_summary": sorted(group_summary.values(), key=lambda item: item["group"]),
        "tables": tables,
        "files": {"archive_files": archive_files, "attachments": attachments, "attachment_targets": targets},
        "links": {"broken": broken, "loops": loops},
        "plan": {
            "tables": plan_tables,
            "fields": plan_fields,
            "matched_records": matched,
            "relation_links": relations,
        },
        "upload": {
            "state_counts": upload_state_counts,
            "batches": batches,
            "failed": failed_rows,
        },
        "verify": {"results": verify_results},
        "server": json.loads(get_meta(connection, "plan_server", "{}") or "{}"),
    }
    return report


def _esc(value: object) -> str:
    return html.escape("" if value is None else str(value), quote=True)


def _bar(carried: int, left: int) -> str:
    total = max(carried + left, 1)
    width = 0.0 if total == 0 else 100.0 * carried / total
    return (
        '<div class="bar" aria-label="carried and left out">'
        f'<span class="carried" style="width:{width:.1f}%"></span>'
        f'<span class="left" style="width:{100.0 - width:.1f}%"></span></div>'
    )


def _render_issues(report: dict) -> str:
    items = report["issues"]["items"]
    if not items:
        return "<p>No issues were found.</p>"
    unknown_first = sorted(
        items,
        key=lambda item: (
            0 if item["severity"] == "error" else 1 if item["kind"] == "unknown_values" else 2,
            item["id"],
        ),
    )
    rows = []
    for item in unknown_first:
        where = _esc(item["table_name"])
        if item["odoo_id"] is not None:
            where += f"#{_esc(item['odoo_id'])}"
        if item["column_name"]:
            where += f".{_esc(item['column_name'])}"
        rows.append(
            f"<tr class=\"{_esc(item['severity'])}\"><td>{_esc(item['severity'])}</td>"
            f"<td>{_esc(item['kind'])}</td><td>{where}</td><td>{_esc(item['message'])}</td></tr>"
        )
    return "<table><thead><tr><th>Level</th><th>Kind</th><th>Where</th><th>What</th></tr></thead><tbody>" + "".join(rows) + "</tbody></table>"


def _render_overview(report: dict) -> str:
    """What a person wants to know first: how much of what Strata has a place for is there."""
    rows = "".join(
        f"<tr><td><strong>{_esc(item['table'])}</strong></td><td class=\"num\">{item['rows_read']}</td>"
        f"<td class=\"num\">{item['rows_sent']}</td><td class=\"num\">{item['rows_left_out']}</td>"
        f"<td>{_bar(item['rows_sent'], max(item['rows_read'] - item['rows_sent'], 0))}</td></tr>"
        for item in report["tables"]
        if item["status"] == "carried" and item["rows_read"]
    )
    behind = [item for item in report["tables"] if item["status"] not in ("carried", "matched_only") and item["rows_read"]]
    return (
        "<table><thead><tr><th>Records</th><th>In the backup</th><th>On the server</th><th>Left behind by the plan</th>"
        f"<th>On the server / not</th></tr></thead><tbody>{rows}</tbody></table>"
        f"<p>{len(behind)} more tables with {sum(item['rows_read'] for item in behind)} rows have no place in this version. "
        "Each is listed below, and what is no secret of them is in the folder not_carried.</p>"
    )


def _render_tables(report: dict) -> str:
    rows = []
    for item in report["tables"]:
        samples = ""
        if item["samples"]:
            samples = "<br><small>Examples: " + ", ".join(_esc(sample) for sample in item["samples"]) + "</small>"
        rows.append(
            "<tr>"
            f"<td><strong>{_esc(item['table'])}</strong><br><small>{_esc(item['app'])}</small>{samples}</td>"
            f"<td>{_esc(_GROUP_LABELS.get(item['app_group'], item['app_group']))}</td>"
            f"<td>{_esc(_GROUP_LABELS.get(item['group'], item['group']))}<br><small>{_esc(item['reason'])}</small></td>"
            f"<td class=\"num\">{item['rows_read']}</td><td class=\"num\">{item['rows_staged']}</td>"
            f"<td class=\"num\">{item['rows_sent']}</td>"
            f"<td class=\"num\">{_esc(item['rows_server']) if item['rows_server'] is not None else '—'}</td>"
            f"<td class=\"num\">{item['rows_left_out']}</td><td>{_bar(item['rows_carried'], item['rows_left_out'])}</td>"
            "</tr>"
        )
    return (
        "<table><thead><tr><th>Table</th><th>App kind</th><th>Plan / reason</th>"
        "<th>Read</th><th>Staged</th><th>Sent</th><th>On server</th><th>Left out</th><th>Carried / left out</th></tr></thead><tbody>"
        + "".join(rows)
        + "</tbody></table>"
    )


def _render_columns(report: dict) -> str:
    blocks = []
    for item in report["tables"]:
        columns = item["columns"]
        if not columns:
            continue
        value_counts = {stat["column_name"]: stat["value_count"] for stat in item["stats"]}
        rows = "".join(
            f"<tr><td>{_esc(col['column_name'])}</td><td>{_esc(col['sql_type'])}</td>"
            f"<td>{_esc(col['app'])}</td><td>{_esc(_GROUP_LABELS.get(col['group_name'], col['group_name']))}</td>"
            f"<td class=\"num\">{value_counts.get(col['column_name'], 0)}</td><td>{_esc(col['reason'])}</td></tr>"
            for col in columns
        )
        blocks.append(
            f"<details><summary>{_esc(item['table'])} — {len(columns)} columns</summary>"
            "<table><thead><tr><th>Column</th><th>SQL type</th><th>App</th><th>Group</th>"
            "<th>Values</th><th>Reason</th></tr></thead><tbody>"
            + rows
            + "</tbody></table></details>"
        )
    return "".join(blocks) or "<p>No columns were read.</p>"


def _render_plan(report: dict) -> str:
    plan = report["plan"]
    if not plan["tables"]:
        return "<p>The plan has not run yet.</p>"
    rows = "".join(
        f"<tr><td>{_esc(row['table_name'])}</td><td>{_esc(row['mode'] or row['status'])}</td>"
        f"<td>{_esc(row['target_model'])}</td><td class=\"num\">{_esc(row['order_no'])}</td>"
        f"<td>{_esc(row['reason'])}</td></tr>"
        for row in plan["tables"]
    )
    fields = plan["fields"]
    field_rows = "".join(
        f"<tr><td>{_esc(field['table_name'])}.{_esc(field['source_column'])}</td>"
        f"<td>{_esc(field['target_field'])}</td><td>{_esc(field['kind'])}</td>"
        f"<td>{'kept' if field['selected'] else 'kept, written last' if field['transform'] == 'late' else 'left out'}</td></tr>"
        for field in fields
    )
    return (
        "<table><thead><tr><th>Table</th><th>Plan</th><th>Strata model</th><th>Order</th><th>Reason</th></tr></thead>"
        f"<tbody>{rows}</tbody></table>"
        + "<details><summary>Field map</summary><table><thead><tr><th>Source</th><th>Target</th><th>Kind</th>"
        f"<th>Selected</th></tr></thead><tbody>{field_rows}</tbody></table></details>"
    )


def _render_upload(report: dict) -> str:
    upload = report["upload"]
    if not upload["state_counts"]:
        return "<p>Nothing has been planned or uploaded yet.</p>"
    rows = "".join(
        f"<tr><td>{_esc(item['table_name'])}</td><td>{_esc(item['state'])}</td>"
        f"<td class=\"num\">{_esc(item['count'])}</td></tr>"
        for item in upload["state_counts"]
    )
    failed = "".join(
        f"<tr><td>{_esc(row['table_name'])}#{_esc(row['odoo_id'])}</td><td>{_esc(row['error'])}</td></tr>"
        for row in upload["failed"]
    )
    return (
        f"<table><thead><tr><th>Table</th><th>State</th><th>Rows</th></tr></thead><tbody>{rows}</tbody></table>"
        + (f"<h3>Refused rows and the server's words</h3><table><tbody>{failed}</tbody></table>" if failed else "")
    )


def _render_verify(report: dict) -> str:
    results = report["verify"]["results"]
    if not results:
        return "<p>Verification has not run yet, or was not recorded.</p>"
    rows = "".join(
        f"<tr class=\"{_esc(item['severity'])}\"><td>{_esc(item['severity'])}</td><td>{_esc(item['kind'])}</td>"
        f"<td>{_esc(item['table_name'])}{'#' + _esc(item['odoo_id']) if item['odoo_id'] is not None else ''}</td>"
        f"<td>{_esc(item['column_name'])}</td><td>{_esc(item['message'])}</td></tr>"
        for item in results
    )
    return f"<table><thead><tr><th>Level</th><th>Kind</th><th>Record</th><th>Column</th><th>What</th></tr></thead><tbody>{rows}</tbody></table>"


def _render_files(report: dict) -> str:
    files = report["files"]["archive_files"]
    attachments = report["files"]["attachments"]
    targets = report["files"]["attachment_targets"]
    if not files and not targets and not attachments:
        return "<p>No filestore files or attachments were recorded.</p>"
    attachment_rows = "".join(
        f"<tr><td>{_esc(item['id'])}</td><td>{_esc(item['name'])}</td><td>{_esc(item['res_model'])}"
        f"#{_esc(item['res_id'])}.{_esc(item['res_field'])}</td><td>{_esc(item['status'])}</td>"
        f"<td>{_esc(item['reason'])}</td></tr>"
        for item in attachments
    )
    file_rows = "".join(
        f"<tr><td>{_esc(item['relative_name'])}</td><td class=\"num\">{item['size']}</td>"
        f"<td>{_esc(item['status'])}</td><td>{_esc(item['reason'])}</td></tr>"
        for item in files
    )
    target_rows = "".join(
        f"<tr><td>{_esc(item['attachment_id'])}</td><td>{_esc(item['attachment_name'])}</td>"
        f"<td>{_esc(item['target_model'])}#{_esc(item['target_odoo_id'])}.{_esc(item['target_field'])}</td>"
        f"<td>{_esc(item['state'])}</td><td>{_esc(item['error'])}</td></tr>"
        for item in targets
    )
    return (
        "<h3>Attachments named by the backup</h3><table><thead><tr><th>Odoo id</th><th>Name</th>"
        f"<th>Record and field</th><th>Status</th><th>Reason</th></tr></thead><tbody>{attachment_rows}</tbody></table>"
        "<h3>Filestore entries</h3>"
        "<table><thead><tr><th>Filestore entry</th><th>Bytes</th><th>Status</th><th>Reason</th></tr></thead>"
        f"<tbody>{file_rows}</tbody></table>"
        + (
            "<h3>Files of carried records</h3><table><thead><tr><th>Odoo attachment</th><th>Name</th>"
            "<th>Destination</th><th>State</th><th>Error</th></tr></thead>"
            f"<tbody>{target_rows}</tbody></table>"
            if target_rows
            else ""
        )
    )


def _render_links(report: dict) -> str:
    broken = report["links"]["broken"]
    loops = report["links"]["loops"]
    if not broken and not loops:
        return "<p>Every checked link has a target and no parent loop was found.</p>"
    parts = []
    if broken:
        parts.append(
            "<table><thead><tr><th>Source table</th><th>Row id</th><th>Column</th><th>Missing target</th></tr></thead><tbody>"
            + "".join(
                f"<tr><td>{_esc(item['source_table'])}</td><td>{_esc(item['source_id'])}</td>"
                f"<td>{_esc(item['column_name'])}</td><td>{_esc(item['target_table'])}#{_esc(item['target_id'])}</td></tr>"
                for item in broken
            )
            + "</tbody></table>"
        )
    if loops:
        parts.append(
            "<h3>Parent loops</h3><table><thead><tr><th>Table</th><th>Row id</th></tr></thead><tbody>"
            + "".join(
                f"<tr><td>{_esc(item['table_name'])}</td><td>{_esc(item['odoo_id'])}</td></tr>" for item in loops
            )
            + "</tbody></table>"
        )
    return "".join(parts)


def render_html(report: dict) -> str:
    """Render a single self-contained HTML page with no scripts."""
    unknown_count = sum(1 for item in report["issues"]["items"] if item["kind"] == "unknown_values")
    warning_banner = ""
    if unknown_count:
        warning_banner = (
            '<div class="unknown-banner"><h1>UNKNOWN DATA WITH VALUES</h1>'
            f"<p>{unknown_count} unknown table or column finding(s) hold values. They are listed first among the findings; "
            "the plan will match what Strata knows by exact name, and the rest is written to not_carried.</p></div>"
        )
    status_class = _esc(report["status"])
    verify_errors = sum(1 for item in report["verify"]["results"] if item["severity"] == "error")
    return (
        "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        "<title>Odoo import report</title><style>"
        "body{font:15px system-ui,sans-serif;margin:2rem auto;max-width:1200px;padding:0 1rem;color:#17202a}"
        "h1,h2{color:#1f4e79}table{border-collapse:collapse;width:100%;margin:.6rem 0 1.2rem}"
        "th,td{border:1px solid #d8dee6;padding:.35rem .5rem;text-align:left;vertical-align:top}"
        "th{background:#f1f5f9}.num{text-align:right}.bar{display:flex;height:1rem;min-width:120px;background:#e6ebf1;border-radius:4px;overflow:hidden}"
        ".bar .carried{background:#2e8b57}.bar .left{background:#d97706}"
        ".unknown-banner{background:#fff3cd;border:4px solid #b45309;padding:1rem 1.4rem;margin:1rem 0;color:#5c2d00}"
        ".unknown-banner h1{color:#8a2c00;margin:0 0 .4rem;font-size:2rem;letter-spacing:.04em}"
        ".status{padding:.6rem 1rem;border-radius:5px;font-weight:700;display:inline-block}"
        ".status.ok{background:#d1fae5}.status.warnings{background:#fef3c7}.status.errors{background:#fee2e2}"
        "tr.error{background:#fff1f1}tr.warning{background:#fffaf0}small{color:#52606d}"
        "details{margin:.5rem 0}summary{cursor:pointer;font-weight:600;color:#1f4e79}"
        "@media print{body{margin:0}details{break-inside:avoid}}"
        "</style></head><body>"
        f"<h1>Odoo 18 import — {_esc(report['command'])}</h1>"
        f"<p class=\"status {status_class}\">Status: {_esc(report['status'])} · exit { _esc(report['exit_code']) }</p>"
        f"{warning_banner}"
        "<p><strong>Backup:</strong> "
        f"{_esc(report['backup']['name'])} · version {_esc(report['backup']['version'])} · SHA-256 "
        f"<code>{_esc(report['backup']['sha256'])}</code></p>"
        f"<p>Errors: <strong>{report['issues']['errors'] + verify_errors}</strong> · Warnings: "
        f"<strong>{report['issues']['warnings']}</strong> · Notices: {report['issues']['notices']} · "
        f"Skipped SQL statements: {report['backup']['skipped_statements']}</p>"
        "<h2>What is on the server</h2>"
        f"{_render_overview(report)}"
        "<h2>Verification</h2>"
        f"{_render_verify(report)}"
        "<h2>Findings</h2>"
        f"<details><summary>{len(report['issues']['items'])} findings</summary>{_render_issues(report)}</details>"
        "<h2>Tables: carried against left out</h2>"
        f"{_render_tables(report)}"
        "<h2>Plan</h2>"
        f"{_render_plan(report)}"
        "<h2>Upload</h2>"
        f"{_render_upload(report)}"
        "<h2>Files</h2>"
        f"{_render_files(report)}"
        "<h2>Links and parent loops</h2>"
        f"{_render_links(report)}"
        "<h2>Every column and its group</h2>"
        f"{_render_columns(report)}"
        "</body></html>"
    )


def write_reports(connection: sqlite3.Connection, work: str, command: str, exit_code: int | None = None) -> dict:
    """Atomically write report.json and report.html for the current state."""
    report = build_report(connection, command, exit_code)
    set_meta(connection, "last_command", command)
    set_meta(connection, "last_exit_code", str(report["exit_code"]))
    connection.commit()
    os.makedirs(work, exist_ok=True)
    json_path = os.path.join(work, "report.json")
    html_path = os.path.join(work, "report.html")
    temp_json = json_path + ".tmp"
    temp_html = html_path + ".tmp"
    with open(temp_json, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(json.dumps(report, ensure_ascii=False, indent=2))
    with open(temp_html, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(render_html(report))
    os.replace(temp_json, json_path)
    os.replace(temp_html, html_path)
    return report
