"""Run the checks-first pass: stream dump rows into SQLite, validate, link, hash and classify."""

from __future__ import annotations

from dataclasses import dataclass
from decimal import Decimal
import json
import os
import re
import sqlite3

from .backup import BackupError, SafeBackup, open_backup, version_in_dump
from .mapping import (
    AUDIT_COLUMNS,
    COMPUTED_HELPERS,
    TABLES,
    TARGET_MODEL_FIELDS,
    is_secret_column,
    is_secret_table,
    left_out_reason,
    standard_rule,
)
from .rules import FieldRule, FieldSpec, TableRule
from .sql_parser import (
    ColumnDefinition,
    DumpCallbacks,
    DumpRefused,
    ForeignKey,
    ParseSummary,
    parse_dump,
)
from .staging import add_issue, count_issues, dumps, get_meta, set_meta, reset_staging
from .values import (
    decode_translated,
    parse_decimal,
    parse_link_id,
    prepare_value,
    sql_data_type,
)

TEMPLATE_USED_COLUMNS = {
    "id",
    "name",
    "type",
    "default_code",
    "categ_id",
    "uom_id",
    "list_price",
    "active",
    "sale_ok",
    "purchase_ok",
    "description",
    "description_sale",
    "description_purchase",
    "company_id",
    "weight",
    "volume",
    "image_1920",
}
VARIANT_USED_COLUMNS = {"id", "default_code", "active", "product_tmpl_id", "image_variant_1920"}
METADATA_TABLES = {"ir_model_data", "ir_model", "ir_model_fields", "ir_module_module"}


class ColumnAccumulator:
    """Sums and extremes for one column, added row by row."""

    def __init__(self) -> None:
        self.value_count = 0
        self.empty_count = 0
        self.numeric_count = 0
        self.total = Decimal(0)
        self.smallest: Decimal | None = None
        self.largest: Decimal | None = None

    def add_text(self, value: object) -> None:
        if value is None or value == "":
            self.empty_count += 1
        else:
            self.value_count += 1

    def add_number(self, value: object) -> Decimal | None:
        if value is None or value == "":
            self.empty_count += 1
            return None
        self.value_count += 1
        if not isinstance(value, str):
            return None
        number = parse_decimal(value)
        if number is None:
            return None
        self.numeric_count += 1
        self.total += number
        self.smallest = number if self.smallest is None else min(self.smallest, number)
        self.largest = number if self.largest is None else max(self.largest, number)
        return number


@dataclass
class ModuleInfo:
    name: str
    author: str = ""
    license: str = ""


class Metadata:
    """What the dump's own ir_model* tables say about apps, models and fields."""

    def __init__(self) -> None:
        self.modules: dict[str, ModuleInfo] = {}
        self.model_by_table: dict[str, dict] = {}
        self.model_module: dict[int, str] = {}
        self.field_by_key: dict[tuple[str, str], dict] = {}
        self.field_module: dict[tuple[str, str], str] = {}

    @classmethod
    def load(cls, connection: sqlite3.Connection) -> "Metadata":
        metadata = cls()
        for row in _rows(connection, "ir_module_module"):
            name = str(row.get("name") or "")
            if name:
                metadata.modules[name] = ModuleInfo(
                    name=name,
                    author=str(row.get("author") or ""),
                    license=str(row.get("license") or ""),
                )
        models_by_id: dict[int, dict] = {}
        for row in _rows(connection, "ir_model"):
            identifier = _safe_int(row.get("id"))
            model_name = str(row.get("model") or "")
            if not model_name:
                continue
            if identifier is not None:
                models_by_id[identifier] = row
            metadata.model_by_table[model_name.replace(".", "_")] = row
        data_modules: dict[tuple[str, int], str] = {}
        for row in _rows(connection, "ir_model_data"):
            res_id = _safe_int(row.get("res_id"))
            if res_id is not None:
                data_modules[(str(row.get("model") or ""), res_id)] = str(row.get("module") or "")
        for identifier, row in models_by_id.items():
            module = data_modules.get(("ir.model", identifier), "")
            if module:
                metadata.model_module[identifier] = module
        for row in _rows(connection, "ir_model_fields"):
            model_name = str(row.get("model") or "")
            name = str(row.get("name") or "")
            if not model_name or not name:
                continue
            key = (model_name.replace(".", "_"), name)
            metadata.field_by_key[key] = row
            identifier = _safe_int(row.get("id"))
            if identifier is not None:
                module = data_modules.get(("ir.model.fields", identifier), "")
                if module:
                    metadata.field_module[key] = module
        return metadata

    def module_group(self, module: str) -> tuple[str, str]:
        """Return (group, app label); custom is explicitly called 'probably'."""
        info = self.modules.get(module)
        author = info.author if info else ""
        license_name = info.license if info else ""
        if "OEEL" in license_name.upper():
            return "enterprise", module
        if "odoo" in author.lower() or "odoo" in module.lower():
            return "odoo", module
        return "custom", f"{module} (probably custom)"

    def table_origin(self, table: str) -> tuple[str, str]:
        record = self.model_by_table.get(table)
        model_name = str(record.get("model") or "") if record else ""
        manual = bool(record and str(record.get("state") or "").lower() == "manual") or table.startswith("x_studio_")
        if manual:
            return "made by hand", "manual"
        module = ""
        if record:
            identifier = _safe_int(record.get("id"))
            if identifier is not None:
                module = self.model_module.get(identifier, "")
        if module:
            group, app = self.module_group(module)
            return app, group
        if table in TABLES or table in COMPUTED_HELPERS or left_out_reason(table) is not None or table.startswith("ir_"):
            return "Odoo", "odoo"
        if model_name.lower().startswith("x_") or table.startswith("x_"):
            return "unknown custom", "custom"
        return "unknown", "unknown"

    def column_origin(self, table: str, column: str) -> tuple[str, str]:
        record = self.field_by_key.get((table, column))
        manual = bool(record and str(record.get("state") or "").lower() == "manual") or column.startswith("x_studio_")
        if manual:
            return "made by hand", "manual"
        module = self.field_module.get((table, column), "")
        if module:
            group, app = self.module_group(module)
            return app, group
        return self.table_origin(table)

    def has_field(self, table: str, column: str) -> bool:
        return (table, column) in self.field_by_key

    def is_per_company(self, table: str, column: str) -> bool:
        """Whether Odoo keeps {"1": value, "2": value} there, one for each company, and not one value."""
        record = self.field_by_key.get((table, column))
        return bool(record) and str(record.get("company_dependent") or "") == "t"

    def field_relation(self, table: str, column: str) -> str:
        record = self.field_by_key.get((table, column))
        return str(record.get("relation") or "") if record else ""


