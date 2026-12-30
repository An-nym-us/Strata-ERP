"""Plan tag/company relation writes and attachment targets after carried rows exist.

These helpers keep the static table/row planner small and make it explicit that relation and file
work only targets rows which are actually part of the carried upload.
"""

from __future__ import annotations

import json
import re
import sqlite3

from .plan import PlanContext
from .staging import add_issue
from .values import parse_link_id


def _plan_relation_links(ctx: PlanContext) -> None:
    connection = ctx.connection
    _plan_partner_tags(ctx)
    _plan_user_companies(ctx)


def _column_names_of(connection: sqlite3.Connection, table: str) -> set[str]:
    return {row[0] for row in connection.execute(
        "SELECT column_name FROM dump_columns WHERE table_name=?", (table,)
    )}


def _plan_partner_tags(ctx: PlanContext) -> None:
    connection = ctx.connection
    rel = "res_partner_res_partner_category_rel"
    if not connection.execute("SELECT 1 FROM dump_tables WHERE name=?", (rel,)).fetchone():
        return
    cols = _column_names_of(connection, rel)
    partner_col = next((name for name in ("partner_id", "res_partner_id") if name in cols), "")
    category_col = next((name for name in ("category_id", "res_partner_category_id") if name in cols), "")
    if not partner_col or not category_col:
        add_issue(connection, "warning", "relation_columns_missing",
                  f"'{rel}' lacks a partner_id or category_id column; tag links are left out.", rel)
        return
    for odoo_id, data_json in connection.execute(
        "SELECT odoo_id,data_json FROM staged_rows WHERE table_name=? ORDER BY row_no", (rel,)
    ):
        values = json.loads(data_json)
        partner_id = parse_link_id(values.get(partner_col))
        category_id = parse_link_id(values.get(category_col))
        if not partner_id or partner_id == -1 or not category_id or category_id == -1:
            continue
        source_exists = connection.execute(
            "SELECT 1 FROM upload_rows WHERE table_name='res_partner' AND odoo_id=?", (partner_id,)
        ).fetchone() is not None
        target_exists = connection.execute(
            "SELECT 1 FROM upload_rows WHERE table_name='res_partner_category' AND odoo_id=?", (category_id,)
        ).fetchone() is not None
        if source_exists and target_exists:
            connection.execute(
                "INSERT OR IGNORE INTO relation_links(rel_table,source_table,source_id,source_column,target_table,"
                "target_id,target_column,target_model,target_field,mode,state) VALUES(?,?,?,?,?,?,?,?,?,?,?)",
                (rel, "res_partner", partner_id, partner_col, "res_partner_category", category_id,
                 category_col, "res.partner", "tag_ids", "add", "pending"),
            )
        else:
            add_issue(connection, "warning", "relation_left_out",
                      f"{rel}#{odoo_id} tag link is left out because its contact or tag is not carried.",
                      rel, odoo_id)


def _plan_user_companies(ctx: PlanContext) -> None:
    connection = ctx.connection
    rel = "res_company_users_rel"
    if not connection.execute("SELECT 1 FROM dump_tables WHERE name=?", (rel,)).fetchone():
        return
    cols = _column_names_of(connection, rel)
    user_col = next((name for name in ("user_id", "uid") if name in cols), "")
    company_col = next((name for name in ("cid", "company_id") if name in cols), "")
    if not user_col or not company_col:
        add_issue(connection, "warning", "relation_columns_missing",
                  f"'{rel}' lacks a user or company column; extra company memberships are left out.", rel)
        return
    for odoo_id, data_json in connection.execute(
        "SELECT odoo_id,data_json FROM staged_rows WHERE table_name=? ORDER BY row_no", (rel,)
    ):
        values = json.loads(data_json)
        user_id = parse_link_id(values.get(user_col))
        company_id = parse_link_id(values.get(company_col))
        if not user_id or user_id == -1 or not company_id or company_id == -1:
            continue
        source_exists = connection.execute(
            "SELECT 1 FROM upload_rows WHERE table_name='res_users' AND odoo_id=?", (user_id,)
        ).fetchone() is not None
        target_exists = connection.execute(
            "SELECT 1 FROM matched_records WHERE table_name='res_company' AND odoo_id=?", (company_id,)
        ).fetchone() is not None
        if source_exists and target_exists:
            connection.execute(
                "INSERT OR IGNORE INTO relation_links(rel_table,source_table,source_id,source_column,target_table,"
                "target_id,target_column,target_model,target_field,mode,state) VALUES(?,?,?,?,?,?,?,?,?,?,?)",
                (rel, "res_users", user_id, user_col, "res_company", company_id,
                 company_col, "res.users", "company_ids", "add", "pending"),
            )
        else:
            add_issue(connection, "warning", "relation_left_out",
                      f"{rel}#{odoo_id} company membership is left out because its user or company is not carried.",
                      rel, odoo_id)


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


def _variants_by_template(connection: sqlite3.Connection) -> dict[int, list[int]]:
    """Which products that go along come from which template."""
    variants: dict[int, list[int]] = {}
    for variant_id, data_json in connection.execute(
        "SELECT s.odoo_id,s.data_json FROM staged_rows s JOIN upload_rows u "
        "ON u.table_name='product_product' AND u.odoo_id=s.odoo_id "
        "WHERE s.table_name='product_product' ORDER BY s.odoo_id"
    ):
        template_id = parse_link_id(json.loads(data_json).get("product_tmpl_id"))
        if template_id:
            variants.setdefault(template_id, []).append(variant_id)
    return variants


def _plan_attachment_targets(ctx: PlanContext) -> None:
    connection = ctx.connection
    variants = _variants_by_template(connection)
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
