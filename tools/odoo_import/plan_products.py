"""Fold Odoo product templates and variants into one Strata product row per variant."""

from __future__ import annotations

import json

from .checks import _safe_int
from .mapping import TARGET_MODEL_FIELDS
from .plan import PlanContext, _store_plan_table
from .rules import FieldSpec
from .staging import add_issue, dumps
from .values import PreparedValue, decode_translated, parse_link_id, prepare_value


def _variant_attributes(ctx: PlanContext) -> dict[int, list[str]]:
    """Map product_product id to translated attribute value names from Odoo 18's variant helpers."""
    connection = ctx.connection
    table_names = {row[0] for row in connection.execute("SELECT name FROM dump_tables")}
    if not {"product_variant_combination", "product_template_attribute_value", "product_attribute_value"} <= table_names:
        return {}
    def rows(table: str) -> list[tuple[int | None, dict]]:
        return [
            (_safe_int(row[0]), json.loads(row[1]))
            for row in connection.execute(
                "SELECT odoo_id,data_json FROM staged_rows WHERE table_name=? ORDER BY row_no", (table,)
            )
        ]
    ptav = {odoo_id: values for odoo_id, values in rows("product_template_attribute_value") if odoo_id is not None}
    pav = {odoo_id: values for odoo_id, values in rows("product_attribute_value") if odoo_id is not None}
    combos: dict[int, list[int]] = {}
    for _odoo_id, values in rows("product_variant_combination"):
        variant_id = parse_link_id(values.get("product_product_id"))
        ptav_id = parse_link_id(values.get("product_template_attribute_value_id"))
        if variant_id and variant_id > 0 and ptav_id and ptav_id > 0:
            combos.setdefault(variant_id, []).append(ptav_id)
    result: dict[int, list[str]] = {}
    for variant_id, ptav_ids in combos.items():
        names: list[tuple[int, int, str]] = []
        for ptav_id in ptav_ids:
            link = ptav.get(ptav_id) or {}
            pav_id = parse_link_id(link.get("product_attribute_value_id"))
            value = pav.get(pav_id or 0) or {}
            raw_name = value.get("name")
            if raw_name is None or raw_name == "":
                continue
            text, others, error = decode_translated(raw_name, force=True)
            if error or text is None:
                add_issue(connection, "warning", "translation_invalid",
                          f"product_attribute_value#{pav_id} has no usable English name for a product name",
                          "product_attribute_value", pav_id, "name")
                continue
            if others:
                key = ("product_attribute_value", "name")
                ctx.other_translations[key] = ctx.other_translations.get(key, 0) + others
            attribute_id = parse_link_id(value.get("attribute_id")) or 0
            names.append((attribute_id, pav_id or 0, text))
        result[variant_id] = [name for _aid, _pid, name in sorted(names)]
    return result


def _product_template_columns(ctx: PlanContext) -> dict[str, str]:
    return {
        row[0]: row[1]
        for row in ctx.connection.execute(
            "SELECT column_name,sql_type FROM dump_columns WHERE table_name='product_template'"
        )
    }


def _text_for_product(
    ctx: PlanContext, raw: object, column_type: str, target: str, spec: FieldSpec
) -> PreparedValue:
    if raw is None:
        return PreparedValue("")
    text = str(raw)
    if column_type in ("json", "jsonb") or text.lstrip().startswith("{"):
        decoded, _others, error = decode_translated(text, force=False)
        if error:
            return PreparedValue("", "translation_invalid", f"field '{target}' has no usable English translation")
        text = "" if decoded is None else decoded
    return prepare_value(text, spec, target)