def _safe_int(value: object) -> int | None:
    if isinstance(value, int):
        return value
    if isinstance(value, str) and re.match(r"^[+-]?\d+$", value.strip()):
        return int(value.strip())
    return None


def _rows(connection: sqlite3.Connection, table: str):
    exists = connection.execute("SELECT 1 FROM dump_tables WHERE name=?", (table,)).fetchone()
    if not exists:
        return
    cursor = connection.execute(
        "SELECT odoo_id, data_json FROM staged_rows WHERE table_name=? ORDER BY row_no", (table,)
    )
    for odoo_id, data_json in cursor:
        yield json.loads(data_json)


class CheckRunner:
    """Callbacks that stage one COPY row at a time and keep only column accumulators in memory."""

    def __init__(self, connection: sqlite3.Connection, backup: SafeBackup) -> None:
        self.connection = connection
        self.backup = backup
        self.schemas: dict[str, list[ColumnDefinition]] = {}
        self.column_types: dict[str, dict[str, str]] = {}
        self.accumulators: dict[tuple[str, str], ColumnAccumulator] = {}
        self.read_counts: dict[str, int] = {}
        self.staged_counts: dict[str, int] = {}
        self.nonempty_counts: dict[str, int] = {}
        self.foreign_keys: list[ForeignKey] = []
        self.current_table: str | None = None
        self.current_columns: list[str] = []
        self.table_sequence: dict[str, int] = {}
        self.translation_others: dict[tuple[str, str], int] = {}
        self.secret_tables: set[str] = set()
        self.secret_names: dict[str, set[str]] = {}
        self.current_cells: list[tuple[str, bool, ColumnAccumulator] | None] = []
        self.current_secret_table = False
        self.current_id_index: int | None = None

    def on_create_table(self, table: str, columns: list[ColumnDefinition]) -> None:
        if table in self.schemas:
            add_issue(self.connection, "error", "duplicate_table", f"table '{table}' is created twice", table)
        self.schemas[table] = columns
        self.column_types[table] = {column.name: sql_data_type(column.sql_type) for column in columns}
        secret_table = is_secret_table(table)
        if secret_table:
            self.secret_tables.add(table)
        secret_names = {column.name for column in columns if is_secret_column(table, column.name)}
        self.secret_names[table] = secret_names
        for column in columns:
            if column.name in secret_names:
                continue
            key = (table, column.name)
            if key not in self.accumulators:
                self.accumulators[key] = ColumnAccumulator()
        self.read_counts.setdefault(table, 0)
        self.staged_counts.setdefault(table, 0)
        self.nonempty_counts.setdefault(table, 0)
        self.connection.execute(
            "INSERT OR REPLACE INTO dump_tables(name,row_count,staged_count,nonempty_rows) VALUES(?,0,0,0)",
            (table,),
        )
        for position, column in enumerate(columns):
            self.connection.execute(
                "INSERT OR REPLACE INTO dump_columns(table_name,column_name,position,sql_type,data_type) "
                "VALUES(?,?,?,?,?)",
                (table, column.name, position, column.sql_type, self.column_types[table][column.name]),
            )
        return

    def on_copy_header(self, table: str, columns: list[str] | None) -> None:
        if table not in self.schemas:
            add_issue(
                self.connection,
                "error",
                "copy_without_create",
                f"COPY names table '{table}', but no CREATE TABLE for it was read first",
                table,
            )
            self.current_table = None
            self.current_columns = []
            return
        if columns is None:
            columns = [column.name for column in self.schemas[table]]
            # A header without names was already recorded by the parser; row widths still need checking.
        unknown = [column for column in columns if column not in self.column_types[table]]
        if unknown:
            add_issue(
                self.connection,
                "error",
                "unknown_copy_column",
                f"COPY for table '{table}' names columns absent from CREATE TABLE: {', '.join(unknown[:10])}",
                table,
            )
        self.current_table = table
        self.current_columns = columns
        self.current_secret_table = table in self.secret_tables
        secret_names = self.secret_names.get(table, set())
        data_types = self.column_types.get(table, {})
        cells: list[tuple[str, bool, ColumnAccumulator] | None] = []
        for name in columns:
            if self.current_secret_table or name in secret_names or name not in data_types:
                cells.append(None)
                continue
            cells.append(
                (name, data_types[name] in ("integer", "number", "money"), self.accumulators[(table, name)])
            )
        self.current_cells = cells
        self.current_id_index = columns.index("id") if "id" in columns else None

    def on_copy_row(self, table: str, _row_number: int, row: list[object] | None) -> None:
        read_count = self.read_counts.get(table, 0) + 1
        self.read_counts[table] = read_count
        if row is None or self.current_table != table:
            return
        odoo_id: int | None = None
        if self.current_id_index is not None:
            parsed_id = parse_link_id(row[self.current_id_index])
            if parsed_id == -1:
                add_issue(
                    self.connection,
                    "warning",
                    "invalid_row_id",
                    f"table '{table}' row {read_count} has no usable positive integer id; the row is left out",
                    table,
                )
                return
            odoo_id = parsed_id
        stored: dict[str, object] = {}
        has_value = False
        for metadata, value in zip(self.current_cells, row):
            if metadata is None:
                continue
            name, numeric, accumulator = metadata
            stored[name] = value
            if value is None or value == "":
                if numeric:
                    accumulator.add_number(value)
                else:
                    accumulator.add_text(value)
                continue
            has_value = True
            if numeric:
                number = accumulator.add_number(value)
                if number is None:
                    add_issue(
                        self.connection,
                        "warning",
                        "non_numeric_value",
                        f"numeric column '{table}.{name}' holds a value that is not a finite decimal in row {read_count}",
                        table,
                        odoo_id,
                        name,
                    )
            else:
                accumulator.add_text(value)
            if isinstance(value, str) and "\x00" in value:
                add_issue(
                    self.connection,
                    "warning",
                    "zero_byte",
                    f"column '{table}.{name}' holds a zero byte in row {read_count}; Strata refuses it",
                    table,
                    odoo_id,
                    name,
                )
        row_no = self.table_sequence.get(table, 0) + 1
        self.table_sequence[table] = row_no
        try:
            self.connection.execute(
                "INSERT INTO staged_rows(table_name,row_no,odoo_id,data_json) VALUES(?,?,?,?)",
                (table, row_no, odoo_id, dumps(stored)),
            )
        except sqlite3.IntegrityError:
            add_issue(
                self.connection,
                "error",
                "duplicate_row_id",
                f"table '{table}' has two rows with id {odoo_id}; the repeated row is left out of staging",
                table,
                odoo_id,
            )
            return
        self.staged_counts[table] = self.staged_counts.get(table, 0) + 1
        if has_value or self.current_secret_table:
            self.nonempty_counts[table] = self.nonempty_counts.get(table, 0) + 1

    def on_copy_end(self, _table: str, _rows: int) -> None:
        self.current_table = None
        self.current_columns = []
        self.current_cells = []
        self.current_secret_table = False
        self.current_id_index = None

    def on_foreign_key(self, foreign: ForeignKey) -> None:
        self.foreign_keys.append(foreign)

    def on_skip_statement(self, _statement: str, _head: str) -> None:
        return

    def finish_staging(self) -> None:
        for (table, column), accumulator in self.accumulators.items():
            self.connection.execute(
                "INSERT OR REPLACE INTO column_stats(table_name,column_name,value_count,empty_count,numeric_count,"
                "sum_text,min_text,max_text) VALUES(?,?,?,?,?,?,?,?)",
                (
                    table,
                    column,
                    accumulator.value_count,
                    accumulator.empty_count,
                    accumulator.numeric_count,
                    str(accumulator.total) if accumulator.numeric_count else "",
                    str(accumulator.smallest) if accumulator.smallest is not None else "",
                    str(accumulator.largest) if accumulator.largest is not None else "",
                ),
            )
        for table in self.schemas:
            self.connection.execute(
                "UPDATE dump_tables SET row_count=?, staged_count=?, nonempty_rows=? WHERE name=?",
                (
                    self.read_counts.get(table, 0),
                    self.staged_counts.get(table, 0),
                    self.nonempty_counts.get(table, 0),
                    table,
                ),
            )
        self.connection.commit()


