"""Ask a running Strata what it has, make the per-table/per-column plan, and build upload rows."""

from __future__ import annotations

import getpass
import json
import os
import sqlite3

from .adapt import adapted_rows, purchase_units, variants_by_template
from .checks import Metadata, _safe_int
from .errors import OperationError
from .mapping import (
    COMPUTED_HELPERS,
    TABLES,
    is_secret_table,
    left_out_reason,
    standard_rule,
)
from .plan_match import NO_NAMES, match_business, read_shipped_names
from .plan_order import order_plan_tables
from .rules import FieldRule, FieldSpec, TableRule
from .server import ServerError, StrataClient
from .staging import (
    add_issue,
    dumps,
    get_meta,
    open_staging,
    set_meta,
)
from .values import (
    PreparedValue,
    decode_translated,
    inverse_cell,
    parse_link_id,
    prepare_value,
)

STATIC_DEFAULTS: dict[str, dict[str, str]] = {
    "res.partner": {"type": "contact", "active": "true", "kind": "person"},
    "res.currency": {"rounding": "0.01", "active": "true", "position": "after"},
    "res.currency.rate": {},
    "res.partner.tag": {},
    "res.users": {"active": "false", "share": "false"},
    "uom.category": {"kind": "other"},
    "uom.uom": {"active": "true", "rounding": "0.01"},
    "product.category": {},
    "product.product": {
        "active": "true",
        "sale_ok": "true",
        "purchase_ok": "true",
        "list_price": "1.0",
        "weight": "0.0",
        "volume": "0.0",
    },
}

MORE = " (further variants)"  # beside a table of which one row became several
MOST_PRODUCTS = 1_000_000_000  # a number no product reaches: with it a row and a product make one number of their own

PER_COMPANY = "Odoo keeps one value for each company here, and the first version carries none of them; saved in not_carried."

_SERVER_TO_SOURCE_TYPE = {
    "char": {"text", "json"},
    "text": {"text", "json"},
    "html": {"text", "json"},
    "selection": {"text"},
    "boolean": {"boolean"},
    "integer": {"integer"},
    "float": {"number", "integer"},
    "monetary": {"number", "integer", "money"},
    "date": {"date", "text"},
    "datetime": {"datetime", "text"},
    "json": {"json", "text"},
}


def api_key_for_command(api_key: str | None = None) -> str:
    """Take the key from the argument kept in memory, the environment, or a hidden prompt."""
    if api_key:
        return api_key
    environment = os.environ.get("STRATA_API_KEY", "")
    if environment:
        return environment
    key = getpass.getpass("Strata API key (not shown, not saved): ")
    if not key:
        raise OperationError("no Strata API key was given; set STRATA_API_KEY or type it at the hidden prompt")
    return key


def _field_spec(field_info: dict) -> FieldSpec:
    choices_raw = field_info.get("selection") or []
    choices = tuple(
        str(item.get("value"))
        for item in choices_raw
        if isinstance(item, dict) and item.get("value") is not None
    )
    return FieldSpec(
        type=str(field_info.get("type") or "char"),
        required=bool(field_info.get("required")),
        size=field_info.get("size"),
        digits=field_info.get("digits"),
        choices=choices or None,
    )


def _default_cell(value: object, spec: FieldSpec) -> str | None:
    if value is None:
        return None
    if spec.type == "boolean":
        return "true" if bool(value) else "false"
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, (int, float)):
        return str(value)
    return str(value)


def _relation_id(value: object) -> int | None:
    if isinstance(value, dict):
        identifier = value.get("id")
        return identifier if isinstance(identifier, int) else _safe_int(identifier)
    if isinstance(value, int):
        return value
    return _safe_int(value)


class PlanContext:
    """All state needed while planning one backup against one server."""

    def __init__(
        self,
        connection: sqlite3.Connection,
        client: StrataClient,
        company_name: str = "",
        progress=None,
    ) -> None:
        self.connection = connection
        self.client = client
        self.company_name = company_name.strip()
        self.progress = progress or (lambda _message: None)
        self.metadata = Metadata.load(connection)
        self.info = client.server_info()
        self.model_summaries = client.models()
        self.model_names = {
            str(item.get("model")) for item in self.model_summaries if item.get("model")
        }
        self._details: dict[str, dict | None] = {}
        self._field_specs: dict[tuple[str, str], FieldSpec] = {}
        self.other_translations: dict[tuple[str, str], int] = {}
        self.built_tables: set[str] = set()
        self._variants: dict[int, list[int]] | None = None
        self._purchase_units: dict[int, object] | None = None
        staged = {row[0] for row in connection.execute("SELECT name FROM dump_tables")}
        self.shipped_names = read_shipped_names(self, [rule for rule in TABLES.values() if rule.shipped and rule.table in staged])

    def variants(self) -> dict[int, list[int]]:
        """The products of each template; asked for once the products are planned."""
        if self._variants is None:
            self._variants = variants_by_template(self.connection)
        return self._variants

    def purchase_units(self) -> dict[int, object]:
        if self._purchase_units is None:
            self._purchase_units = purchase_units(self.connection)
        return self._purchase_units

    def detail(self, model: str) -> dict | None:
        if model in self._details:
            return self._details[model]
        result: dict | None = None
        if model in self.model_names:
            try:
                result = self.client.model(model)
            except ServerError as error:
                if error.status not in (403, 404):
                    raise
                result = None
        self._details[model] = result
        return result

    def field_info(self, model: str, name: str) -> dict | None:
        detail = self.detail(model)
        if not detail:
            return None
        for item in detail.get("fields") or []:
            if isinstance(item, dict) and item.get("name") == name:
                return item
        return None

    def spec(self, model: str, name: str) -> FieldSpec | None:
        key = (model, name)
        if key not in self._field_specs:
            info = self.field_info(model, name)
            if info is None:
                return None
            self._field_specs[key] = _field_spec(info)
        return self._field_specs[key]

    def default_for(self, model: str, name: str) -> str | None:
        info = self.field_info(model, name)
        if info is None:
            return None
        spec = self.spec(model, name)
        if spec is None:
            return None
        if "default" in info and info["default"] is not None:
            cell = _default_cell(info["default"], spec)
            if cell is not None:
                return cell
        return STATIC_DEFAULTS.get(model, {}).get(name)

    def can_write(self, model: str) -> bool:
        detail = self.detail(model)
        if detail is None:
            return False
        may = detail.get("may")
        if isinstance(may, dict) and ("create" in may or "write" in may):
            return bool(may.get("create") or may.get("write"))
        return True

    def model_for_table(self, table: str) -> str:
        for model in (self.metadata.model_by_table.get(table) or {}).get("model", ""), table, table.replace("_", "."):
            if isinstance(model, str) and model and model in self.model_names:
                return model
        return ""

    def target_model_of(self, table: str) -> str:
        """The Strata model the records of a table go to."""
        rule = standard_rule(table)
        return (rule.target_model or "") if rule else self.model_for_table(table)

    def resolve_link_target(self, target_table: str, odoo_id: int) -> bool:
        """Whether a link can point at a planned carried row or a matched existing record."""
        plan_row = self.connection.execute(
            "SELECT status FROM plan_tables WHERE table_name=?", (target_table,)
        ).fetchone()
        if plan_row is None:
            return False
        if plan_row[0] == "matched_only":
            return self.connection.execute(
                "SELECT 1 FROM matched_records WHERE table_name=? AND odoo_id=?",
                (target_table, odoo_id),
            ).fetchone() is not None
        if plan_row[0] == "carried":
            exists = self.connection.execute(
                "SELECT 1 FROM staged_rows WHERE table_name=? AND odoo_id=?", (target_table, odoo_id)
            ).fetchone()
            if exists is None:
                return False
            if self.connection.execute(
                "SELECT 1 FROM loop_nodes WHERE table_name=? AND odoo_id=?", (target_table, odoo_id)
            ).fetchone():
                return False
            own = self.connection.execute(
                "SELECT 1 FROM upload_rows WHERE table_name=? AND odoo_id=?", (target_table, odoo_id)
            ).fetchone()
            if own is not None:
                return True
            if target_table in self.built_tables:
                return False
            return True
        return False


