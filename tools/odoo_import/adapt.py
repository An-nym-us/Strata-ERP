"""Rows Strata keeps in another shape than Odoo: a price or a vendor's price for a whole product becomes one for each of its variants."""

from __future__ import annotations

import json
import sqlite3
from typing import TYPE_CHECKING

from .values import parse_decimal, parse_link_id

if TYPE_CHECKING:
    from .plan import PlanContext


def variants_by_template(connection: sqlite3.Connection) -> dict[int, list[int]]:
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


def _products_of(ctx: PlanContext, row: dict) -> list[int]:
    """The product a price is for, or all variants of its template; none where it does not go along."""
    own = parse_link_id(row.get("product_id"))
    if own:
        return [own] if ctx.resolve_link_target("product_product", own) else []
    return ctx.variants().get(parse_link_id(row.get("product_tmpl_id")) or 0, [])


def _price_rule(ctx: PlanContext, row: dict) -> list[dict] | str:
    row = dict(row)
    if row.get("compute_price") != "fixed":
        if row.get("base") == "standard_price":
            return "a price worked out from the cost; Strata works prices out from the sales price or another pricelist"
        if row.get("compute_price") == "percentage":  # nothing but the discount counts
            row["price_discount"] = row.get("percent_price")
            row.update(dict.fromkeys(("price_round", "price_surcharge", "price_min_margin", "price_max_margin")))
        discount = parse_decimal(str(row.get("price_discount") or "0"))
        if discount is None:
            return "its discount is no number"
        row["compute_price"] = "discount" if discount >= 0 else "markup"
        row["price_discount"] = str(max(discount, 0))
        row["price_markup"] = str(max(-discount, 0))
    if row.get("applied_on") in ("3_global", "2_product_category"):
        return [row]
    return [
        {**row, "applied_on": "0_product_variant", "product_id": str(product)} for product in _products_of(ctx, row)
    ] or "its product is not carried"


def _vendor_price(ctx: PlanContext, row: dict) -> list[dict] | str:
    # The unit stood on the product up to 18, and stands on the price itself since.
    unit = row.get("product_uom_id") or ctx.purchase_units().get(parse_link_id(row.get("product_tmpl_id")) or 0)
    return [
        {**row, "product_id": str(product), "uom_id": unit} for product in _products_of(ctx, row)
    ] or "its product is not carried"


_ADAPTED = {"price_rule": _price_rule, "vendor_price": _vendor_price}


def adapted_rows(ctx: PlanContext, special: str, row: dict) -> list[dict] | str:
    """The rows one of Odoo's becomes, or why it stays behind."""
    adapt = _ADAPTED.get(special)
    return adapt(ctx, row) if adapt else [row]


def purchase_units(connection: sqlite3.Connection) -> dict[int, object]:
    """The unit each product template is bought in."""
    units: dict[int, object] = {}
    for template_id, data_json in connection.execute(
        "SELECT odoo_id,data_json FROM staged_rows WHERE table_name='product_template'"
    ):
        row = json.loads(data_json)
        units[template_id] = row.get("uom_po_id") or row.get("uom_id")
    return units
