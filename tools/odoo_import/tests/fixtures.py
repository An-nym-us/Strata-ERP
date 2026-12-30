"""Reusable synthetic Odoo 18 tables for importer tests (no real data or names)."""

from __future__ import annotations

import hashlib

from .helpers import Table, create_backup, filestore_file

IMAGE_BYTES = b"\x89PNG synthetic test image bytes\n"
ATTACHMENT_STORE, ATTACHMENT_SHA1, ATTACHMENT_BYTES = filestore_file(IMAGE_BYTES)
ATTACHMENT_SHA256 = hashlib.sha256(ATTACHMENT_BYTES).hexdigest()


def standard_tables() -> list[Table]:
    contact_name = '{"en_US":"Ada Example","fr_FR":"Ada Exemple"}'
    child_name = '{"en_US":"Child Example"}'
    return [
        Table("res_country", [("id", "integer"), ("name", "text"), ("code", "text")],
              [[1, "United States", "US"], [2, "Canada", "CA"]]),
        Table("res_country_state", [("id", "integer"), ("name", "text"), ("code", "text"), ("country_id", "integer")],
              [[1, "California", "CA", 1]]),
        Table("res_company", [("id", "integer"), ("name", "text")], [[1, "Demo Co"]]),
        Table("res_currency", [
            ("id", "integer"), ("name", "text"), ("full_name", "text"), ("symbol", "text"),
            ("rounding", "numeric"), ("active", "boolean"), ("position", "text"),
            ("currency_unit_label", "text"), ("currency_subunit_label", "text"),
        ], [
            [1, "USD", "US Dollar", "$", "0.01", "t", "before", "", ""],
            [2, "EUR", "Euro", "EUR", "0.01", "t", "after", "", ""],
        ]),
        Table("res_currency_rate", [
            ("id", "integer"), ("name", "date"), ("rate", "numeric"), ("currency_id", "integer"), ("company_id", "integer"),
        ], [[1, "2026-01-01", "1.25", 2, 1]]),
        Table("res_partner_category", [("id", "integer"), ("name", "text")], [[1, "VIP"]]),
        Table("res_partner", [
            ("id", "integer"), ("name", "jsonb"), ("type", "text"), ("email", "text"), ("phone", "text"),
            ("street", "text"), ("street2", "text"), ("zip", "text"), ("city", "text"), ("vat", "text"),
            ("lang", "text"), ("state_id", "integer"), ("country_id", "integer"), ("active", "boolean"),
            ("company_id", "integer"), ("parent_id", "integer"), ("is_company", "boolean"),
        ], [
            [1, contact_name, "contact", "ada@example.test", "", "", "", "", "", "", "en_US", 1, 1, "t", 1, None, "f"],
            [2, child_name, "contact", "child@example.test", "", "", "", "", "", "", "en_US", None, 1, "t", 1, 1, "t"],
        ]),
        Table("res_partner_res_partner_category_rel", [
            ("res_partner_id", "integer"), ("res_partner_category_id", "integer"),
        ], [[1, 1], [2, 1]]),
        Table("res_users", [
            ("id", "integer"), ("partner_id", "integer"), ("login", "text"), ("active", "boolean"),
            ("share", "boolean"), ("company_id", "integer"), ("password", "text"),
        ], [[1, 1, "ada", "t", "f", 1, "SECRET_HASH_MARKER_ABC"]]),
        Table("uom_category", [("id", "integer"), ("name", "text"), ("kind", "text")], [[1, "Units", "count"]]),
        Table("uom_uom", [
            ("id", "integer"), ("name", "text"), ("active", "boolean"), ("category_id", "integer"),
            ("factor", "numeric"), ("rounding", "numeric"),
        ], [[1, "Units", "t", 1, "1", "0.01"]]),
        Table("product_category", [
            ("id", "integer"), ("name", "text"), ("parent_id", "integer"), ("complete_name", "text"),
        ], [[1, "All", None, None]]),
        Table("product_attribute_value", [
            ("id", "integer"), ("name", "jsonb"), ("attribute_id", "integer"),
        ], [[1, '{"en_US":"Red"}', 1], [2, '{"en_US":"Large"}', 2]]),
        Table("product_template_attribute_value", [
            ("id", "integer"), ("product_attribute_value_id", "integer"), ("attribute_id", "integer"),
        ], [[1, 1, 1], [2, 2, 2]]),
        Table("product_variant_combination", [
            ("product_product_id", "integer"), ("product_template_attribute_value_id", "integer"),
        ], [[1, 1], [1, 2]]),
        Table("product_template", [
            ("id", "integer"), ("name", "jsonb"), ("type", "text"), ("default_code", "text"),
            ("categ_id", "integer"), ("uom_id", "integer"), ("list_price", "numeric"),
            ("active", "boolean"), ("sale_ok", "boolean"), ("purchase_ok", "boolean"),
            ("description", "text"), ("description_sale", "text"), ("description_purchase", "text"),
            ("company_id", "integer"), ("weight", "numeric"), ("volume", "numeric"),
        ], [[1, '{"en_US":"Widget"}', "consu", "WID", 1, 1, "12.50", "t", "t", "t", "", "", "", 1, "1.5", "2.0"]]),
        Table("product_product", [
            ("id", "integer"), ("product_tmpl_id", "integer"), ("default_code", "text"), ("barcode", "text"),
            ("active", "boolean"), ("image_variant_1920", "bytea"), ("combination_indices", "text"),
        ], [[1, 1, "WID-RED-L", "", "t", None, ""]]),
        Table("ir_attachment", [
            ("id", "integer"), ("name", "text"), ("res_model", "text"), ("res_field", "text"),
            ("res_id", "integer"), ("store_fname", "text"), ("checksum", "text"), ("file_size", "integer"),
            ("type", "text"), ("url", "text"),
        ], [[1, "ada.png", "res.partner", "image_1920", 1, ATTACHMENT_STORE, ATTACHMENT_SHA1, len(ATTACHMENT_BYTES), "binary", ""]]),
    ]


def standard_backup(path: str) -> str:
    return create_backup(
        path,
        standard_tables(),
        files={ATTACHMENT_STORE: ATTACHMENT_BYTES},
    )