def _dump_column_info(connection: sqlite3.Connection, table: str, column: str) -> dict | None:
    row = connection.execute(
        "SELECT column_name,sql_type,data_type,group_name,was_unknown,secret FROM dump_columns "
        "WHERE table_name=? AND column_name=?",
        (table, column),
    ).fetchone()
    if row is None:
        return None
    return {
        "name": row[0],
        "sql_type": row[1],
        "data_type": row[2],
        "group_name": row[3],
        "was_unknown": bool(row[4]),
        "secret": bool(row[5]),
    }


def _column_group_update(
    connection: sqlite3.Connection, table: str, column: str, group: str, reason: str
) -> None:
    connection.execute(
        "UPDATE dump_columns SET group_name=?,reason=? WHERE table_name=? AND column_name=?",
        (group, reason, table, column),
    )


def _store_plan_table(
    connection: sqlite3.Connection,
    table: str,
    status: str,
    target_model: str,
    reason: str,
    order_no: int,
    mode: str,
    special: str,
) -> None:
    connection.execute(
        "INSERT OR REPLACE INTO plan_tables(table_name,status,target_model,reason,order_no,mode,special) "
        "VALUES(?,?,?,?,?,?,?)",
        (table, status, target_model, reason, order_no, mode, special),
    )
    connection.execute(
        "UPDATE dump_tables SET status=?,target_model=?,reason=? WHERE name=?",
        (status, target_model, reason, table),
    )
    if status == "left_out":
        connection.execute(
            "UPDATE dump_columns SET group_name='left_out',reason=? WHERE table_name=? AND secret=0",
            (reason, table),
        )


def _source_fits(column: dict, server_field: dict, metadata: Metadata, table: str) -> bool:
    server_type = str(server_field.get("type") or "")
    if server_type in ("binary", "one2many", "many2many"):
        return False
    record = metadata.field_by_key.get((table, column["name"]))
    if record is not None:
        oddo_type = str(record.get("ttype") or "")
        mapping = {
            "char": {"char", "text"},
            "text": {"text", "char"},
            "html": {"html", "text"},
            "selection": {"selection", "char"},
            "boolean": {"boolean"},
            "integer": {"integer"},
            "float": {"float", "monetary"},
            "monetary": {"float", "monetary"},
            "date": {"date"},
            "datetime": {"datetime"},
            "json": {"json"},
            "many2one": {"many2one"},
        }
        if oddo_type in mapping:
            return server_type in mapping[oddo_type]
        return server_type == oddo_type
    data_type = column["data_type"]
    if server_type in ("char", "text", "html"):
        return data_type in ("text", "json")
    if server_type == "selection":
        return data_type == "text"
    if server_type == "boolean":
        return data_type == "boolean"
    if server_type == "integer":
        return data_type == "integer"
    if server_type in ("float", "monetary"):
        return data_type in ("number", "integer", "money")
    if server_type == "date":
        return data_type in ("date", "text")
    if server_type == "datetime":
        return data_type in ("datetime", "text")
    if server_type == "json":
        return data_type in ("json", "text")
    return False