def _metadata_for(connection: sqlite3.Connection) -> Metadata:
    return Metadata.load(connection)


def _custom_metadata_field(table: str, column: str, metadata: Metadata) -> bool:
    record = metadata.field_by_key.get((table, column))
    if record is not None and (str(record.get("state") or "").lower() == "manual" or column.startswith("x_")):
        return True
    origin_group = metadata.column_origin(table, column)[1]
    return origin_group == "manual" or (column.startswith("x_") and origin_group != "odoo")


def _column_group_for(
    table: str,
    column: str,
    sql_type: str,
    table_status: str,
    table_reason: str,
    rule: TableRule | None,
    rule_fields: dict[str, object],
    metadata: Metadata,
) -> tuple[str, str, int]:
    """Return (group, reason, was_unknown) for one dump column."""
    if is_secret_column(table, column):
        return "left_out", "Secret: never carried, staged, reported or written to disk.", 0
    special = rule.special if rule else ""
    if table_status == "carried" or table_status == "matched_only":
        if column == "id" or column in rule_fields:
            return "carried", "", 0
        if special == "product_variant":
            if column in ("id", "default_code", "active"):
                return "carried", "", 0
            if column in ("product_tmpl_id", "image_variant_1920"):
                return "computed", "Used to merge the template/variant or its attachment into this product.", 0
        if table == "res_currency" and column == "decimal_places":
            return "computed", "Strata computes decimal places from the rounding factor.", 0
        if table == "product_category" and column == "complete_name":
            return "computed", "Strata computes complete_name from the name and parent.", 0
        if column in AUDIT_COLUMNS:
            return "left_out", "Odoo audit user/timestamp is not imported.", 0
        if _custom_metadata_field(table, column, metadata):
            return "unknown", "Custom/manual column is not in the first-version map; plan may match a Strata field of this name or save it to not_carried.", 1
        if metadata.has_field(table, column):
            return "left_out", "Standard Odoo column is not mapped by this first version; its counts are reported.", 0
        if special == "product_variant" and column in ("barcode", "price_extra", "combination_indices"):
            return "left_out", "Standard variant column is not mapped by this first version; its counts are reported.", 0
        return "unknown", "Column is not in the first-version map; plan may match a Strata field of this name.", 1
    if table_status == "computed":
        if table == "ir_attachment" or table in METADATA_TABLES:
            return "computed", rule.reason if rule and rule.reason else "Used only as metadata or merged values.", 0
        if table in COMPUTED_HELPERS:
            if not column.startswith("x_") or metadata.has_field(table, column):
                return "computed", rule.reason if rule and rule.reason else "Used only as merged values.", 0
            return "unknown", "Custom helper column is not folded into names; plan may match or it is left out.", 1
        if table == "product_template":
            if column in TEMPLATE_USED_COLUMNS:
                return "computed", "Merged into each product variant row.", 0
            if _custom_metadata_field(table, column, metadata):
                return "unknown", "Custom template column is not folded into products; plan may match it or it is saved to not_carried.", 1
            if column in AUDIT_COLUMNS or metadata.has_field(table, column):
                return "left_out", "Template column is not folded into products by this first version; its counts are reported.", 0
            return "unknown", "Column is not in the template merge map; plan may match a Strata field or it is left out.", 1
        if table in ("ir_model", "ir_model_fields", "ir_model_data", "ir_module_module"):
            return "computed", "Read only as backup metadata, never imported as a record.", 0
    if table_status == "left_out":
        return "left_out", table_reason or "Left out by the first-version map.", 0
    return "unknown", "Table is unknown to the first-version map; plan may match it or it is saved to not_carried.", 1


