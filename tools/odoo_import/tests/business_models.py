"""What the pretended Strata has of projects, stock and prices, and the backup that goes with it (made up, no real data)."""

from __future__ import annotations

from .fake_server import FakeStrata, field
from .fixtures import standard_tables
from .helpers import Table

NAME = field("name", "char", required=True)


def _link(name: str, model: str, **more: object) -> dict:
    return field(name, "many2one", model=model, **more)


def _links(name: str, model: str) -> dict:
    return field(name, "many2many", model=model)


def _choice(name: str, *values: str, **more: object) -> dict:
    return field(name, "selection", selection=[{"value": value, "label": value} for value in values], **more)


# The parts of a new warehouse: the column that names each, its model, its name, and whether the backup calls it so too.
PLACES = {"view_location_id": "WH", "lot_stock_id": "Stock", "wh_input_stock_loc_id": "Input", "wh_qc_stock_loc_id": "Quality",
          "wh_output_stock_loc_id": "Output", "wh_pack_stock_loc_id": "Packing"}
KINDS = {"in_type_id": "Receipts", "qc_type_id": "Checks", "store_type_id": "Storage", "int_type_id": "Internal", "pick_type_id": "Pick",
         "pack_type_id": "Pack", "out_type_id": "Deliveries"}
ROUTES = {"reception_route_id": "Receive", "delivery_route_id": "Deliver"}

MODELS: dict[str, list[dict]] = {
    "ir.model.data": [field("module", "char"), NAME, field("model", "char"), field("res_id", "integer")],
    "project.tags": [NAME],
    "project.task.type": [NAME],
    "project.project": [
        NAME, _link("user_id", "res.users", default=1), _choice("privacy_visibility", "followers", "employees", default="employees"),
        _links("type_ids", "project.task.type"), _links("tag_ids", "project.tags"),
    ],
    "project.task": [
        NAME, _link("project_id", "project.project"), _link("stage_id", "project.task.type"), _link("parent_id", "project.task"),
        _links("user_ids", "res.users"), _links("depend_on_ids", "project.task"),
    ],
    "stock.warehouse": [
        NAME, field("code", "char", required=True), _link("company_id", "res.company", required=True),
        *(_link(name, "stock.location", readonly=True) for name in PLACES),
        *(_link(name, "stock.picking.type", readonly=True) for name in KINDS),
        *(_link(name, "stock.route", readonly=True) for name in ROUTES),
    ],
    "stock.location": [
        NAME, _choice("usage", "view", "internal", "inventory", "production", required=True), _link("location_id", "stock.location"),
        _link("company_id", "res.company"), field("barcode", "char"),
    ],
    "stock.picking.type": [
        NAME, _choice("code", "incoming", "internal", "outgoing", required=True), _link("company_id", "res.company", required=True),
        _link("warehouse_id", "stock.warehouse"), _link("return_picking_type_id", "stock.picking.type"), field("barcode", "char"),
    ],
    "stock.route": [NAME, _link("company_id", "res.company"), _links("warehouse_ids", "stock.warehouse")],
    "stock.rule": [NAME, _choice("action", "pull", "push", required=True), _link("route_id", "stock.route", required=True)],
    "stock.lot": [NAME, _link("product_id", "product.product", required=True)],
    "stock.warehouse.orderpoint": [
        _link("product_id", "product.product", required=True), _link("warehouse_id", "stock.warehouse", required=True),
        _link("location_id", "stock.location"), _choice("trigger", "auto", "manual", default="auto"), field("product_min_qty", "float"),
    ],
    "product.pricelist": [NAME, _link("currency_id", "res.currency", required=True), _link("company_id", "res.company", default=1)],
    "product.pricelist.item": [
        _link("pricelist_id", "product.pricelist", required=True), _link("product_id", "product.product"),
        _choice("applied_on", "3_global", "2_product_category", "0_product_variant", default="3_global"),
        _choice("compute_price", "fixed", "discount", "markup", default="fixed"), field("fixed_price", "float"),
        field("price_discount", "float"), field("price_markup", "float"), field("price_surcharge", "float"),
    ],
    "product.supplierinfo": [
        _link("partner_id", "res.partner", required=True), _link("product_id", "product.product", required=True),
        _link("uom_id", "uom.uom", required=True), _link("currency_id", "res.currency", required=True),
        _link("company_id", "res.company", default=1), field("price", "float", required=True),
    ],
}


