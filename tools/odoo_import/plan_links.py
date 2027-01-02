"""Plan the links and attachment targets that are written after the carried rows exist.

These helpers keep the static table/row planner small and make it explicit that relation and file
work only targets rows which are actually part of the carried upload.
"""

from __future__ import annotations

import json
import re
import sqlite3

from .business import RELATIONS
from .mapping import TABLES
from .plan import MORE, PlanContext, _store_plan_table
from .rules import FieldRule, RelationRule
from .staging import add_issue
from .values import parse_link_id


def _plan_relation_links(ctx: PlanContext) -> None:
    """The links written once all records are there: those of whole tables, and those that may go in a circle."""
    there = {row[0] for row in ctx.connection.execute("SELECT name FROM dump_tables")}
    for rule in RELATIONS:
        if rule.table in there:
            _plan_relation(ctx, rule)
    for rule in TABLES.values():
        if _is_carried(ctx, rule.table):
            for item in rule.fields:
                if (item.late or item.keep_empty) and ctx.field_info(str(rule.target_model), item.target):
                    _plan_single_links(ctx, rule.table, str(rule.target_model), item)
    for table, model, source, target, target_table in ctx.connection.execute(
        "SELECT f.table_name,t.target_model,f.source_column,f.target_field,f.target_table FROM plan_fields f "
        "JOIN plan_tables t ON t.table_name=f.table_name WHERE f.transform='late'"  # plan_order.py
    ).fetchall():
        _plan_single_links(ctx, table, model, FieldRule(source, target, "many2one", target_table=target_table, late=True))


def _is_carried(ctx: PlanContext, table: str) -> bool:
    return ctx.connection.execute(
        "SELECT 1 FROM plan_tables WHERE table_name=? AND status IN ('carried','matched_only')", (table,)
    ).fetchone() is not None


def _is_new(ctx: PlanContext, table: str, odoo_id: int) -> bool:
    """Whether this import makes the record: what the server had, or makes by itself, keeps the links it has."""
    return ctx.connection.execute(
        "SELECT 1 FROM upload_rows WHERE table_name=? AND odoo_id=? AND existing_server_id IS NULL "
        "AND NOT EXISTS (SELECT 1 FROM twins t WHERE t.table_name=upload_rows.table_name AND t.odoo_id=upload_rows.odoo_id)",
        (table, odoo_id),
    ).fetchone() is not None


def _add_link(
    ctx: PlanContext, rel: str, source: tuple[str, int, str], target: tuple[str, int, str], field: tuple[str, str], mode: str
) -> None:
    ctx.connection.execute(
        "INSERT OR IGNORE INTO relation_links(rel_table,source_table,source_id,source_column,target_table,"
        "target_id,target_column,target_model,target_field,mode,state) VALUES(?,?,?,?,?,?,?,?,?,?,'pending')",
        (rel, *source, *target, *field, mode),
    )


def _plan_relation(ctx: PlanContext, rule: RelationRule) -> None:
    connection = ctx.connection
    # A link of a whole product is one of each of its variants.
    of_template = rule.source_table == "product_template"
    table = "product_product" if of_template else rule.source_table
    model = ctx.target_model_of(table)
    info = ctx.field_info(model, rule.field) if _is_carried(ctx, table) and _is_carried(ctx, rule.target_table) else None
    if info is None or info.get("readonly"):
        reason = f"Its links go into '{model}.{rule.field}', and the records of one side are not carried or have no such field."
        _store_plan_table(connection, rule.table, "left_out", "", reason, 900, "left_out", "")
        return
    names = {row[0] for row in connection.execute("SELECT column_name FROM dump_columns WHERE table_name=?", (rule.table,))}
    source_column = next((name for name in rule.source_columns if name in names), "")
    target_column = next((name for name in rule.target_columns if name in names), "")
    if not source_column or not target_column:
        add_issue(connection, "warning", "relation_columns_missing",
                  f"'{rule.table}' lacks the column of one of its two sides; its links are left out.", rule.table)
        return
    left_out = 0
    for (data_json,) in connection.execute(
        "SELECT data_json FROM staged_rows WHERE table_name=? ORDER BY row_no", (rule.table,)
    ).fetchall():
        values = json.loads(data_json)
        source_id, target_id = parse_link_id(values.get(source_column)), parse_link_id(values.get(target_column))
        if not source_id or source_id < 0 or not target_id or target_id < 0:
            continue
        sources = ctx.variants().get(source_id, []) if of_template else [source_id]
        new = [one for one in sources if _is_new(ctx, table, one)]
        if not new or not ctx.resolve_link_target(rule.target_table, target_id):
            left_out += 1
            continue
        for one in new:
            _add_link(ctx, rule.table, (table, one, source_column), (rule.target_table, target_id, target_column), (model, rule.field), "many")
    if left_out:
        add_issue(connection, "warning", "relation_left_out",
                  f"{left_out} link(s) of '{rule.table}' are left out: a record of one side is not carried, or was on the server before.",
                  rule.table)