def classify(connection: sqlite3.Connection, metadata: Metadata, runner: CheckRunner) -> None:
    """Put every table and column into exactly one group and record app attribution."""
    table_rows = connection.execute("SELECT name FROM dump_tables ORDER BY name").fetchall()
    for (table,) in table_rows:
        rule = standard_rule(table)
        secret_table = is_secret_table(table)
        if secret_table:
            status, reason = "left_out", (
                left_out_reason(table) or "This table holds secrets or configuration; it is never carried or staged."
            )
            rule = None
        elif rule is not None:
            status, reason = rule.mode, rule.reason
        elif table in COMPUTED_HELPERS:
            status, reason = "computed", COMPUTED_HELPERS[table]
        else:
            reason_text = left_out_reason(table)
            if reason_text is not None:
                status, reason = "left_out", reason_text
            else:
                status, reason = "unknown", "Unknown table: plan may match a carried Strata model of the same name, otherwise it is saved to not_carried."
                rule = None
        app, app_group = metadata.table_origin(table)
        target_model = rule.target_model if rule else ""
        order_no = rule.order if rule else 1000
        special = rule.special if rule else ""
        connection.execute(
            "UPDATE dump_tables SET app=?,app_group=?,status=?,reason=?,target_model=?,order_no=?,special=? WHERE name=?",
            (app, app_group, status, reason, target_model, order_no, special, table),
        )
        fields_by_source = {item.source: item for item in rule.fields} if rule else {}
        columns = connection.execute(
            "SELECT column_name,sql_type FROM dump_columns WHERE table_name=? ORDER BY position", (table,)
        ).fetchall()
        for column, sql_type in columns:
            group, why, was_unknown = _column_group_for(
                table, column, sql_type, status, reason, rule, fields_by_source, metadata
            )
            column_app, column_group = metadata.column_origin(table, column)
            if is_secret_column(table, column):
                column_app, column_group = app, "secret"
            connection.execute(
                "UPDATE dump_columns SET app=?,app_group=?,group_name=?,reason=?,secret=?,was_unknown=? "
                "WHERE table_name=? AND column_name=?",
                (
                    column_app,
                    column_group,
                    group,
                    why,
                    1 if is_secret_column(table, column) else 0,
                    was_unknown,
                    table,
                    column,
                ),
            )
        holds_rows = connection.execute("SELECT row_count FROM dump_tables WHERE name=?", (table,)).fetchone()[0]
        if holds_rows and status in ("carried", "matched_only", "unknown") and "id" not in {name for name, _sql in columns}:
            add_issue(
                connection,
                "warning",
                "missing_column",
                f"table '{table}' has no 'id' column; its rows cannot be given stable external ids and cannot be carried.",
                table,
                column_name="id",
            )
        _check_missing_columns(connection, table, rule, columns, status)
    connection.commit()


def _check_missing_columns(
    connection: sqlite3.Connection,
    table: str,
    rule: TableRule | None,
    columns: list[tuple[str, str]],
    status: str,
) -> None:
    names = {name for name, _sql in columns}
    if status not in ("carried", "matched_only"):
        return
    expected: list[tuple[str, str]] = []
    required_sources: set[str] = set()
    if rule is not None:
        expected = [(item.source, item.target) for item in rule.fields]
        required_sources = {item.source for item in rule.fields if item.required}
        if rule.special == "product_variant":
            expected += [("product_tmpl_id", "product.product template values"), ("default_code", "default_code")]
    for source, target in expected:
        if source in names or is_secret_column(table, source):
            continue
        if any(other != source and other_target == target and other in names for other, other_target in expected):
            continue  # an equivalent source column is present for the same target field
        missing_required = source in required_sources or source in ("id", "name", "code")
        add_issue(
            connection,
            "warning" if missing_required else "notice",
            "missing_column",
            f"expected column '{table}.{source}' is missing; values for '{target}' are left out "
            "or the rows needing it are left out by the plan.",
            table,
            column_name=source,
        )


def _validate_rows(connection: sqlite3.Connection, runner: CheckRunner, table: str, rule: TableRule) -> None:
    specs = TARGET_MODEL_FIELDS.get(rule.target_model or "", {})
    schema = runner.column_types.get(table, {})
    secret_names = runner.secret_names.get(table, set())
    columns = {row[0] for row in connection.execute(
        "SELECT column_name FROM dump_columns WHERE table_name=?", (table,)
    )}
    checks: list[tuple[str, FieldRule, FieldSpec, str, bool, bool]] = []
    for item in rule.fields:
        if item.source in secret_names or item.source not in columns:
            continue
        spec = specs.get(item.target)
        if spec is None:
            continue
        source_type = schema.get(item.source, "text")
        translated = item.translated or (source_type == "json" and spec.type in ("char", "text", "html"))
        if item.special == "bool_to_kind":
            spec = FieldSpec("boolean")
        checks.append((item.source, item, spec, source_type, item.kind in ("many2one", "many2many"), translated))
    cursor = connection.execute(
        "SELECT odoo_id,data_json FROM staged_rows WHERE table_name=? ORDER BY row_no", (table,)
    )
    for odoo_id, data_json in cursor:
        values = json.loads(data_json)
        for source, item, spec, source_type, is_link, translated in checks:
            raw = values.get(source)
            if raw is None or raw == "":
                continue
            if is_link:
                if parse_link_id(raw) == -1:
                    _row_issue(connection, table, odoo_id, source, "invalid_link_value",
                               f"link column '{source}' is not a positive integer record id")
                continue
            if translated:
                text, others, error = decode_translated(raw, force=True)
                if error:
                    _row_issue(connection, table, odoo_id, source, "translation_invalid",
                               f"column '{source}' has no usable English translation ({error})")
                    continue
                if others:
                    runner.translation_others[(table, source)] = runner.translation_others.get((table, source), 0) + others
                raw = "" if text is None else text
                source_type = "text"
                if raw == "":
                    continue
            prepared = prepare_value(raw, spec, item.target, source_type=source_type)
            if not prepared.ok:
                _row_issue(connection, table, odoo_id, source, prepared.error_kind,
                           f"column '{source}' -> '{item.target}': {prepared.message}")


