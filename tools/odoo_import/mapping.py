"""The one data-driven map from Odoo 18 tables and columns to Strata records.

Table names and field names here were checked against Odoo 18's documented schema and Strata's
apps/base, apps/contacts and apps/stock model declarations. Anything absent is never guessed at.
"""

from __future__ import annotations

from dataclasses import dataclass
import re


@dataclass(frozen=True)
class FieldSpec:
    type: str
    required: bool = False
    size: int | None = None
    digits: int | None = None
    choices: tuple[str, ...] | None = None


@dataclass(frozen=True)
class FieldRule:
    source: str
    target: str
    kind: str = "direct"  # direct, integer, decimal, boolean, date, datetime, selection, many2one, many2many, special
    target_table: str | None = None
    required: bool = False
    choices: tuple[str, ...] | None = None
    special: str = ""
    translated: bool = False


@dataclass(frozen=True)
class TableRule:
    table: str
    target_model: str | None
    mode: str  # carried, matched_only, left_out, computed
    reason: str = ""
    order: int = 100
    fields: tuple[FieldRule, ...] = ()
    expected_columns: tuple[str, ...] = ()
    hierarchy_column: str | None = None
    match_column: str | None = None
    match_target_field: str | None = None
    special: str = ""


@dataclass(frozen=True)
class SecretColumnPolicy:
    tables: tuple[str, ...] = ()
    prefixes: tuple[str, ...] = ()
    all_columns: bool = False
    reason: str = ""


AUDIT_COLUMNS = ("create_uid", "create_date", "write_uid", "write_date")


def _fields(*rules: FieldRule) -> tuple[FieldRule, ...]:
    return tuple(rules)


def _rule(table: str, target: str, kind: str = "direct", **kwargs: object) -> FieldRule:
    return FieldRule(source=table, target=target, kind=kind, **kwargs)


PARTNER_FIELDS = _fields(
    _rule("name", "name", translated=True),
    _rule("type", "type", "selection", choices=("contact", "invoice", "delivery", "other")),
    _rule("email", "email"),
    _rule("phone", "phone"),
    _rule("street", "street"),
    _rule("street2", "street2"),
    _rule("zip", "zip"),
    _rule("city", "city"),
    _rule("vat", "vat"),
    _rule("lang", "lang"),
    _rule("state_id", "state_id", "many2one", target_table="res_country_state"),
    _rule("country_id", "country_id", "many2one", target_table="res_country"),
    _rule("active", "active", "boolean"),
    _rule("company_id", "company_ids", "many2many", target_table="res_company"),
    _rule("parent_id", "parent_id", "many2one", target_table="res_partner"),
    _rule("is_company", "kind", "selection", choices=("person", "company"), special="bool_to_kind"),
    _rule("company_type", "kind", "selection", choices=("person", "company")),
)

CURRENCY_FIELDS = _fields(
    _rule("name", "name", required=True, choices=None),
    _rule("full_name", "full_name", translated=True),
    _rule("symbol", "symbol", required=True),
    _rule("rounding", "rounding", "decimal"),
    _rule("active", "active", "boolean"),
    _rule("position", "position", "selection", choices=("after", "before")),
    _rule("currency_unit_label", "currency_unit_label"),
    _rule("currency_subunit_label", "currency_subunit_label"),
)

CURRENCY_RATE_FIELDS = _fields(
    _rule("name", "name", "date", required=True),
    _rule("rate", "rate", "decimal", required=True),
    _rule("currency_id", "currency_id", "many2one", target_table="res_currency", required=True),
    _rule("company_id", "company_id", "many2one", target_table="res_company"),
)