def _base_rule_to_plan(ctx: PlanContext, table: str, rule: TableRule) -> tuple[bool, str]:
    """Apply a static carried/matched rule; return (kept, failure reason)."""
    connection = ctx.connection
    detail = ctx.detail(rule.target_model or "")
    if detail is None:
        reason = f"Strata does not expose model '{rule.target_model}' to this API key (or it is not installed)."
        _store_plan_table(connection, table, "left_out", rule.target_model or "", reason, rule.order, "left_out", rule.special)
        return False, reason
    if rule.mode == "matched_only":
        if rule.match_target_field and ctx.field_info(rule.target_model or "", rule.match_target_field) is None:
            reason = f"Strata's '{rule.target_model}' has no '{rule.match_target_field}' field to match on."
            _store_plan_table(connection, table, "left_out", rule.target_model or "", reason, rule.order, "left_out", rule.special)
            return False, reason
        _store_plan_table(connection, table, "matched_only", rule.target_model or "", rule.reason, rule.order, "matched_only", rule.special)
        return True, ""
    refused = "" if ctx.can_write(rule.target_model or "") else f"this API key's user may not create or change '{rule.target_model}' records."
    if refused or (rule.shipped and ctx.shipped_names is None):
        reason = refused or NO_NAMES
        _store_plan_table(connection, table, "left_out", rule.target_model or "", reason, rule.order, "left_out", rule.special)
        return False, reason
    _store_plan_table(connection, table, "carried", rule.target_model or "", "", rule.order, "carried", rule.special)
    if rule.special in ("product_variant", "product_template"):
        return True, ""
    chosen_targets: set[str] = set()
    failure = ""
    for item in rule.fields:
        if item.late:
            _column_group_update(connection, table, item.source, "carried", "")  # plan_links.py
            continue
        column = _dump_column_info(connection, table, item.source)
        if column is None and item.made:
            column = {"data_type": "integer" if item.target_table else "number"}
        if column is None:
            if item.required:
                failure = f"source column '{item.source}' is missing; the rows that need '{item.target}' cannot be carried."
                break
            continue
        server_field = ctx.field_info(rule.target_model or "", item.target)
        if server_field is None:
            if item.required:
                failure = f"Strata's '{rule.target_model}' has no field '{item.target}' needed by '{item.source}'."
                break
            _column_group_update(connection, table, item.source, "left_out",
                                 f"Strata's '{rule.target_model}' has no field '{item.target}'.")
            continue
        if server_field.get("readonly"):
            if item.required:
                failure = f"Strata's '{rule.target_model}.{item.target}' is read-only and cannot take '{item.source}'."
                break
            _column_group_update(connection, table, item.source, "left_out",
                                 f"Strata's '{rule.target_model}.{item.target}' is read-only.")
            continue
        if ctx.metadata.is_per_company(table, item.source) and not item.required:
            _column_group_update(connection, table, item.source, "left_out", PER_COMPANY)
            continue
        spec = _field_spec(server_field)
        if item.kind in ("many2one", "many2many"):
            if spec.type not in ("many2one", "many2many"):
                if item.required:
                    failure = f"Strata's '{rule.target_model}.{item.target}' is not a link field."
                    break
                _column_group_update(connection, table, item.source, "left_out",
                                     f"Strata's '{rule.target_model}.{item.target}' is not a link field.")
                continue
        elif item.target in chosen_targets:
            _column_group_update(connection, table, item.source, "left_out",
                                 f"Equivalent to another column already mapped to '{item.target}'.")
            continue
        elif spec.type in ("binary", "one2many"):
            if item.required:
                failure = f"Strata's '{rule.target_model}.{item.target}' cannot be set by this import."
                break
            _column_group_update(connection, table, item.source, "left_out",
                                 f"Strata's '{rule.target_model}.{item.target}' cannot be set by this import.")
            continue
        chosen_targets.add(item.target)
        transform = ""
        if item.special == "bool_to_kind":
            transform = "bool_to_kind"
        elif item.special == "force_false":
            transform = "force_false"
        elif item.special == "inverse":
            transform = "inverse"
        elif item.translated or column["data_type"] == "json":
            transform = "translated"
        connection.execute(
            "INSERT INTO plan_fields(table_name,source_column,target_field,target_model,kind,target_table,transform,"
            "max_size,digits,choices_json,required,selected) VALUES(?,?,?,?,?,?,?,?,?,?,?,?)",
            (
                table,
                item.source,
                item.target,
                rule.target_model or "",
                item.kind,
                item.target_table or "",
                transform,
                spec.size,
                spec.digits,
                json.dumps(spec.choices) if spec.choices else "",
                1 if (item.required or spec.required) else 0,
                1,
            ),
        )
        _column_group_update(connection, table, item.source, "carried", "")
    if failure:
        connection.execute("DELETE FROM plan_fields WHERE table_name=?", (table,))
        _store_plan_table(connection, table, "left_out", rule.target_model or "", failure, rule.order, "left_out", rule.special)
        return False, failure
    _add_dynamic_fields(ctx, table, rule.target_model or "", chosen_targets, static=True, leave=dict(rule.leave))
    _require_covered(ctx, table, rule.target_model or "", chosen_targets)
    return True, ""


def _add_dynamic_fields(
    ctx: PlanContext,
    table: str,
    target_model: str,
    chosen_targets: set[str],
    *,
    static: bool,
    leave: dict[str, str] | None = None,
) -> int:
    connection = ctx.connection
    added = 0
    columns = connection.execute(
        "SELECT column_name,sql_type,data_type,group_name,was_unknown,secret FROM dump_columns "
        "WHERE table_name=? ORDER BY position",
        (table,),
    ).fetchall()
    for name, sql_type, data_type, group_name, was_unknown, secret in columns:
        if secret:
            continue
        server_field = ctx.field_info(target_model, name)
        if server_field is None or server_field.get("readonly"):
            if group_name in ("unknown",) or (not static and group_name in ("unknown", "left_out")):
                _column_group_update(
                    connection, table, name, "left_out",
                    "No matching writable Strata field of the same name; values are saved in not_carried.",
                )
            continue
        if name in chosen_targets:
            continue
        if leave and name in leave:
            _column_group_update(connection, table, name, "left_out", leave[name])
            continue
        if ctx.metadata.is_per_company(table, name):
            _column_group_update(connection, table, name, "left_out", PER_COMPANY)
            continue
        column = {"name": name, "sql_type": sql_type, "data_type": data_type}
        if not _source_fits(column, server_field, ctx.metadata, table):
            if group_name == "unknown" or not static:
                _column_group_update(
                    connection, table, name, "left_out",
                    "A Strata field of this name exists, but its type does not fit this column; saved in not_carried.",
                )
            continue
        spec = _field_spec(server_field)
        kind = "direct"
        target_table = ""
        if spec.type == "many2one":
            relation = ctx.metadata.field_relation(table, name)
            if not relation:
                relation = str(server_field.get("model") or "")
            target_table = relation.replace(".", "_") if relation else ""
            kind = "many2one"
            there = ctx.target_model_of(target_table)
            if there and server_field.get("model") and there != server_field["model"]:
                _column_group_update(connection, table, name, "left_out",
                                     f"It names a '{relation}', and Strata's field of this name a '{server_field['model']}'.")
                continue
        transform = "translated" if data_type == "json" and spec.type in ("char", "text", "html") else ""
        connection.execute(
            "INSERT INTO plan_fields(table_name,source_column,target_field,target_model,kind,target_table,transform,"
            "max_size,digits,choices_json,required,selected) VALUES(?,?,?,?,?,?,?,?,?,?,?,?)",
            (
                table,
                name,
                name,
                target_model,
                kind,
                target_table,
                transform,
                spec.size,
                spec.digits,
                json.dumps(spec.choices) if spec.choices else "",
                1 if spec.required else 0,
                1,
            ),
        )
        chosen_targets.add(name)
        _column_group_update(connection, table, name, "carried", "")
        added += 1
    return added