def _row_issue(connection: sqlite3.Connection, table: str, odoo_id: int | None, column: str, kind: str, message: str) -> None:
    add_issue(connection, "warning", kind, f"{table}#{odoo_id}: {message}", table, odoo_id, column)


def _validate_specials(connection: sqlite3.Connection, runner: CheckRunner) -> None:
    if "product_template" in runner.schemas:
        spec_type = TARGET_MODEL_FIELDS["product.product"]["type"]
        number_fields = {
            "list_price": TARGET_MODEL_FIELDS["product.product"]["list_price"],
            "weight": TARGET_MODEL_FIELDS["product.product"]["weight"],
            "volume": TARGET_MODEL_FIELDS["product.product"]["volume"],
        }
        for odoo_id, data_json in _rows_with_ids(connection, "product_template"):
            values = json.loads(data_json)
            raw_type = values.get("type")
            if raw_type not in (None, ""):
                prepared = prepare_value(raw_type, spec_type, "type")
                if not prepared.ok:
                    _row_issue(connection, "product_template", odoo_id, "type", prepared.error_kind,
                               f"column 'type' -> 'type': {prepared.message}")
            for column, spec in number_fields.items():
                raw = values.get(column)
                if raw not in (None, ""):
                    prepared = prepare_value(raw, spec, column)
                    if not prepared.ok:
                        _row_issue(connection, "product_template", odoo_id, column, prepared.error_kind,
                                   f"column '{column}': {prepared.message}")
            raw_name = values.get("name")
            if raw_name not in (None, ""):
                text, others, error = decode_translated(raw_name, force=True)
                if error:
                    _row_issue(connection, "product_template", odoo_id, "name", "translation_invalid",
                               "column 'name' has no usable English translation")
                elif others:
                    key = ("product_template", "name")
                    runner.translation_others[key] = runner.translation_others.get(key, 0) + others
    for (table, column), count in runner.translation_others.items():
        add_issue(
            connection,
            "notice",
            "other_translations",
            f"'{table}.{column}': {count} non-English translation value(s) are left out; only English is carried.",
            table,
            column_name=column,
        )


def _rows_with_ids(connection: sqlite3.Connection, table: str):
    if connection.execute("SELECT 1 FROM dump_tables WHERE name=?", (table,)).fetchone() is None:
        return
    cursor = connection.execute(
        "SELECT odoo_id,data_json FROM staged_rows WHERE table_name=? ORDER BY row_no", (table,)
    )
    yield from cursor


def _unknown_warnings(connection: sqlite3.Connection, metadata: Metadata) -> None:
    unknown_tables = connection.execute(
        "SELECT name,nonempty_rows FROM dump_tables WHERE status='unknown' ORDER BY name"
    ).fetchall()
    for table, nonempty in unknown_tables:
        if nonempty:
            add_issue(
                connection,
                "warning",
                "unknown_values",
                f"unknown table '{table}' holds values in {nonempty} row(s); plan may match it to a Strata model, "
                "otherwise its rows are written to not_carried.",
                table,
            )
    unknown_columns = connection.execute(
        """
        SELECT c.table_name,c.column_name,COALESCE(s.value_count,0)
        FROM dump_columns c
        LEFT JOIN dump_tables t ON t.name=c.table_name
        LEFT JOIN column_stats s ON s.table_name=c.table_name AND s.column_name=c.column_name
        WHERE c.group_name='unknown' AND t.status!='unknown'
        ORDER BY c.table_name,c.position
        """
    ).fetchall()
    for table, column, count in unknown_columns:
        if count:
            add_issue(
                connection,
                "warning",
                "unknown_values",
                f"unknown column '{table}.{column}' holds values in {count} row(s); plan may match it to a "
                "Strata field, otherwise its values are written to not_carried.",
                table,
                column_name=column,
            )


def _connection_column(connection: sqlite3.Connection, table: str, column: str) -> tuple[str, str] | None:
    row = connection.execute(
        "SELECT table_name,column_name FROM dump_columns WHERE table_name=? AND column_name=?", (table, column)
    ).fetchone()
    return (row[0], row[1]) if row else None


def _collect_link_specs(
    connection: sqlite3.Connection, runner: CheckRunner, metadata: Metadata
) -> dict[str, set[tuple[str, str]]]:
    specs: dict[str, set[tuple[str, str]]] = {}
    for table, rule in TABLES.items():
        for item in rule.fields:
            if item.kind in ("many2one", "many2many") and item.target_table:
                if connection.execute(
                    "SELECT 1 FROM dump_columns WHERE table_name=? AND column_name=?", (table, item.source)
                ).fetchone():
                    specs.setdefault(table, set()).add((item.source, item.target_table))
    for foreign in runner.foreign_keys:
        if _connection_column(connection, foreign.table, foreign.column):
            specs.setdefault(foreign.table, set()).add((foreign.column, foreign.target_table))
    for (table, column), record in metadata.field_by_key.items():
        if str(record.get("ttype") or "") == "many2one":
            target = str(record.get("relation") or "").replace(".", "_")
            # Some models keep their rows under another name (ir.actions.server: ir_act_server) or in none;
            # those links are checked through the dump's own foreign keys above.
            if target in runner.schemas and _connection_column(connection, table, column):
                specs.setdefault(table, set()).add((column, target))
    return specs