COUNTRY_FIELDS = _fields(_rule("name", "name", translated=True), _rule("code", "code", required=True))
STATE_FIELDS = _fields(
    _rule("name", "name", required=True, translated=True),
    _rule("code", "code", required=True),
    _rule("country_id", "country_id", "many2one", target_table="res_country", required=True),
)
LANGUAGE_FIELDS = _fields(_rule("name", "name", translated=True), _rule("code", "code", required=True))
COMPANY_FIELDS = _fields(_rule("name", "name", required=True, translated=True))
TAG_FIELDS = _fields(_rule("name", "name", required=True, translated=True))
CATEGORY_FIELDS = _fields(
    _rule("name", "name", required=True, translated=True),
    _rule("parent_id", "parent_id", "many2one", target_table="product_category"),
)
UNIT_CATEGORY_FIELDS = _fields(
    _rule("name", "name", required=True, translated=True),
    _rule(
        "kind",
        "kind",
        "selection",
        choices=("count", "mass", "length", "volume", "area", "time", "other"),
    ),
)
UNIT_FIELDS = _fields(
    _rule("name", "name", required=True, translated=True),
    _rule("active", "active", "boolean"),
    _rule("category_id", "category_id", "many2one", target_table="uom_category", required=True),
    # Odoo 18 says how many of the unit make one of the category's first unit (a dozen is 0.0833); Strata says how
    # many of the first unit it is (a dozen is 12). Odoo 19 turned it round as well.
    _rule("factor", "factor", "decimal", required=True, special="inverse"),
    _rule("rounding", "rounding", "decimal"),
)
USER_FIELDS = _fields(
    _rule("partner_id", "partner_id", "many2one", target_table="res_partner", required=True),
    _rule("login", "login", required=True),
    _rule("active", "active", "boolean", special="force_false"),
    _rule("share", "share", "boolean"),
    _rule("company_id", "company_id", "many2one", target_table="res_company", required=True),
)


TABLES: dict[str, TableRule] = {
    "res_country": TableRule(
        table="res_country",
        target_model="res.country",
        mode="matched_only",
        reason="Countries already in Strata are matched by their two-letter code; unmatched countries are never made.",
        order=10,
        fields=COUNTRY_FIELDS,
        expected_columns=("id", "name", "code"),
        match_column="code",
        match_target_field="code",
    ),
    "res_country_state": TableRule(
        table="res_country_state",
        target_model="res.country.state",
        mode="matched_only",
        reason="States already in Strata are matched by country and code; unmatched states are never made.",
        order=11,
        fields=STATE_FIELDS,
        expected_columns=("id", "name", "code", "country_id"),
        match_column="code",
        match_target_field="code",
    ),
    "res_lang": TableRule(
        table="res_lang",
        target_model="res.lang",
        mode="matched_only",
        reason="Languages already in Strata are matched by code; this Strata has no language catalogue, so all are left out.",
        order=12,
        fields=LANGUAGE_FIELDS,
        expected_columns=("id", "name", "code", "active"),
        match_column="code",
        match_target_field="code",
    ),
    "res_company": TableRule(
        table="res_company",
        target_model="res.company",
        mode="matched_only",
        reason="Companies are matched to a company the user names or to one of the same name; no company is made.",
        order=13,
        fields=COMPANY_FIELDS,
        expected_columns=("id", "name", "partner_id", "currency_id"),
        match_column="name",
        match_target_field="name",
    ),
    "res_currency": TableRule(
        table="res_currency",
        target_model="res.currency",
        mode="carried",
        order=20,
        fields=CURRENCY_FIELDS,
        expected_columns=(
            "id",
            "name",
            "full_name",
            "symbol",
            "rounding",
            "decimal_places",
            "active",
            "position",
            "currency_unit_label",
            "currency_subunit_label",
            "rate",
        ),
        match_column="name",
    ),
    "res_currency_rate": TableRule(
        table="res_currency_rate",
        target_model="res.currency.rate",
        mode="carried",
        order=21,
        fields=CURRENCY_RATE_FIELDS,
        expected_columns=("id", "name", "rate", "currency_id", "company_id"),
    ),
    "res_partner_category": TableRule(
        table="res_partner_category",
        target_model="res.partner.tag",
        mode="carried",
        order=30,
        fields=TAG_FIELDS,
        expected_columns=("id", "name", "color", "active"),
    ),
    "res_partner": TableRule(
        table="res_partner",
        target_model="res.partner",
        mode="carried",
        order=40,
        fields=PARTNER_FIELDS,
        expected_columns=(
            "id",
            "name",
            "type",
            "email",
            "phone",
            "street",
            "street2",
            "zip",
            "city",
            "vat",
            "lang",
            "state_id",
            "country_id",
            "active",
            "company_id",
            "parent_id",
            "is_company",
            "company_type",
            "function",
            "comment",
            "website",
            "title",
            "date",
            "ref",
            "complete_name",
            "display_name",
            "commercial_partner_id",
            "commercial_company_name",
        ),
        hierarchy_column="parent_id",
        special="contact",
    ),
    "res_users": TableRule(
        table="res_users",
        target_model="res.users",
        mode="carried",
        order=50,
        fields=USER_FIELDS,
        expected_columns=("id", "partner_id", "login", "active", "share", "company_id", "password", "password_crypt"),
        special="user",
    ),
    "uom_category": TableRule(
        table="uom_category",
        target_model="uom.category",
        mode="carried",
        order=60,
        fields=UNIT_CATEGORY_FIELDS,
        expected_columns=("id", "name", "kind"),
    ),
    "uom_uom": TableRule(
        table="uom_uom",
        target_model="uom.uom",
        mode="carried",
        order=61,
        fields=UNIT_FIELDS,
        expected_columns=("id", "name", "active", "category_id", "factor", "rounding", "factor_inv"),
    ),
    "product_category": TableRule(
        table="product_category",
        target_model="product.category",
        mode="carried",
        order=70,
        fields=CATEGORY_FIELDS,
        expected_columns=("id", "name", "parent_id", "complete_name"),
        hierarchy_column="parent_id",
    ),
    "product_product": TableRule(
        table="product_product",
        target_model="product.product",
        mode="carried",
        order=90,
        expected_columns=(
            "id",
            "product_tmpl_id",
            "default_code",
            "barcode",
            "price_extra",
            "active",
            "image_variant_1920",
            "combination_indices",
        ),
        special="product_variant",
    ),
    "product_template": TableRule(
        table="product_template",
        target_model="product.product",
        mode="computed",
        reason="Each product_template row is merged with its product_product variants into Strata's single product model.",
        order=80,
        expected_columns=(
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
        ),
        special="product_template",
    ),
    "ir_attachment": TableRule(
        table="ir_attachment",
        target_model="ir.attachment",
        mode="computed",
        reason="Attachment rows are checked against the filestore and uploaded as files onto their carried records.",
        expected_columns=("id", "name", "res_model", "res_field", "res_id", "store_fname", "checksum", "file_size", "type", "url"),
        special="attachment",
    ),
    "ir_model_data": TableRule(
        table="ir_model_data",
        target_model="ir.model.data",
        mode="computed",
        reason="Odoo external ids are used for app attribution and existing-record matching, never imported as records.",
        special="metadata",
    ),
    "ir_model": TableRule(
        table="ir_model",
        target_model="ir.model",
        mode="computed",
        reason="Model metadata is used to classify tables and custom fields, never imported as records.",
        special="metadata",
    ),
    "ir_model_fields": TableRule(
        table="ir_model_fields",
        target_model="ir.model.fields",
        mode="computed",
        reason="Field metadata is used to classify columns and custom fields, never imported as records.",
        special="metadata",
    ),
    "ir_module_module": TableRule(
        table="ir_module_module",
        target_model="ir.module.module",
        mode="computed",
        reason="Installed app metadata is used only to group tables and columns by author and origin.",
        special="metadata",
    ),
}