def _make_parts(fake: FakeStrata, warehouse: dict) -> None:
    company = warehouse["company_id"]
    for column, name in PLACES.items():
        warehouse[column] = fake.add_record("stock.location", {
            "name": name, "usage": "view" if column == "view_location_id" else "internal", "company_id": company})
    for column, name in KINDS.items():
        warehouse[column] = fake.add_record("stock.picking.type", {
            "name": name, "code": "internal", "company_id": company, "warehouse_id": warehouse["id"]})
    for column, name in ROUTES.items():
        warehouse[column] = fake.add_record("stock.route", {"name": name, "company_id": company})


def business_server() -> FakeStrata:
    fake = FakeStrata(extra_models=MODELS, extra_fields={"product.product": [_links("route_ids", "stock.route")]})
    fake.seed_basics()
    fake.made_along["stock.warehouse"] = _make_parts
    fake.add_record("stock.location", {"name": "Production", "usage": "production"})
    fake.add_record("stock.location", {"name": "Scrap", "usage": "inventory", "company_id": 1})
    vendors = fake.add_record("stock.location", {"name": "Partners", "usage": "view"})
    buy = fake.add_record("stock.route", {"name": "Buy"})
    # What came with an app stands in another app here than in Odoo: the name counts.
    fake.add_record("ir.model.data", {"module": "purchase", "name": "route_buy", "model": "stock.route", "res_id": buy})
    fake.add_record("ir.model.data", {"module": "stock", "name": "stock_location_partners", "model": "stock.location", "res_id": vendors})
    return fake


PLACE_NUMBERS = dict(zip(PLACES, range(10, 16)))
KIND_NUMBERS = dict(zip(KINDS, range(20, 27)))
ROUTE_NUMBERS = dict(zip(ROUTES, (30, 31)))


def _stock_tables() -> list[Table]:
    places = [[number, f"Odoo {PLACES[name]}", "view" if number == 10 else "internal", None if number == 10 else 10, 1, f"B{number}"]
              for name, number in PLACE_NUMBERS.items()]
    kinds = [[number, f'{{"en_US":"Odoo {KINDS[name]}"}}', "internal", 1, 1, None] for name, number in KIND_NUMBERS.items()]
    return [
        Table("stock_warehouse", [(name, "integer") for name in ("id", "company_id", *PLACES, *KINDS, *ROUTES)] + [("name", "text"), ("code", "text")],
              [[1, 1, *PLACE_NUMBERS.values(), *KIND_NUMBERS.values(), *ROUTE_NUMBERS.values(), "Main", "WH"]]),
        Table("stock_location", [
            ("id", "integer"), ("name", "text"), ("usage", "text"), ("location_id", "integer"), ("company_id", "integer"), ("barcode", "text"),
        ], [[1, "Partners", "view", None, None, None], [2, "Scrap", "inventory", None, 1, None], [3, "Production", "production", None, 1, None],
            *places, [40, "Shelf", "internal", 11, 1, "SHELF"]]),
        Table("stock_picking_type", [
            ("id", "integer"), ("name", "jsonb"), ("code", "text"), ("company_id", "integer"), ("warehouse_id", "integer"),
            ("return_picking_type_id", "integer"),
        ], [*kinds, [41, '{"en_US":"Odoo Returns"}', "incoming", 1, 1, 26], [42, '{"en_US":"Odoo Repairs"}', "incoming", 1, 1, 41]]),
        Table("stock_route", [("id", "integer"), ("name", "jsonb"), ("company_id", "integer")],
              [[30, '{"en_US":"Odoo Receive"}', 1], [31, '{"en_US":"Odoo Deliver"}', 1], [32, '{"en_US":"Buy"}', None], [33, '{"en_US":"Our Own"}', 1]]),
        Table("stock_route_product", [("product_id", "integer"), ("route_id", "integer")], [[1, 33], [1, 32]]),
        Table("stock_rule", [("id", "integer"), ("name", "jsonb"), ("action", "text"), ("route_id", "integer")],
              [[1, '{"en_US":"The server makes this"}', "pull", 30], [2, '{"en_US":"Of our own"}', "pull", 33], [3, '{"en_US":"Buys"}', "buy", 33]]),
        Table("stock_lot", [("id", "integer"), ("name", "text"), ("product_id", "integer")], [[1, "LOT-1", 1]]),
        Table("stock_warehouse_orderpoint", [
            ("id", "integer"), ("product_id", "integer"), ("warehouse_id", "integer"), ("location_id", "integer"), ("trigger", "text"),
            ("product_min_qty", "numeric"),
        ], [[1, 1, 1, 11, "auto", "3.00"]]),
    ]