def check_links(connection: sqlite3.Connection, runner: CheckRunner, metadata: Metadata) -> None:
    """Record every link and list the ones whose target row is not in the dump."""
    specs = _collect_link_specs(connection, runner, metadata)
    for table, links in specs.items():
        columns = sorted(links)
        cursor = connection.execute(
            "SELECT odoo_id,data_json FROM staged_rows WHERE table_name=? ORDER BY row_no", (table,)
        )
        for odoo_id, data_json in cursor:
            if odoo_id is None:
                continue
            values = json.loads(data_json)
            for column, target_table in columns:
                raw = values.get(column)
                if raw is None or raw == "" or is_secret_column(table, column):
                    continue
                target_id = parse_link_id(raw)
                if target_id == -1:
                    continue  # the value check already names this bad link value
                connection.execute(
                    "INSERT INTO links(source_table,source_id,column_name,target_table,target_id) VALUES(?,?,?,?,?)",
                    (table, odoo_id, column, target_table, target_id),
                )
        connection.commit()
    connection.execute(
        """
        INSERT INTO broken_links(source_table,source_id,column_name,target_table,target_id)
        SELECT l.source_table,l.source_id,l.column_name,l.target_table,l.target_id
        FROM links l
        WHERE NOT EXISTS (
            SELECT 1 FROM staged_rows r WHERE r.table_name=l.target_table AND r.odoo_id=l.target_id
        )
        """
    )
    for source_table, source_id, column, target_table, target_id in connection.execute(
        "SELECT source_table,source_id,column_name,target_table,target_id FROM broken_links ORDER BY source_table,source_id,column_name"
    ):
        add_issue(
            connection,
            "warning",
            "broken_link",
            f"{source_table}#{source_id} column '{column}' points to missing {target_table}#{target_id}",
            source_table,
            source_id,
            column,
        )
    connection.commit()


def check_loops(connection: sqlite3.Connection) -> None:
    """Find loops in every parent_id link without holding a whole table in memory."""
    parent_tables = [
        row[0]
        for row in connection.execute(
            "SELECT DISTINCT source_table FROM links "
            "WHERE column_name='parent_id' AND target_table=source_table ORDER BY source_table"
        )
    ]
    connection.execute(
        "CREATE TEMP TABLE IF NOT EXISTS loop_walk_done(table_name TEXT, odoo_id INTEGER, PRIMARY KEY(table_name,odoo_id))"
    )
    for table in parent_tables:
        where = "table_name=? AND odoo_id IS NOT NULL"
        cursor = connection.execute(f"SELECT odoo_id FROM staged_rows WHERE {where} ORDER BY odoo_id", (table,))
        for (start_id,) in cursor:
            if connection.execute(
                "SELECT 1 FROM loop_walk_done WHERE table_name=? AND odoo_id=?", (table, start_id)
            ).fetchone():
                continue
            local: list[int] = []
            local_set: set[int] = set()
            current: int | None = start_id
            while current is not None and current not in local_set:
                if connection.execute(
                    "SELECT 1 FROM loop_walk_done WHERE table_name=? AND odoo_id=?", (table, current)
                ).fetchone():
                    break
                local_set.add(current)
                local.append(current)
                row = connection.execute(
                    "SELECT data_json FROM staged_rows WHERE table_name=? AND odoo_id=?", (table, current)
                ).fetchone()
                if row is None:
                    current = None
                    break
                parent = parse_link_id(json.loads(row[0]).get("parent_id"))
                current = parent if parent and parent > 0 else None
            if current is not None and current in local_set:
                cycle = local[local.index(current) :]
                for member in cycle:
                    connection.execute(
                        "INSERT OR IGNORE INTO loop_nodes(table_name,odoo_id) VALUES(?,?)", (table, member)
                    )
                add_issue(
                    connection,
                    "warning",
                    "parent_loop",
                    f"parent links loop in table '{table}' through ids {cycle}; those parent links are left out.",
                    table,
                    cycle[0],
                    "parent_id",
                )
            connection.executemany(
                "INSERT OR IGNORE INTO loop_walk_done(table_name,odoo_id) VALUES(?,?)",
                [(table, member) for member in local],
            )
        connection.commit()


def note_unread(connection: sqlite3.Connection, backup: SafeBackup) -> None:
    """Say once what a backup without a manifest (Odoo.sh's) holds beside the dump and the files, and that files are missing."""
    if backup.extras:
        add_issue(
            connection,
            "notice",
            "extra_archive_entry",
            f"{len(backup.extras)} other files of the zip (logs, sessions and the like, the first: "
            f"'{backup.extras[0]}') are not read and not imported.",
        )
    if not any(entry.name.startswith("filestore/") for entry in backup.entries):
        add_issue(
            connection,
            "warning",
            "no_files",
            "the backup holds no filestore folder: pictures and attachments stay behind. A backup downloaded "
            "with its filestore brings them.",
            "ir_attachment",
        )