# Helper tables that feed merged values, links or metadata. Their values are not imported row for row.
COMPUTED_HELPERS: dict[str, str] = {
    "res_partner_res_partner_category_rel": "Contact-tag relation rows are written as tag_ids links after both records exist.",
    "res_company_users_rel": "Extra company membership rows are written as company_ids links after users and companies exist.",
    "product_variant_combination": "Variant attribute combinations are folded into each product name.",
    "product_template_attribute_line": "Attribute lines describe variants and are folded into product names.",
    "product_attribute": "Attribute definitions help name variants and are not records of their own.",
    "product_attribute_value": "Attribute value names are folded into product names.",
    "product_template_attribute_value": "Variant attribute values are folded into product names.",
    "product_attribute_value_product_template_attribute_line_rel": "Attribute-line values are folded into product names.",
}

SECRET_TABLE_PREFIXES: tuple[tuple[str, str], ...] = (
    ("res_users_apikey", "API keys are never carried, staged or written to disk."),
    ("res_users_session", "Sessions are never carried, staged or written to disk."),
    ("res_users_passkey", "Passkeys are never carried, staged or written to disk."),
    ("res_users_twofactor", "Two-factor secrets are never carried, staged or written to disk."),
    ("res_users_password_link", "Password links are never carried, staged or written to disk."),
    ("res_users_agent", "Agent credentials are never carried, staged or written to disk."),
    ("res_users_history", "Login history has no place in this first version."),
    ("mail_server", "Mail server settings and passwords are never carried or staged."),
    ("ir_mail_server", "Mail server settings and passwords are never carried or staged."),
    ("fetchmail_server", "Mail server settings and passwords are never carried or staged."),
    ("payment_token", "Payment tokens are never carried, staged or written to disk."),
    ("payment_transaction", "Payment transactions are left out; gateway references may contain tokens."),
    ("auth_", "Authentication state (two-factor devices, passkeys, sign-in providers) is never carried or written to disk."),
    ("payment_provider", "Payment providers hold the keys to somebody's account; they are never carried or written to disk."),
    ("iap_account", "Accounts for paid services hold tokens; they are never carried or written to disk."),
    ("mail_ice_server", "Call servers hold a user name and a password; they are never carried or written to disk."),
    ("mail_push_device", "A device's push keys are never carried, staged or written to disk."),
    ("res_config_settings", "Settings forms may hold keys and passwords; they are never carried or written to disk."),
    ("certificate_", "Certificates and their private keys are never carried, staged or written to disk."),
    ("ir_secret", "Secrets are never carried, staged or written to disk."),
    ("ir_config_parameter", "Configuration parameters are never carried, staged or written to disk."),
)