def _require_covered(ctx: PlanContext, table: str, target_model: str, chosen_targets: set[str]) -> None:
    connection = ctx.connection
    detail = ctx.detail(target_model) or {}
    for field_info in detail.get("fields") or []:
        if not isinstance(field_info, dict) or not field_info.get("required"):
            continue
        name = str(field_info.get("name") or "")
        if field_info.get("readonly") or field_info.get("file") or "default" in field_info:
            continue
        if str(field_info.get("type")) in ("one2many", "binary"):
            continue
        if name not in chosen_targets:
            reason = f"Strata requires field '{target_model}.{name}', but no dump column or default supplies it."
            _store_plan_table(connection, table, "left_out", target_model, reason, 1000, "left_out", "")
            if _dump_column_info(connection, table, name) is not None:
                _column_group_update(connection, table, name, "left_out", reason)


def _plan_custom_table(ctx: PlanContext, table: str) -> None:
    connection = ctx.connection
    target_model = ctx.model_for_table(table)
    if not target_model:
        reason = "No Strata model of this exact name is exposed to this API key; the table is saved to not_carried."
        _store_plan_table(connection, table, "left_out", "", reason, 1000, "left_out", "")
        return
    detail = ctx.detail(target_model)
    if detail is None or not ctx.can_write(target_model):
        reason = f"Strata model '{target_model}' is not writable by this API key's user."
        _store_plan_table(connection, table, "left_out", target_model, reason, 1000, "left_out", "")
        return
    if not connection.execute(
        "SELECT 1 FROM dump_columns WHERE table_name=? AND column_name='id'", (table,)
    ).fetchone():
        reason = "the custom table has no 'id' column, so rows cannot be given stable external ids."
        _store_plan_table(connection, table, "left_out", target_model, reason, 1000, "left_out", "")
        return
    _store_plan_table(connection, table, "carried", target_model, "", 1000, "carried", "")
    chosen: set[str] = set()
    _add_dynamic_fields(ctx, table, target_model, chosen, static=False)
    if not chosen:
        reason = f"Strata model '{target_model}' has no writable field of the same name with a fitting type."
        _store_plan_table(connection, table, "left_out", target_model, reason, 1000, "left_out", "")
        return
    _require_covered(ctx, table, target_model, chosen)


def plan_tables(ctx: PlanContext) -> None:
    connection = ctx.connection
    tables = [row[0] for row in connection.execute("SELECT name FROM dump_tables ORDER BY name")]
    for table in tables:
        if is_secret_table(table):
            rule = standard_rule(table)
            reason = left_out_reason(table) or "Secrets or configuration are never carried."
            _store_plan_table(connection, table, "left_out", "", reason,
                              rule.order if rule else 1000, "left_out", "")
            continue
        rule = standard_rule(table)
        if rule is not None:
            if rule.mode in ("left_out",):
                _store_plan_table(connection, table, "left_out", rule.target_model or "", rule.reason,
                                  rule.order, "left_out", rule.special)
            elif rule.mode == "computed":
                _store_plan_table(connection, table, "computed", rule.target_model or "", rule.reason,
                                  rule.order, "computed", rule.special)
            else:
                _base_rule_to_plan(ctx, table, rule)
            continue
        if table in COMPUTED_HELPERS or table.startswith(
            ("product_attribute", "product_template_attribute", "product_variant_combination")
        ):
            _store_plan_table(connection, table, "computed", "", left_out_reason(table) or "", 80, "computed", "")
            continue
        reason = left_out_reason(table)
        if reason is not None:
            _store_plan_table(connection, table, "left_out", "", reason, 900, "left_out", "")
            continue
        _plan_custom_table(ctx, table)
    connection.commit()


def _search_all(client: StrataClient, model: str, fields: list[str]) -> list[dict]:
    return client.search(model, [], fields, limit=0, active_test=False)