def check_files(connection: sqlite3.Connection, backup: SafeBackup) -> None:
    """Hash every filestore file and compare names, checksums and attachment sizes."""
    files_by_relative: dict[str, dict] = {}
    files_by_base: dict[str, list[dict]] = {}
    if not backup.manifest:
        note_unread(connection, backup)
    for entry in backup.entries:
        if entry.is_directory or entry.name in ("manifest.json", "dump.sql"):
            continue
        if entry.name.startswith("filestore/checklist/"):
            continue  # empty marks of Odoo's own clean-up: which files to look at next, never a file of anybody
        if entry.name.startswith("filestore/"):
            import hashlib

            sha1 = hashlib.sha1()
            sha256 = hashlib.sha256()
            size = 0
            try:
                for chunk in backup.entry_chunks(entry.name):
                    sha1.update(chunk)
                    sha256.update(chunk)
                    size += len(chunk)
            except BackupError as error:
                add_issue(connection, "error", "archive_error", str(error), "ir_attachment")
                continue
            relative = entry.name[len("filestore/") :]
            base = relative.rsplit("/", 1)[-1]
            digest1 = sha1.hexdigest()
            digest256 = sha256.hexdigest()
            record = {
                "entry": entry.name,
                "relative": relative,
                "base": base,
                "size": size,
                "sha1": digest1,
                "sha256": digest256,
                "linked": False,
                "status": "ok",
                "reason": "",
            }
            if not re.match(r"^[0-9a-fA-F]{40}$", base) or base.lower() != digest1:
                record["status"] = "changed"
                record["reason"] = "file name is not the SHA-1 of its bytes"
                add_issue(
                    connection,
                    "error",
                    "file_hash_mismatch",
                    f"filestore file '{relative}' is not named after the SHA-1 of its content (name/hash differs)",
                    "ir_attachment",
                    column_name="store_fname",
                )
            files_by_relative[relative] = record
            files_by_base.setdefault(base.lower(), []).append(record)
        else:
            # Every other entry is still read so its zip checksum and declared size are checked.
            try:
                for _chunk in backup.entry_chunks(entry.name):
                    pass
            except BackupError as error:
                add_issue(connection, "error", "archive_error", str(error))
            relative = entry.name
            add_issue(
                connection,
                "notice",
                "extra_archive_entry",
                f"archive entry '{relative}' is outside manifest.json, dump.sql and filestore/; it is not imported.",
            )
    if "ir_attachment" not in {
        row[0] for row in connection.execute("SELECT name FROM dump_tables").fetchall()
    }:
        for record in files_by_relative.values():
            record["status"] = "unnamed"
            record["reason"] = "no attachment table in the backup names this file"
            add_issue(
                connection,
                "warning",
                "unnamed_file",
                f"filestore file '{record['relative']}' is named by no ir_attachment row.",
                "ir_attachment",
            )
    attachments = []
    if connection.execute("SELECT 1 FROM dump_tables WHERE name='ir_attachment'").fetchone():
        for odoo_id, data_json in _rows_with_ids(connection, "ir_attachment"):
            values = json.loads(data_json)
            attachments.append(
                {
                    "id": odoo_id,
                    "name": str(values.get("name") or ""),
                    "res_model": str(values.get("res_model") or ""),
                    "res_field": str(values.get("res_field") or ""),
                    "res_id": _safe_int(values.get("res_id")),
                    "store_fname": str(values.get("store_fname") or ""),
                    "checksum": str(values.get("checksum") or ""),
                    "file_size": _safe_int(values.get("file_size")),
                    "type": str(values.get("type") or ""),
                    "url": str(values.get("url") or ""),
                    "status": "",
                    "reason": "",
                }
            )
    files_by_base_lower = {key.lower(): value for key, value in files_by_base.items()}
    for attachment in attachments:
        status, reason = "ok", ""
        store = attachment["store_fname"]
        target_record = None
        if store:
            relative = store.lstrip("/")
            if relative in files_by_relative:
                target_record = files_by_relative[relative]
            else:
                base = relative.rsplit("/", 1)[-1].lower()
                candidates = files_by_base_lower.get(base, [])
                if len(candidates) == 1:
                    target_record = candidates[0]
            if target_record is None:
                status, reason = "missing", "the filestore file named by store_fname is missing"
                if backup.manifest or files_by_relative:  # of a backup without any file it is said once (note_unread)
                    add_issue(
                        connection,
                        # Odoo's own backup holds every file there is; a copy from Odoo.sh may lack some, and they stay behind
                        "error" if backup.manifest else "warning",
                        "missing_file",
                        f"ir_attachment#{attachment['id']} names filestore file '{relative}', which is missing",
                        "ir_attachment",
                        attachment["id"],
                        "store_fname",
                    )
            else:
                target_record["linked"] = True
                expected_checksum = attachment["checksum"].lower()
                if not expected_checksum:
                    add_issue(
                        connection,
                        "warning",
                        "missing_checksum",
                        f"ir_attachment#{attachment['id']} has no checksum to compare with its file",
                        "ir_attachment",
                        attachment["id"],
                        "checksum",
                    )
                elif expected_checksum != target_record["sha1"]:
                    status, reason = "changed", "content SHA-1 differs from ir_attachment.checksum"
                    add_issue(
                        connection,
                        "error",
                        "file_checksum_mismatch",
                        f"ir_attachment#{attachment['id']} checksum differs from its filestore file's SHA-1",
                        "ir_attachment",
                        attachment["id"],
                        "checksum",
                    )
                    target_record["status"] = "changed"
                    target_record["reason"] = "content differs from ir_attachment.checksum"
                if attachment["file_size"] is not None and attachment["file_size"] != target_record["size"]:
                    status, reason = (status if status != "ok" else "changed"), "size differs from ir_attachment.file_size"
                    add_issue(
                        connection,
                        "error",
                        "file_size_mismatch",
                        f"ir_attachment#{attachment['id']} file_size differs from its filestore file's real size",
                        "ir_attachment",
                        attachment["id"],
                        "file_size",
                    )
                    target_record["status"] = "changed"
                    target_record["reason"] = "real size differs from ir_attachment.file_size"
        elif attachment["type"] == "url" or attachment["url"]:
            status, reason = "external", "URL attachment; no filestore bytes are carried"
        else:
            status, reason = "no_file", "attachment has no store_fname"
            add_issue(
                connection,
                "warning",
                "attachment_without_file",
                f"ir_attachment#{attachment['id']} has no filestore file and is not a URL attachment",
                "ir_attachment",
                attachment["id"],
                "store_fname",
            )
        connection.execute(
            "INSERT OR REPLACE INTO attachments(id,name,res_model,res_field,res_id,store_fname,checksum,file_size,"
            "type,url,status,reason) VALUES(?,?,?,?,?,?,?,?,?,?,?,?)",
            (
                attachment["id"],
                attachment["name"],
                attachment["res_model"],
                attachment["res_field"],
                attachment["res_id"],
                store,
                attachment["checksum"].lower(),
                attachment["file_size"],
                attachment["type"],
                attachment["url"],
                status,
                reason,
            ),
        )
    for record in files_by_relative.values():
        if not record["linked"]:
            record["status"] = "unnamed" if record["status"] == "ok" else record["status"]
            record["reason"] = record["reason"] or "no ir_attachment row names this file"
            add_issue(
                connection,
                "warning",
                "unnamed_file",
                f"filestore file '{record['relative']}' is named by no ir_attachment row.",
                "ir_attachment",
                column_name="store_fname",
            )
        connection.execute(
            "INSERT OR REPLACE INTO archive_files(entry_name,relative_name,base_name,size,sha1,sha256,status,reason) "
            "VALUES(?,?,?,?,?,?,?,?)",
            (
                record["entry"],
                record["relative"],
                record["base"],
                record["size"],
                record["sha1"],
                record["sha256"],
                record["status"],
                record["reason"],
            ),
        )
    connection.commit()