SECRET_TABLES: tuple[str, ...] = (
    "ir_config_parameter",
    "res_users_apikeys",
    "res_users_session",
    "res_users_passkey",
    "res_users_twofactor",
    "res_users_password_link",
    "res_users_agent",
    "mail_server",
    "ir_mail_server",
    "fetchmail_server",
    "payment_token",
)

SECRET_COLUMN_PATTERN = re.compile(
    r"(?i)(password|passwd|secret|token|api_?key|private_?key|session|totp|two_?factor|passkey|salt|crypt|oauth"
    r"|credential|certificate|(^|_)keys?$|(^|_)pass$|(^|_)pin$|^uuid$)"
)
# Names that end like a secret and are none.
NO_SECRETS = {("ir_ui_view", "key")}


def is_secret_table(table: str) -> bool:
    if table in SECRET_TABLES:
        return True
    return any(table.startswith(prefix) for prefix, _ in SECRET_TABLE_PREFIXES)


def is_secret_column(table: str, column: str) -> bool:
    if is_secret_table(table):
        return True
    return (table, column) not in NO_SECRETS and bool(SECRET_COLUMN_PATTERN.search(column))


def left_out_reason(table: str) -> str | None:
    """Reason for a standard Odoo table that this first version deliberately leaves out."""
    if table in SECRET_TABLES or is_secret_table(table):
        for prefix, reason in SECRET_TABLE_PREFIXES:
            if table.startswith(prefix):
                return reason
        return "This table holds secrets or configuration that is never carried or staged."
    if table in COMPUTED_HELPERS:
        return COMPUTED_HELPERS[table]
    groups: tuple[tuple[tuple[str, ...], str], ...] = (
        (("sale_",), "Sales orders and their lines are left out for now: they need a done-state import that cannot execute them again."),
        (("account_",), "Accounting entries, invoices, payments and journals are left out for now; they need their own posting-safe import."),
        (("stock_",), "Stock moves, pickings, quants and warehouses are left out for now; they need a done-state import without doing the move again."),
        (("purchase_",), "Purchase orders and receipts are left out for now; they need their own done-state import."),
        (("mail_",), "Messages, followers, activities and templates are left out for now because importing them must not send mail."),
        (("project_",), "Projects, tasks and their followers are left out for now; they need their own import decisions."),
        (("helpdesk_",), "Helpdesk tickets and SLAs are left out for now."),
        (("website_",), "Website pages, menus and assets are left out for now."),
        (("mrp_",), "Manufacturing orders and work orders are left out for now."),
        (("hr_",), "Employees, leaves and payroll data are left out for now."),
        (("pos_",), "Point of sale sessions and orders are left out for now."),
        (("point_of_sale",), "Point of sale sessions and orders are left out for now."),
        (("calendar_",), "Calendar events and attendees are left out for now."),
        (("sms_",), "SMS messages and templates are left out because importing them must not send messages."),
        (("loyalty_",), "Loyalty programmes and cards are left out for now."),
        (("resource_",), "Resource calendars and bookings are left out for now."),
        (("product_attribute", "product_template_attribute", "product_variant_combination"), "Variant helpers are merged into product names rather than imported on their own."),
        (("product_",), "Product prices, pricelists, supplier info, packaging and other product tables are left out for now."),
        (("res_partner_",), "Additional partner-related tables are left out for now; the contact itself and its tags are carried."),
        (("res_users_",), "Users' keys, preferences, history and settings are left out; imported users are inactive without a password."),
        (("res_",), "This reference-data table is not mapped in the first version."),
        (("uom_",), "This unit-related table is not mapped in the first version."),
        (("ir_",), "Odoo technical and settings tables are not carried."),
        (("base_",), "Odoo technical tables are not carried."),
        (("bus_",), "Live channels and bus messages are on-the-wire state and are not carried."),
        (("auth_",), "Authentication state is not carried."),
    )
    for prefixes, reason in groups:
        if table.startswith(prefixes):
            return reason
    return None