def _match_table(ctx: PlanContext, table: str, target_model: str, match_column: str, target_field: str) -> None:
    connection = ctx.connection
    columns = {row[0] for row in connection.execute(
        "SELECT column_name FROM dump_columns WHERE table_name=?", (table,)
    )}
    if match_column not in columns:
        add_issue(connection, "warning", "missing_column",
                  f"table '{table}' has no '{match_column}' column; none of its rows can be matched.",
                  table, column_name=match_column)
        return
    try:
        server_records = _search_all(ctx.client, target_model, ["id", target_field])
    except ServerError as error:
        add_issue(connection, "warning", "match_search_failed",
                  f"could not search Strata '{target_model}' to match '{table}': {error.message}", table)
        return
    by_value: dict[str, list[int]] = {}
    for record in server_records:
        if not isinstance(record.get("id"), int):
            continue
        value = record.get(target_field)
        if value is None or value == "":
            continue
        by_value.setdefault(str(value).casefold(), []).append(record["id"])
    unmatched = 0
    for odoo_id, data_json in connection.execute(
        "SELECT odoo_id,data_json FROM staged_rows WHERE table_name=? AND odoo_id IS NOT NULL ORDER BY row_no",
        (table,),
    ):
        values = json.loads(data_json)
        raw = values.get(match_column)
        if raw is None or raw == "":
            unmatched += 1
            continue
        matches = by_value.get(str(raw).casefold(), [])
        if len(matches) == 1:
            connection.execute(
                "INSERT OR REPLACE INTO matched_records(table_name,odoo_id,target_model,server_id) VALUES(?,?,?,?)",
                (table, odoo_id, target_model, matches[0]),
            )
        else:
            unmatched += 1
            add_issue(connection, "warning", "unmatched_reference",
                      f"{table}#{odoo_id} has no single exact existing Strata '{target_model}' match for "
                      f"'{match_column}'; it is left out and written to not_carried.",
                      table, odoo_id, match_column)
    if unmatched:
        add_issue(connection, "warning", "unmatched_reference_count",
                  f"{unmatched} row(s) of '{table}' could not be matched to an existing Strata record.",
                  table)


def _match_references(ctx: PlanContext) -> None:
    connection = ctx.connection
    plan_rows = dict(connection.execute("SELECT table_name,status FROM plan_tables").fetchall())
    if plan_rows.get("res_country") == "matched_only":
        _match_table(ctx, "res_country", "res.country", "code", "code")
    if plan_rows.get("res_country_state") == "matched_only":
        # Match states only after their countries are known, by a small local join.
        connection.execute(
            "CREATE TEMP TABLE IF NOT EXISTS country_matches(odoo_id INTEGER PRIMARY KEY, server_id INTEGER)"
        )
        connection.execute("DELETE FROM country_matches")
        connection.executemany(
            "INSERT INTO country_matches(odoo_id,server_id) VALUES(?,?)",
            connection.execute("SELECT odoo_id,server_id FROM matched_records WHERE table_name='res_country'").fetchall(),
        )
        _match_states(ctx)
    if plan_rows.get("res_lang") == "matched_only":
        _match_table(ctx, "res_lang", "res.lang", "code", "code")
    if plan_rows.get("res_company") == "matched_only":
        _match_companies(ctx)
    if plan_rows.get("res_currency") == "carried":
        _match_currencies(ctx)
    match_business(ctx)
    connection.commit()


def _match_states(ctx: PlanContext) -> None:
    connection = ctx.connection
    columns = {row[0] for row in connection.execute(
        "SELECT column_name FROM dump_columns WHERE table_name='res_country_state'"
    )}
    if not {"country_id", "code"} <= columns:
        add_issue(connection, "warning", "missing_column",
                  "res_country_state lacks country_id or code; its rows cannot be matched.", "res_country_state")
        return
    try:
        records = _search_all(ctx.client, "res.country.state", ["id", "code", "country_id"])
    except ServerError as error:
        add_issue(connection, "warning", "match_search_failed",
                  f"could not search Strata res.country.state: {error.message}", "res_country_state")
        return
    by_key: dict[tuple[int, str], list[int]] = {}
    for record in records:
        identifier = _relation_id(record.get("country_id"))
        code = str(record.get("code") or "").casefold()
        if identifier is not None and code and isinstance(record.get("id"), int):
            by_key.setdefault((identifier, code), []).append(record["id"])
    unmatched = 0
    for odoo_id, data_json in connection.execute(
        "SELECT odoo_id,data_json FROM staged_rows WHERE table_name='res_country_state' AND odoo_id IS NOT NULL ORDER BY row_no"
    ):
        values = json.loads(data_json)
        country_odoo = parse_link_id(values.get("country_id"))
        matched = connection.execute(
            "SELECT server_id FROM matched_records WHERE table_name='res_country' AND odoo_id=?",
            (country_odoo,),
        ).fetchone() if country_odoo and country_odoo > 0 else None
        code = str(values.get("code") or "").casefold()
        matches = by_key.get((int(matched[0]), code), []) if matched else []
        if len(matches) == 1:
            connection.execute(
                "INSERT OR REPLACE INTO matched_records(table_name,odoo_id,target_model,server_id) VALUES(?,?,?,?)",
                ("res_country_state", odoo_id, "res.country.state", matches[0]),
            )
        else:
            unmatched += 1
    if unmatched:  # Odoo knows every state of the world: each record that needs a missing one says so itself
        add_issue(connection, "notice", "unmatched_reference_count",
                  f"{unmatched} states are not on the server; the records that name one of them are listed.", "res_country_state")