def _build_product_rows(ctx: PlanContext, table: str, target_model: str) -> None:
    connection = ctx.connection
    if not connection.execute("SELECT 1 FROM dump_tables WHERE name='product_template'").fetchone():
        reason = "the backup has no product_template table; variants have no template values to become products."
        _store_plan_table(connection, table, "left_out", target_model, reason, 90, "left_out", "")
        return
    if not ctx.can_write("product.product"):
        _store_plan_table(connection, table, "left_out", target_model,
                          "this API key's user may not create or change product.product.", 90, "left_out", "")
        return
    specs = TARGET_MODEL_FIELDS["product.product"]
    template_columns = _product_template_columns(ctx)
    attrs = _variant_attributes(ctx)
    accepted = 0
    for row_no, odoo_id, data_json in connection.execute(
        "SELECT row_no,odoo_id,data_json FROM staged_rows WHERE table_name=? ORDER BY row_no", (table,)
    ):
        if odoo_id is None:
            connection.execute("INSERT OR REPLACE INTO left_out_rows(table_name,odoo_id,row_no,reason) VALUES(?,?,?,?)",
                               (table, None, row_no, "row has no usable integer id"))
            continue
        variant = json.loads(data_json)
        template_id = parse_link_id(variant.get("product_tmpl_id"))
        if not template_id or template_id < 0:
            reject = "variant has no usable product_tmpl_id"
        else:
            template_row = connection.execute(
                "SELECT data_json FROM staged_rows WHERE table_name='product_template' AND odoo_id=?", (template_id,)
            ).fetchone()
            if template_row is None:
                reject = f"product template #{template_id} is missing"
            else:
                template = json.loads(template_row[0])
                reject, cells, links, omitted = _product_cells(ctx, odoo_id, variant, template, attrs, specs, template_columns)
        if reject:
            connection.execute("INSERT OR REPLACE INTO left_out_rows(table_name,odoo_id,row_no,reason) VALUES(?,?,?,?)",
                               (table, odoo_id, row_no, reject))
            add_issue(connection, "warning", "row_left_out",
                      f"{table}#{odoo_id} is left out of upload: {reject}", table, odoo_id)
            continue
        if omitted:
            connection.execute("INSERT INTO left_out_values(table_name,odoo_id,reason,values_json) VALUES(?,?,?,?)",
                               (table, odoo_id, "optional link values could not be carried", dumps(omitted)))
        connection.execute(
            "INSERT OR REPLACE INTO upload_rows(table_name,odoo_id,row_no,external_id,target_model,fields_json,"
            "links_json,order_key,existing_server_id,state) VALUES(?,?,?,?,?,?,?,0,NULL,'pending')",
            (table, odoo_id, row_no, f"odoo_import.{table}_{odoo_id}", target_model, dumps(cells), dumps(links)),
        )
        accepted += 1
    if accepted == 0:
        _store_plan_table(connection, table, "left_out", target_model,
                          "no product variant could be built from its template and carried fields.", 90, "left_out", "")


def _add_goods_details(ctx: PlanContext, odoo_id: int, variant: dict, template: dict, cells: dict[str, str]) -> str:
    """Barcode, days to deliver and how the product is counted, where the server has a field for it; else the problem's words."""
    wanted = {"barcode": variant.get("barcode"), "sale_delay": template.get("sale_delay")}
    if cells["type"] == "consu" and template.get("is_storable") not in (None, ""):
        tracking = {"lot": "lot", "serial": "serial"}.get(str(template.get("tracking") or ""), "quantity")
        wanted["store_by"] = tracking if str(template["is_storable"]) == "t" else "untracked"
    for target, raw in wanted.items():
        if raw in (None, ""):
            continue
        spec = ctx.spec("product.product", target)
        if spec is None and target == "store_by" and raw in ("quantity", "untracked"):
            # Lots are off for this key's user: whether the product is counted at all has a field of its own.
            target, raw = "is_storable", "t" if raw == "quantity" else "f"
            spec = ctx.spec("product.product", target)
        if spec is None:
            add_issue(ctx.connection, "warning", "value_left_out",
                      f"product_product#{odoo_id}: the server shows no field '{target}' to this key; its value is left out"
                      + (". Switch on Lots & Serial Numbers in Inventory's settings, and plan again" if target == "store_by" else ""),
                      "product_product", odoo_id, target)
            continue
        prepared = prepare_value(raw, spec, target)
        if not prepared.ok:
            return prepared.message
        cells[target] = prepared.cell
    return ""