def _plan_single_links(ctx: PlanContext, source_table: str, model: str, item: FieldRule) -> None:
    """Links to one record that wait until it is there (`late`), and those that are empty on purpose (`keep_empty`)."""
    tables = [source_table] + ([source_table + MORE] if _is_carried(ctx, source_table + MORE) else [])
    for table in tables:
        for number, data_json in ctx.connection.execute(
            "SELECT u.odoo_id,s.data_json FROM upload_rows u JOIN staged_rows s ON s.table_name=? AND s.row_no=u.row_no "
            "WHERE u.table_name=? ORDER BY u.odoo_id", (source_table, table),
        ).fetchall():
            target_id = parse_link_id(json.loads(data_json).get(item.source))
            there = bool(target_id) and ctx.resolve_link_target(str(item.target_table), target_id)
            if not _is_new(ctx, table, number) or (item.keep_empty and there):
                continue
            field = (model, item.target)
            if item.keep_empty:
                _add_link(ctx, f"{source_table}.{item.source}", (table, number, item.source), ("", 0, ""), field, "none")
            elif there:
                _add_link(ctx, f"{source_table}.{item.source}", (table, number, item.source), (str(item.target_table), target_id, "id"), field, "one")


# Odoo keeps smaller copies of every picture; Strata makes its own.
_SMALLER_PICTURE = re.compile(r"^image(_variant)?_(1024|512|256|128)$")


def _file_field(detail: dict, asked: str) -> tuple[str, str] | None:
    """The field a file goes to: the one it filled in Odoo (`asked`), or the attachments where it filled none."""
    preferred = {"image_variant_1920": "image_1920"}.get(asked, asked) or "attachment_ids"
    fields = {item.get("name"): item for item in detail.get("fields") or [] if isinstance(item, dict)}
    preferred_field = fields.get(preferred)
    if preferred_field and preferred_field.get("file"):
        count = "add" if preferred_field.get("file") == "files" or preferred_field.get("type") == "many2many" else "single"
        return preferred, count
    return None


def _find_archive_file(connection: sqlite3.Connection, store_fname: str) -> str:
    relative = store_fname.lstrip("/")
    row = connection.execute(
        "SELECT entry_name FROM archive_files WHERE relative_name=? ORDER BY entry_name", (relative,)
    ).fetchone()
    if row:
        return str(row[0])
    base = relative.rsplit("/", 1)[-1]
    rows = connection.execute(
        "SELECT entry_name FROM archive_files WHERE base_name=? ORDER BY entry_name", (base,)
    ).fetchall()
    return str(rows[0][0]) if len(rows) == 1 else ""


def _add_attachment_target(
    connection: sqlite3.Connection,
    attachment: dict,
    seq: int,
    target_table: str,
    target_odoo_id: int | None,
    target_model: str,
    target_field: str,
    mode: str,
    zip_entry: str,
) -> None:
    connection.execute(
        "INSERT OR REPLACE INTO attachment_targets(attachment_id,seq,target_table,target_odoo_id,target_model,"
        "target_field,mode,state,attachment_name,attachment_sha256,attachment_size,zip_entry,error) "
        "VALUES(?,?,?,?,?,?,?,'pending',?,?,?,?,'')",
        (
            attachment["id"],
            seq,
            target_table,
            target_odoo_id,
            target_model,
            target_field,
            mode,
            attachment["name"],
            attachment["sha256"],
            attachment["size"],
            zip_entry,
        ),
    )