def _match_companies(ctx: PlanContext) -> None:
    connection = ctx.connection
    try:
        server_records = _search_all(ctx.client, "res.company", ["id", "name"])
        works_in = ctx.client.session().get("allowed_company_ids")
    except ServerError as error:
        add_issue(connection, "warning", "match_search_failed",
                  f"could not search Strata res.company: {error.message}", "res_company")
        return
    by_name: dict[str, list[int]] = {}
    for record in server_records:
        if isinstance(record.get("id"), int) and record.get("name"):
            by_name.setdefault(str(record["name"]).casefold(), []).append(record["id"])
    override_id = None
    if ctx.company_name:
        found = by_name.get(ctx.company_name.casefold(), [])
        if len(found) == 1:
            override_id = found[0]
        else:
            add_issue(connection, "error", "company_not_found",
                      f"no single Strata company named '{ctx.company_name}' is visible to this API key; "
                      "companies are matched, not made.")
    rows = list(connection.execute(
        "SELECT odoo_id,data_json FROM staged_rows WHERE table_name='res_company' AND odoo_id IS NOT NULL ORDER BY row_no"
    ))
    primary_id = 1 if any(row[0] == 1 for row in rows) else (min((row[0] for row in rows), default=None))
    for odoo_id, data_json in rows:
        values = json.loads(data_json)
        name = values.get("name")
        if isinstance(name, str):
            text, _other, _error = decode_translated(name, force=False)
            name = text if text is not None else name
        matches = by_name.get(str(name).casefold(), []) if name else []
        target_id = override_id if override_id is not None and odoo_id == primary_id else (
            matches[0] if len(matches) == 1 else None
        )
        if target_id is not None and isinstance(works_in, list) and target_id not in works_in:
            add_issue(connection, "warning", "company_not_worked_in",
                      f"the company '{name}' is on the server, but this API key's user does not work in it: what is of that company "
                      "is left out. Switch on Multi-company in the settings, give the user that company, and plan again.",
                      "res_company", odoo_id, "name")
        elif target_id is not None:
            connection.execute(
                "INSERT OR REPLACE INTO matched_records(table_name,odoo_id,target_model,server_id) VALUES(?,?,?,?)",
                ("res_company", odoo_id, "res.company", target_id),
            )
        else:
            add_issue(connection, "warning", "unmatched_reference",
                      f"res_company#{odoo_id} has no single exact Strata company of that name; it is left out. "
                      "Name the target company with --company if it is called differently.",
                      "res_company", odoo_id, "name")


def _match_currencies(ctx: PlanContext) -> None:
    connection = ctx.connection
    try:
        server_records = _search_all(ctx.client, "res.currency", ["id", "name"])
    except ServerError as error:
        add_issue(connection, "warning", "match_search_failed",
                  f"could not search Strata res.currency: {error.message}", "res_currency")
        return
    by_code: dict[str, list[int]] = {}
    for record in server_records:
        if isinstance(record.get("id"), int) and record.get("name"):
            by_code.setdefault(str(record["name"]).casefold(), []).append(record["id"])
    for odoo_id, data_json in connection.execute(
        "SELECT odoo_id,data_json FROM staged_rows WHERE table_name='res_currency' AND odoo_id IS NOT NULL ORDER BY row_no"
    ):
        values = json.loads(data_json)
        code = str(values.get("name") or "").casefold()
        matches = by_code.get(code, [])
        if len(matches) == 1:
            connection.execute(
                "INSERT OR REPLACE INTO matched_records(table_name,odoo_id,target_model,server_id) VALUES(?,?,?,?)",
                ("res_currency", odoo_id, "res.currency", matches[0]),
            )


def _prepare_direct(
    ctx: PlanContext,
    table: str,
    target_model: str,
    target: str,
    raw: object,
    transform: str,
    source_data_type: str,
) -> PreparedValue:
    spec = ctx.spec(target_model, target) or FieldSpec("char")
    if transform == "force_false":
        return PreparedValue("false")
    if transform == "inverse":
        return inverse_cell(raw, target)
    if transform == "bool_to_kind":
        boolean = prepare_value(raw, FieldSpec("boolean"), target)
        if not boolean.ok:
            return boolean
        return PreparedValue("company" if boolean.cell == "true" else "person")
    if transform == "translated" or (source_data_type == "json" and spec.type in ("char", "text", "html")):
        text, others, error = decode_translated(raw, force=True)
        if error:
            return PreparedValue("", "translation_invalid",
                                 f"field '{target}' has no usable English translation ({error})")
        if others:
            key = (table, target)
            ctx.other_translations[key] = ctx.other_translations.get(key, 0) + others
        raw = "" if text is None else text
        source_data_type = "text"
    prepared = prepare_value(raw, spec, target, source_type=source_data_type)
    return prepared


def _link_for_field(
    ctx: PlanContext, item: sqlite3.Row, raw: object, target: str, belongs: bool
) -> tuple[dict | None, str, bool]:
    """Return (link entry, omitted reason or rejection reason, rejected?)."""
    if raw is None or raw == "":
        return None, "", False
    link_id = parse_link_id(raw)
    target_table = item["target_table"]
    if link_id == -1:
        return None, f"link value in '{item['source_column']}' is not a positive integer id", True
    if not target_table or not ctx.resolve_link_target(target_table, link_id):
        if target_table == "res_company":
            # Without its company a record belongs to all of them: people would see what was never theirs.
            return None, f"its company (res_company#{link_id}) is not on the server; without it every company could see this record", True
        if belongs:
            return None, f"what it belongs to ({target_table}#{link_id}) is not carried", True
        if item["required"] or (ctx.spec(item["target_model"], target) or FieldSpec("char")).required:
            return None, f"required link '{target}' has no carried or matched target in '{target_table}'", True
        return None, f"link '{target}' to {target_table}#{link_id} is not carried or matched; value left out", False
    return {
        "field": target,
        "table": target_table,
        "odoo_id": link_id,
        "multiple": item["kind"] == "many2many",
    }, "", False


def _stays_behind(ctx: PlanContext, rule: TableRule | None, row: dict) -> str:
    """Why a row is not meant to go along; empty where it is."""
    if rule is None:
        return ""
    for column, value, why in rule.skip_rows:
        if row.get(column) not in (None, "") and value in ("*", str(row[column])):
            return why
    if rule.part_of:
        owner_table = next(item.target_table for item in rule.fields if item.source == rule.part_of)
        owner = (owner_table, parse_link_id(row.get(rule.part_of)))
        for found_in in ("matched_records", "twins"):
            if ctx.connection.execute(f"SELECT 1 FROM {found_in} WHERE table_name=? AND odoo_id=?", owner).fetchone():
                return f"part of a record of '{owner_table}' the server has already, or makes by itself with parts of its own"
    return ""


def _leave_row_out(ctx: PlanContext, table: str, odoo_id: int | None, row_no: int, reason: str) -> None:
    ctx.connection.execute(
        "INSERT OR REPLACE INTO left_out_rows(table_name,odoo_id,row_no,reason) VALUES(?,?,?,?)", (table, odoo_id, row_no, reason)
    )