def standard_rule(table: str) -> TableRule | None:
    return TABLES.get(table)


TARGET_MODEL_FIELDS: dict[str, dict[str, FieldSpec]] = {
    "res.currency": {
        "name": FieldSpec("char", required=True, size=3),
        "full_name": FieldSpec("char"),
        "symbol": FieldSpec("char", required=True),
        "rounding": FieldSpec("float", digits=6),
        "active": FieldSpec("boolean"),
        "position": FieldSpec("selection", choices=("after", "before")),
        "currency_unit_label": FieldSpec("char"),
        "currency_subunit_label": FieldSpec("char"),
    },
    "res.currency.rate": {
        "name": FieldSpec("date", required=True),
        "rate": FieldSpec("float", required=True),
        "currency_id": FieldSpec("many2one", required=True),
        "company_id": FieldSpec("many2one"),
    },
    "res.partner.tag": {"name": FieldSpec("char", required=True)},
    "res.partner": {
        "name": FieldSpec("char"),
        "type": FieldSpec("selection", choices=("contact", "invoice", "delivery", "other")),
        "email": FieldSpec("char"),
        "phone": FieldSpec("char"),
        "street": FieldSpec("char"),
        "street2": FieldSpec("char"),
        "zip": FieldSpec("char"),
        "city": FieldSpec("char"),
        "vat": FieldSpec("char"),
        "lang": FieldSpec("char"),
        "state_id": FieldSpec("many2one"),
        "country_id": FieldSpec("many2one"),
        "active": FieldSpec("boolean"),
        "company_ids": FieldSpec("many2many"),
        "parent_id": FieldSpec("many2one"),
        "kind": FieldSpec("selection", choices=("person", "company")),
    },
    "res.users": {
        "partner_id": FieldSpec("many2one", required=True),
        "login": FieldSpec("char", required=True),
        "active": FieldSpec("boolean"),
        "share": FieldSpec("boolean"),
        "company_id": FieldSpec("many2one", required=True),
        "company_ids": FieldSpec("many2many"),
    },
    "uom.category": {
        "name": FieldSpec("char", required=True),
        "kind": FieldSpec("selection", choices=("count", "mass", "length", "volume", "area", "time", "other")),
    },
    "uom.uom": {
        "name": FieldSpec("char", required=True),
        "active": FieldSpec("boolean"),
        "category_id": FieldSpec("many2one", required=True),
        "factor": FieldSpec("float", required=True),
        "rounding": FieldSpec("float"),
    },
    "product.category": {
        "name": FieldSpec("char", required=True),
        "parent_id": FieldSpec("many2one"),
        "complete_name": FieldSpec("char"),
    },
    "product.product": {
        "name": FieldSpec("char", required=True),
        "default_code": FieldSpec("char"),
        "type": FieldSpec("selection", required=True, choices=("consu", "service", "combo")),
        "categ_id": FieldSpec("many2one", required=True),
        "uom_id": FieldSpec("many2one", required=True),
        "list_price": FieldSpec("monetary"),
        "active": FieldSpec("boolean"),
        "sale_ok": FieldSpec("boolean"),
        "purchase_ok": FieldSpec("boolean"),
        "description": FieldSpec("text"),
        "description_sale": FieldSpec("text"),
        "description_purchase": FieldSpec("text"),
        "company_id": FieldSpec("many2one"),
        "weight": FieldSpec("float"),
        "volume": FieldSpec("float"),
        "image_1920": FieldSpec("binary"),
    },
    "res.country": {"name": FieldSpec("char"), "code": FieldSpec("char", required=True, size=2)},
    "res.country.state": {
        "name": FieldSpec("char", required=True),
        "code": FieldSpec("char", required=True),
        "country_id": FieldSpec("many2one", required=True),
    },
    "res.company": {"name": FieldSpec("char", required=True)},
    "res.lang": {"name": FieldSpec("char"), "code": FieldSpec("char", required=True)},
}

TARGET_TABLE_MODELS: dict[str, str] = {
    "res_country": "res.country",
    "res_country_state": "res.country.state",
    "res_lang": "res.lang",
    "res_company": "res.company",
    "res_currency": "res.currency",
    "res_currency_rate": "res.currency.rate",
    "res_partner_category": "res.partner.tag",
    "res_partner": "res.partner",
    "res_users": "res.users",
    "uom_category": "uom.category",
    "uom_uom": "uom.uom",
    "product_category": "product.category",
    "product_product": "product.product",
    "product_template": "product.product",
}