def _project_tables() -> list[Table]:
    return [
        Table("project_tags", [("id", "integer"), ("name", "jsonb")], [[1, '{"en_US":"Urgent"}']]),
        Table("project_task_type", [("id", "integer"), ("name", "jsonb"), ("user_id", "integer")],
              [[1, '{"en_US":"To Do"}', None], [2, '{"en_US":"My Own"}', 1]]),
        Table("project_project", [
            ("id", "integer"), ("name", "jsonb"), ("user_id", "integer"), ("privacy_visibility", "text"), ("is_template", "boolean"),
        ], [[1, '{"en_US":"House"}', 1, "portal", None], [2, '{"en_US":"Quiet"}', None, "followers", None], [3, '{"en_US":"Mould"}', 1, "portal", "t"]]),
        Table("project_task", [
            ("id", "integer"), ("name", "text"), ("project_id", "integer"), ("stage_id", "integer"), ("parent_id", "integer"),
        ], [[1, "Roof", 1, 1, None], [2, "Tiles", 1, 1, 1], [3, "Private", None, None, None], [4, "Of a template", 3, 1, None]]),
        Table("project_task_type_rel", [("project_id", "integer"), ("type_id", "integer")], [[1, 1], [3, 1]]),
        Table("project_task_user_rel", [("id", "integer"), ("task_id", "integer"), ("user_id", "integer")], [[7, 1, 1], [8, 3, 1]]),
        Table("task_dependencies_rel", [("task_id", "integer"), ("depends_on_id", "integer")], [[1, 2]]),
    ]


def _price_tables() -> list[Table]:
    columns = [("id", "integer"), ("pricelist_id", "integer"), ("applied_on", "text"), ("product_tmpl_id", "integer"), ("product_id", "integer"),
               ("compute_price", "text"), ("base", "text"), ("fixed_price", "numeric"), ("percent_price", "numeric"),
               ("price_discount", "numeric"), ("price_surcharge", "numeric")]
    return [
        Table("product_pricelist", [("id", "integer"), ("name", "jsonb"), ("currency_id", "integer"), ("company_id", "integer")],
              [[1, '{"en_US":"Retail"}', 1, None]]),
        Table("product_pricelist_item", columns, [
            [1, 1, "1_product", 1, None, "fixed", "list_price", "9.50", None, None, None],
            [2, 1, "3_global", None, None, "percentage", "list_price", None, "10", "0", "5"],
            [3, 1, "3_global", None, None, "formula", "list_price", None, None, "-25", "2"],
            [4, 1, "3_global", None, None, "formula", "standard_price", None, None, "10", None],
            [5, 1, "1_product", 99, None, "fixed", "list_price", "1", None, None, None],
        ]),
        Table("product_supplierinfo", [
            ("id", "integer"), ("partner_id", "integer"), ("product_tmpl_id", "integer"), ("product_id", "integer"),
            ("currency_id", "integer"), ("company_id", "integer"), ("price", "numeric"),
        ], [[1, 2, 1, None, 1, 1, "7.25"], [2, 2, 1, 2, 1, None, "7.00"]]),
    ]


def _fields_of(tables: list[Table]) -> Table:
    """What Odoo itself says of these tables' columns."""
    rows: list[list[object]] = []
    for table in tables:
        model = table.name.replace("_", ".")
        known = {item["name"]: item for item in MODELS.get(model, [])}
        for column, _type in table.columns:
            if column in known:
                rows.append([len(rows) + 1, model, column, known[column]["type"], known[column].get("model"), "base"])
    return Table("ir_model_fields", [
        ("id", "integer"), ("model", "text"), ("name", "text"), ("ttype", "text"), ("relation", "text"), ("state", "text")], rows)


def business_tables() -> list[Table]:
    """The tables of every backup, a second variant of its product, and those of projects, stock and prices."""
    tables = standard_tables()
    next(table for table in tables if table.name == "product_product").rows.append([2, 1, "WID-2", "", "t", None, ""])
    names = Table("ir_model_data", [("id", "integer"), ("module", "text"), ("name", "text"), ("model", "text"), ("res_id", "integer")],
                  [[1, "purchase_stock", "route_buy", "stock.route", 32], [2, "stock", "stock_location_partners", "stock.location", 1]])
    own = [*_stock_tables(), *_project_tables(), *_price_tables()]
    return [*tables, names, *own, _fields_of(own)]