class _RowBuilder:
    """Turns the rows of one table of the backup into rows for the server."""

    def __init__(self, ctx: PlanContext, table: str, target_model: str, special: str) -> None:
        self.ctx = ctx
        self.table = table
        self.target_model = target_model
        self.special = special
        self.rule = standard_rule(table)
        self.rules: dict[str, FieldRule] = {item.source: item for item in self.rule.fields} if self.rule else {}
        self.fields = ctx.connection.execute(
            "SELECT * FROM plan_fields WHERE table_name=? AND selected=1 ORDER BY id", (table,)
        ).fetchall()
        self.column_types = dict(tuple(row) for row in ctx.connection.execute(
            "SELECT column_name,data_type FROM dump_columns WHERE table_name=?", (table,)
        ))

    def values_of(self, odoo_id: int, source: dict) -> tuple[str, dict[str, str], list[dict], dict[str, object]]:
        """Why the row cannot go along (or nothing), its cells, its links, and the values that stay behind."""
        cells: dict[str, str] = {}
        links: list[dict] = []
        omitted: dict[str, object] = {}
        for item in self.fields:
            target, column = item["target_field"], item["source_column"]
            raw = source.get(column)
            known = self.rules.get(column)
            if item["kind"] in ("many2one", "many2many"):
                link, why, failed = _link_for_field(self.ctx, item, raw, target, known is not None and known.belongs)
                if failed:
                    return why, {}, [], {}
                if link is not None:
                    links.append(link)
                elif why:
                    self._omit(odoo_id, column, target, why, raw, omitted)
                continue
            if known:
                raw = dict(known.values).get(str(raw), raw)
            prepared = _prepare_direct(
                self.ctx, self.table, self.target_model, target, raw, item["transform"], self.column_types.get(column, "text")
            )
            if not prepared.ok:
                if prepared.error_kind == "unknown_choice" and not item["required"]:
                    self._omit(odoo_id, column, target, prepared.message, raw, omitted)
                    continue
                return prepared.message, {}, [], {}
            cell = prepared.cell
            if raw in (None, "") and cell == "":
                default = self.ctx.default_for(self.target_model, target)
                spec = self.ctx.spec(self.target_model, target) or FieldSpec("char")
                if default is not None:
                    cell = default
                elif spec.required:
                    return f"required Strata field '{target}' has no value and no default", {}, [], {}
            cells[target] = cell
        return "", cells, links, omitted

    def _omit(self, odoo_id: int, column: str, target: str, why: str, raw: object, omitted: dict[str, object]) -> None:
        omitted[target] = raw
        add_issue(self.ctx.connection, "warning", "value_left_out", f"{self.table}#{odoo_id}.{column}: {why}", self.table, odoo_id, target)

    def add(self, row_no: int, odoo_id: int, source: dict, variant: str = "") -> None:
        """One row for the server. `variant`: the product it is for, where a row of Odoo's became several."""
        reject, cells, links, omitted = self.values_of(odoo_id, source)
        if not reject and self.special == "user":
            cells["active"] = "false"
        if not reject and self.table == "res_partner" and (cells.get("type") or "contact") == "contact" and not cells.get("name"):
            reject = "a contact requires a non-empty name"
        if reject:
            _leave_row_out(self.ctx, self.table, odoo_id, row_no, reject)
            add_issue(self.ctx.connection, "warning", "row_left_out",
                      f"{self.table}#{odoo_id} is left out of upload: {reject}", self.table, odoo_id)
            return
        if omitted:
            self.ctx.connection.execute(
                "INSERT INTO left_out_values(table_name,odoo_id,reason,values_json) VALUES(?,?,?,?)",
                (self.table, odoo_id, "optional values could not be carried", dumps(omitted)),
            )
        self._store(row_no, odoo_id, cells, links, variant)

    def _store(self, row_no: int, odoo_id: int, cells: dict[str, str], links: list[dict], variant: str) -> None:
        matched = self.ctx.connection.execute(
            "SELECT server_id FROM matched_records WHERE table_name=? AND odoo_id=?", (self.table, odoo_id)
        ).fetchone()
        if matched:
            # The server has this one already (a currency). It is linked to and never changed: another
            # rounding would change what amounts already kept there mean.
            cells, links = {}, []
        server_id = int(matched[0]) if matched else None
        table = self.table + MORE if variant else self.table
        number = odoo_id * MOST_PRODUCTS + int(variant) if variant else odoo_id
        self.ctx.connection.execute(
            "INSERT OR REPLACE INTO upload_rows(table_name,odoo_id,row_no,external_id,target_model,fields_json,"
            "links_json,order_key,existing_server_id,server_id,state) VALUES(?,?,?,?,?,?,?,0,?,?,?)",
            (table, number, row_no, "_".join(filter(None, (f"odoo_import.{self.table}_{odoo_id}", variant))), self.target_model,
             dumps(cells), dumps(links), server_id, server_id, "sent" if matched else "pending"),
        )


def _build_standard_rows(ctx: PlanContext, table: str, target_model: str, special: str) -> None:
    connection = ctx.connection
    builder = _RowBuilder(ctx, table, target_model, special)
    left: dict[str, int] = {}
    several = False
    for row_no, odoo_id, data_json in connection.execute(
        "SELECT row_no,odoo_id,data_json FROM staged_rows WHERE table_name=? ORDER BY row_no", (table,)
    ):
        if odoo_id is None:
            _leave_row_out(ctx, table, None, row_no, "row has no usable integer id")
            continue
        source = json.loads(data_json)
        reason = _stays_behind(ctx, builder.rule, source)
        rows = reason or adapted_rows(ctx, special, source)
        if isinstance(rows, str):
            _leave_row_out(ctx, table, odoo_id, row_no, rows)
            left[rows] = left.get(rows, 0) + 1
            continue
        builder.add(row_no, odoo_id, rows[0])
        for one in rows[1:]:
            builder.add(row_no, odoo_id, one, str(one["product_id"]))
            several = True
    for reason, count in left.items():
        add_issue(connection, "notice", "rows_stay_behind", f"{count} row(s) of '{table}' stay behind: {reason}.", table)
    if several:
        connection.execute(
            "INSERT INTO plan_tables(table_name,status,target_model,reason,order_no,mode,special) "
            "SELECT table_name||?,status,target_model,'The same for the other variants of a product.',order_no,mode,special "
            "FROM plan_tables WHERE table_name=?", (MORE, table),
        )