def _plan_attachment_targets(ctx: PlanContext) -> None:
    connection = ctx.connection
    variants = ctx.variants()
    attachment_rows = [
        {
            "id": row[0],
            "name": row[1],
            "res_model": row[2],
            "res_field": row[3],
            "res_id": row[4],
            "store_fname": row[5],
            "status": row[6],
            "reason": row[7],
        }
        for row in connection.execute(
            # A variant's own picture comes before the one it shares with its template.
            "SELECT id,name,res_model,res_field,res_id,store_fname,status,reason FROM attachments "
            "ORDER BY res_model='product.template', id"
        )
    ]
    single_used: dict[tuple[str, int, str], int] = {}
    smaller = 0
    for attachment in attachment_rows:
        seq = 0
        name = attachment["name"] or "file"
        store = attachment["store_fname"]
        if attachment["status"] != "ok":
            seq += 1
            connection.execute(
                "INSERT OR REPLACE INTO attachment_targets(attachment_id,seq,target_table,target_odoo_id,target_model,"
                "target_field,mode,state,attachment_name,attachment_sha256,attachment_size,zip_entry,error) "
                "VALUES(?,?,?,?,?,?,?,'left_out',?,?,?,?,?)",
                (attachment["id"], seq, attachment["res_model"].replace(".", "_"), attachment["res_id"], "", "",
                 "", name, "", 0, "", f"attachment is not usable: {attachment['reason'] or attachment['status']}"),
            )
            continue
        zip_entry = _find_archive_file(connection, store)
        archive = connection.execute(
            "SELECT sha256,size FROM archive_files WHERE entry_name=?", (zip_entry,)
        ).fetchone() if zip_entry else None
        sha256 = str(archive[0]) if archive else ""
        size = int(archive[1]) if archive else 0
        targets: list[tuple[str, int, str, str, str]] = []
        res_model = attachment["res_model"]
        res_id = attachment["res_id"]
        if _SMALLER_PICTURE.match(attachment["res_field"]):
            smaller += 1
            connection.execute(
                "INSERT OR REPLACE INTO attachment_targets(attachment_id,seq,target_table,target_odoo_id,target_model,"
                "target_field,mode,state,attachment_name,attachment_sha256,attachment_size,zip_entry,error) "
                "VALUES(?,1,?,?,'','','','left_out',?,?,?,?,'a smaller copy of a picture; the server makes its own')",
                (attachment["id"], res_model.replace(".", "_"), res_id, name, sha256, size, zip_entry),
            )
            continue
        if res_model == "product.template" and res_id is not None:
            detail = ctx.detail("product.product")
            chosen = _file_field(detail, attachment["res_field"]) if detail else None
            if chosen:
                for variant_id in variants.get(res_id, []):
                    targets.append(("product_product", variant_id, "product.product", chosen[0], chosen[1]))
        else:
            source_table = res_model.replace(".", "_")
            target = connection.execute(
                "SELECT target_model FROM plan_tables WHERE table_name=?", (source_table,)
            ).fetchone()
            if target and res_id is not None:
                carried = connection.execute(
                    "SELECT 1 FROM upload_rows WHERE table_name=? AND odoo_id=?", (source_table, res_id)
                ).fetchone()
                target_model = str(target[0])
                detail = ctx.detail(target_model)
                if carried and detail:
                    chosen = _file_field(detail, attachment["res_field"])
                    if chosen:
                        targets.append((source_table, res_id, target_model, chosen[0], chosen[1]))
        if not targets:
            seq += 1
            reason = "its record is left out or not matched" if res_model else "attachment is not on a record"
            if res_model and res_id is not None:
                detail = ctx.detail((connection.execute(
                    "SELECT target_model FROM plan_tables WHERE table_name=?", (res_model.replace(".", "_"),)
                ).fetchone() or [""])[0] or "")
            else:
                detail = None
            if res_model == "product.template":
                reason = "no carried product variant has a single image field for this attachment"
            elif detail is not None and res_id is not None:
                reason = "the target Strata model has no matching file field"
            connection.execute(
                "INSERT OR REPLACE INTO attachment_targets(attachment_id,seq,target_table,target_odoo_id,target_model,"
                "target_field,mode,state,attachment_name,attachment_sha256,attachment_size,zip_entry,error) "
                "VALUES(?,?,?,?,?,?,?,'left_out',?,?,?,?,?)",
                (attachment["id"], seq, res_model.replace(".", "_"), res_id, "", "", "", name, sha256, size,
                 zip_entry, reason),
            )
            add_issue(connection, "warning", "file_not_attached",
                      f"attachment #{attachment['id']} ('{name}') is left out: {reason}", "ir_attachment",
                      attachment["id"], "name")
            continue
        for target in targets:
            source_table, target_odoo_id, target_model, target_field, mode = target
            seq += 1
            key = (target_model, target_odoo_id, target_field)
            if mode == "single":
                if key in single_used:
                    connection.execute(
                        "INSERT OR REPLACE INTO attachment_targets(attachment_id,seq,target_table,target_odoo_id,target_model,"
                        "target_field,mode,state,attachment_name,attachment_sha256,attachment_size,zip_entry,error) "
                        "VALUES(?,?,?,?,?,?,?,'left_out',?,?,?,?,?)",
                        (attachment["id"], seq, source_table, target_odoo_id, target_model, target_field, mode,
                         name, sha256, size, zip_entry,
                         "another attachment already fills this single-file field"),
                    )
                    add_issue(connection, "warning", "file_not_attached",
                              f"attachment #{attachment['id']} is left out: another attachment already fills "
                              f"{target_model}#{target_odoo_id}.{target_field}", "ir_attachment", attachment["id"])
                    continue
                single_used[key] = attachment["id"]
            _add_attachment_target(
                connection, {"id": attachment["id"], "name": name, "sha256": sha256, "size": size},
                seq, source_table, target_odoo_id, target_model, target_field, mode, zip_entry,
            )
    if smaller:
        add_issue(connection, "notice", "smaller_pictures",
                  f"{smaller} smaller copies of pictures are not carried: the server makes its own.", "ir_attachment")