def run_check(backup_path: str, work: str, progress=None) -> int:
    """Check a backup into a work folder, write reports, and return the command exit code."""
    from .not_carried import rewrite_not_carried
    from .report import write_reports

    if progress:
        progress("Opening and validating the zip backup")
    connection = reset_staging(work)
    backup: SafeBackup | None = None
    try:
        backup = open_backup(backup_path)
        set_meta(connection, "backup_sha256", backup.sha256)
        set_meta(connection, "backup_path", os.path.abspath(backup_path))
        set_meta(connection, "backup_name", os.path.basename(backup_path))
        set_meta(connection, "manifest_version", backup.version)
        set_meta(connection, "manifest_json", json.dumps(backup.manifest, ensure_ascii=False))
        set_meta(connection, "archive_entry_count", len(backup.entries))
        runner = CheckRunner(connection, backup)
        if progress:
            progress("Reading dump.sql in a streaming parser (nothing is executed)")
        callbacks = DumpCallbacks(
            on_create_table=runner.on_create_table,
            on_foreign_key=runner.on_foreign_key,
            on_copy_header=runner.on_copy_header,
            on_copy_row=runner.on_copy_row,
            on_copy_end=runner.on_copy_end,
            on_skip_statement=runner.on_skip_statement,
        )
        summary: ParseSummary | None = None
        try:
            summary = parse_dump(backup.dump_lines(), callbacks)
        except DumpRefused as error:
            add_issue(connection, "error", "unsupported_dump", str(error))
        except BackupError as error:
            add_issue(connection, "error", "archive_error", str(error))
        if summary is not None:
            set_meta(connection, "parse_skipped_statements", summary.skipped_statements)
            set_meta(connection, "parse_rows", summary.rows)
            set_meta(connection, "parse_statement_kinds", json.dumps(summary.statement_kinds))
            if not summary.last_nonempty_line or "PostgreSQL database dump complete" not in summary.last_nonempty_line:
                add_issue(
                    connection,
                    "error",
                    "dump_cut_off",
                    "dump.sql is cut off: it does not end with '-- PostgreSQL database dump complete'.",
                )
            if "product_template" in runner.schemas:
                template_names = {row[0] for row in connection.execute(
                    "SELECT column_name FROM dump_columns WHERE table_name='product_template'"
                )}
                for required_column in ("name", "type", "categ_id", "uom_id"):
                    if required_column not in template_names:
                        add_issue(
                            connection,
                            "warning",
                            "missing_column",
                            f"expected column 'product_template.{required_column}' is missing; product variants "
                            "that depend on it are left out by the plan.",
                            "product_template",
                            column_name=required_column,
                        )
            for message in summary.errors:
                add_issue(connection, "error", "dump_error", message)
        runner.finish_staging()
        if not backup.version:
            modules = [
                (str(row.get("name") or ""), str(row.get("latest_version") or ""))
                for row in _rows(connection, "ir_module_module")
            ]
            backup.version = version_in_dump(modules)
            set_meta(connection, "manifest_version", backup.version)
        if progress:
            progress("Classifying tables and columns from ir_model metadata")
        metadata = _metadata_for(connection)
        classify(connection, metadata, runner)
        if progress:
            progress("Validating typed values, links and parent loops")
        for table, rule in TABLES.items():
            if rule.mode in ("carried", "matched_only") and rule.special != "product_variant":
                if connection.execute("SELECT 1 FROM dump_tables WHERE name=?", (table,)).fetchone():
                    _validate_rows(connection, runner, table, rule)
        _validate_specials(connection, runner)
        _unknown_warnings(connection, metadata)
        check_links(connection, runner, metadata)
        check_loops(connection)
        if progress:
            progress("Hashing filestore files and checking attachments")
        check_files(connection, backup)
        set_meta(connection, "check_complete", "1")
        set_meta(connection, "check_had_errors", "0")
        connection.commit()
        rewrite_not_carried(connection, work)
        errors, warnings = count_issues(connection)
        set_meta(connection, "check_errors", errors)
        set_meta(connection, "check_warnings", warnings)
        set_meta(connection, "check_accepted", "1" if errors == 0 else "0")
        set_meta(connection, "check_exit_code", "0" if errors == 0 and warnings == 0 else "1")
        last_issue = connection.execute("SELECT COALESCE(MAX(id),0) FROM issues").fetchone()[0]
        set_meta(connection, "check_last_issue_id", int(last_issue))
        connection.commit()
        if progress:
            progress("Writing report.html and report.json")
        write_reports(connection, work, "check")
        return int(get_meta(connection, "check_exit_code", "1"))
    except BackupError as error:
        add_issue(connection, "error", "backup_error", str(error))
        set_meta(connection, "check_complete", "1")
        set_meta(connection, "check_errors", "1")
        set_meta(connection, "check_warnings", "0")
        set_meta(connection, "check_accepted", "0")
        set_meta(connection, "check_exit_code", "1")
        connection.commit()
        write_reports(connection, work, "check")
        return 1
    finally:
        if backup is not None:
            backup.close()
        connection.close()