def _rewrite_and_finish_plan(ctx: PlanContext) -> int:
    from .not_carried import rewrite_not_carried
    from .plan_links import _plan_attachment_targets, _plan_relation_links
    from .report import write_reports

    connection = ctx.connection
    for (table, column), count in ctx.other_translations.items():
        if connection.execute(
            "SELECT 1 FROM issues WHERE kind='other_translations' AND table_name=? AND column_name=?",
            (table, column),
        ).fetchone():
            continue
        add_issue(connection, "notice", "other_translations",
                  f"'{table}.{column}': {count} non-English translation value(s) are left out; only English is carried.",
                  table, column_name=column)
    # Unmatched matched-only rows go to the safety net, with a reason each.
    for table, odoo_id, row_no in connection.execute(
        "SELECT p.table_name,s.odoo_id,s.row_no FROM plan_tables p "
        "JOIN staged_rows s ON s.table_name=p.table_name "
        "WHERE p.status='matched_only' AND s.odoo_id IS NOT NULL "
        "AND NOT EXISTS (SELECT 1 FROM matched_records m WHERE m.table_name=s.table_name AND m.odoo_id=s.odoo_id)"
    ).fetchall():
        connection.execute(
            "INSERT OR IGNORE INTO left_out_rows(table_name,odoo_id,row_no,reason) VALUES(?,?,?,?)",
            (table, odoo_id, row_no, "no matching existing Strata record; this table is matched, not made"),
        )
    _plan_relation_links(ctx)
    _plan_attachment_targets(ctx)
    _record_plan_outputs(ctx)
    errors, warnings = _plan_error_counts(connection)
    exit_code = 0 if errors == 0 and warnings == 0 else 1
    set_meta(connection, "plan_complete", "1")
    set_meta(connection, "plan_company", ctx.company_name.casefold())
    set_meta(connection, "plan_errors", errors)
    set_meta(connection, "plan_warnings", warnings)
    set_meta(connection, "plan_exit_code", exit_code)
    rewrite_not_carried(connection, ctx.work)
    connection.commit()
    write_reports(connection, ctx.work, "plan", exit_code)
    return exit_code


def _plan_error_counts(connection: sqlite3.Connection) -> tuple[int, int]:
    check_last = int(get_meta(connection, "check_last_issue_id", "0") or 0)
    errors = connection.execute(
        "SELECT COUNT(*) FROM issues WHERE id>? AND severity='error'", (check_last,)
    ).fetchone()[0]
    warnings = connection.execute(
        "SELECT COUNT(*) FROM issues WHERE id>? AND severity='warning'", (check_last,)
    ).fetchone()[0]
    return int(errors), int(warnings)


def _record_plan_outputs(ctx: PlanContext) -> None:
    connection = ctx.connection
    model_names = sorted(ctx.model_names)
    set_meta(
        connection,
        "plan_server",
        json.dumps(
            {
                "address": ctx.client.base,
                "name": ctx.info.get("name", "strata"),
                "version": ctx.info.get("version", ""),
                "models_visible": len(model_names),
            }
        ),
    )
def _clear_previous_plan(connection: sqlite3.Connection) -> None:
    check_last = int(get_meta(connection, "check_last_issue_id", "0") or 0)
    connection.execute("DELETE FROM issues WHERE id>?", (check_last,))
    for table in (
        "plan_tables",
        "plan_fields",
        "matched_records",
        "twins",
        "upload_rows",
        "upload_batches",
        "relation_links",
        "attachment_targets",
        "left_out_rows",
        "left_out_values",
        "verify_results",
    ):
        connection.execute(f"DELETE FROM {table}")
    connection.execute("DELETE FROM temp.loop_walk_done") if connection.execute(
        "SELECT 1 FROM sqlite_temp_master WHERE name='loop_walk_done'"
    ).fetchone() else None


def run_plan(
    work: str,
    address: str,
    api_key: str | None = None,
    company_name: str = "",
    progress=None,
    client: StrataClient | None = None,
) -> int:
    """Plan against a running server. Changes nothing on that server."""
    from .report import write_reports

    progress = progress or (lambda _message: None)
    progress("Opening the checked staging area")
    try:
        connection = open_staging(work)
    except FileNotFoundError as error:
        raise OperationError(str(error)) from error
    try:
        if get_meta(connection, "check_complete") != "1":
            raise OperationError("run check for this backup before plan")
        if get_meta(connection, "check_accepted") != "1":
            raise OperationError(
                "the check found blocking backup errors; fix them and run check again before plan. "
                "See report.html for the exact findings."
            )
        key = api_key_for_command(api_key)
        active_client = client or StrataClient(address, key)
        ctx = PlanContext(connection, active_client, company_name, progress)
        ctx.work = work
        _clear_previous_plan(connection)
        plan_tables(ctx)
        order_plan_tables(connection)
        progress("Matching existing currencies, countries, states, languages and companies")
        _match_references(ctx)
        progress("Building one product per carried variant and upload rows in dependency order")
        from .plan_products import _build_product_rows

        for table, status, target_model, special in connection.execute(
            "SELECT table_name,status,target_model,special FROM plan_tables ORDER BY order_no,table_name"
        ).fetchall():
            if status == "carried" and target_model:
                if special == "product_variant":
                    _build_product_rows(ctx, table, target_model)
                elif special != "product_template" and table != "ir_attachment":
                    _build_standard_rows(ctx, table, target_model, special)
            ctx.built_tables.add(table)
        code = _rewrite_and_finish_plan(ctx)
        connection.close()
        return code
    finally:
        try:
            connection.close()
        except Exception:
            pass