def _product_cells(
    ctx: PlanContext,
    odoo_id: int,
    variant: dict,
    template: dict,
    attrs: dict[int, list[str]],
    specs: dict[str, FieldSpec],
    template_columns: dict[str, str],
) -> tuple[str, dict[str, str], list[dict], dict[str, object]]:
    connection = ctx.connection
    cells: dict[str, str] = {}
    links: list[dict] = []
    omitted: dict[str, object] = {}
    raw_name = template.get("name")
    if raw_name is None or raw_name == "":
        return "product template has no name", {}, [], {}
    base, others, error = decode_translated(str(raw_name), force=True)
    if error or base is None or base == "":
        return "product template name has no usable English translation", {}, [], {}
    if others:
        key = ("product_template", "name")
        ctx.other_translations[key] = ctx.other_translations.get(key, 0) + others
    attribute_names = attrs.get(odoo_id, [])
    name = base + (f" ({', '.join(attribute_names)})" if attribute_names else "")
    prepared = prepare_value(name, specs["name"], "name")
    if not prepared.ok:
        return prepared.message, {}, [], {}
    cells["name"] = prepared.cell
    raw_type = template.get("type")
    if raw_type is None or raw_type == "":
        return "template has no product type", {}, [], {}
    if "type" not in template_columns:
        return "source column 'type' is missing from product_template", {}, [], {}
    prepared = prepare_value(str(raw_type), specs["type"], "type")
    if not prepared.ok:
        return prepared.message, {}, [], {}
    cells["type"] = prepared.cell
    for target, source_key, table_name in (
        ("categ_id", "categ_id", "product_category"),
        ("uom_id", "uom_id", "uom_uom"),
    ):
        if source_key not in template_columns:
            return f"source column '{source_key}' is missing from product_template", {}, [], {}
        target_id = parse_link_id(template.get(source_key))
        if not target_id or target_id < 0:
            return f"product template has no required {target}", {}, [], {}
        if not connection.execute(
            "SELECT 1 FROM upload_rows WHERE table_name=? AND odoo_id=?", (table_name, target_id)
        ).fetchone():
            return f"required {target} row {table_name}#{target_id} is not carried", {}, [], {}
        links.append({"field": target, "table": table_name, "odoo_id": target_id, "multiple": False})
    code = variant.get("default_code")
    if code in (None, ""):
        code = template.get("default_code")
    prepared = prepare_value(code, specs["default_code"], "default_code")
    if not prepared.ok:
        return prepared.message, {}, [], {}
    cells["default_code"] = prepared.cell
    raw_price = template.get("list_price")
    if raw_price in (None, ""):
        cells["list_price"] = ctx.default_for("product.product", "list_price") or "1.0"
    else:
        prepared = prepare_value(raw_price, specs["list_price"], "list_price")
        if not prepared.ok:
            return prepared.message, {}, [], {}
        cells["list_price"] = prepared.cell
    for target in ("active", "sale_ok", "purchase_ok"):
        raw = template.get(target) if target != "active" else template.get("active")
        if target == "active":
            raw_variant = variant.get("active")
            values = [value for value in (raw, raw_variant) if value not in (None, "")]
            # active only if every explicitly stored active flag is true
            active = True
            for value in values:
                prepared_bool = prepare_value(value, FieldSpec("boolean"), target)
                if not prepared_bool.ok:
                    return prepared_bool.message, {}, [], {}
                if prepared_bool.cell != "true":
                    active = False
            cells["active"] = "true" if active else "false"
        else:
            if raw in (None, ""):
                cells[target] = ctx.default_for("product.product", target) or "true"
            else:
                prepared_bool = prepare_value(raw, FieldSpec("boolean"), target)
                if not prepared_bool.ok:
                    return prepared_bool.message, {}, [], {}
                cells[target] = prepared_bool.cell
    for target in ("description", "description_sale", "description_purchase"):
        raw = template.get(target)
        if raw in (None, ""):
            cells[target] = ""
        else:
            prepared = _text_for_product(
                ctx, raw, template_columns.get(target, "text"), target, specs[target]
            )
            if not prepared.ok:
                return prepared.message, {}, [], {}
            cells[target] = prepared.cell
    for target, default in (("weight", "0.0"), ("volume", "0.0")):
        # The variant's own is the true one; a template of several variants keeps 0.
        raw_value = variant.get(target)
        if raw_value in (None, ""):
            raw_value = template.get(target)
        if raw_value in (None, ""):
            cells[target] = ctx.default_for("product.product", target) or default
        else:
            prepared = prepare_value(raw_value, specs[target], target)
            if not prepared.ok:
                return prepared.message, {}, [], {}
            cells[target] = prepared.cell
    problem = _add_goods_details(ctx, odoo_id, variant, template, cells)
    if problem:
        return problem, {}, [], {}
    company_raw = template.get("company_id")
    company_id = parse_link_id(company_raw)
    if company_id and company_id > 0:
        if ctx.resolve_link_target("res_company", company_id):
            links.append({"field": "company_id", "table": "res_company", "odoo_id": company_id, "multiple": False})
        else:
            return (f"its company (res_company#{company_id}) is not on the server; without it every company "
                    "could see this product"), {}, [], {}
    elif company_id == -1:
        return "product template company_id is not an integer", {}, [], {}
    return "", cells, links, omitted
