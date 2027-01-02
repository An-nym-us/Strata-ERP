"""The map of what a company works with: projects, tickets, working hours, warehouses, lots, prices and reordering.

A column of the same name on both sides needs no line here: the plan takes it by itself where its type fits. What stands
here is what is called otherwise, what has to be there, and what stays behind and why. Finished documents (orders,
transfers, what is in stock) are not here: saved like other records they would be carried out a second time.
"""

from __future__ import annotations

from .rules import RelationRule, TableRule, field_rule as _rule, fields_of as _fields

OWN_NUMBERING = "Strata numbers by a sequence of its own; Odoo's stay behind."
OWN_TEMPLATES = "Emails sent by themselves are chosen anew on the server: nothing carried here may write to a customer."

PROJECT_TABLES = (
    TableRule(
        table="project_tags", target_model="project.tags", mode="carried", order=110,
        fields=_fields(_rule("name", "name", required=True, translated=True)),
    ),
    TableRule(
        table="project_task_type", target_model="project.task.type", mode="carried", order=111,
        fields=_fields(_rule("name", "name", required=True, translated=True)),
        skip_rows=(("user_id", "*", "a column of one person's own board; Strata has none of those"),),
    ),
    TableRule(
        table="project_project", target_model="project.project", mode="carried", order=112,
        fields=_fields(
            _rule("name", "name", required=True, translated=True),
            _rule("user_id", "user_id", "many2one", target_table="res_users", keep_empty=True),
            # Whoever sees it in Odoo sees it here. Customers who were invited from outside have no such page yet.
            _rule("privacy_visibility", "privacy_visibility", "selection",
                  values=(("portal", "employees"), ("invited_users", "followers"))),
        ),
        skip_rows=(("is_template", "t", "a template; Strata's projects have none"),),
    ),
    TableRule(
        table="project_task", target_model="project.task", mode="carried", order=113,
        fields=_fields(
            _rule("name", "name", required=True),
            _rule("project_id", "project_id", "many2one", target_table="project_project", belongs=True),
            _rule("stage_id", "stage_id", "many2one", target_table="project_task_type"),
            _rule("state", "state", "selection", follows=True),  # who waits for an open task is waiting
        ),
        leave=(("displayed_image_id", "The cover picture is chosen among the task's files, which come after it."),),
        skip_rows=(
            ("is_template", "t", "a template; Strata's tasks have none"),
            ("has_template_ancestor", "t", "part of a template; Strata's tasks have none"),
        ),
        hierarchy_column="parent_id",
    ),
)

HELPDESK_TABLES = (
    TableRule(
        table="helpdesk_tag", target_model="helpdesk.tag", mode="carried", order=120,
        fields=_fields(_rule("name", "name", required=True, translated=True)),
    ),
    TableRule(
        table="helpdesk_stage", target_model="helpdesk.stage", mode="carried", order=121, shipped=True,
        fields=_fields(_rule("name", "name", required=True, translated=True)),
        leave=(("template_id", OWN_TEMPLATES),),
    ),
    TableRule(
        table="helpdesk_team", target_model="helpdesk.team", mode="carried", order=122,
        fields=_fields(
            _rule("name", "name", required=True, translated=True),
            _rule("company_id", "company_id", "many2one", target_table="res_company", required=True),
            _rule("privacy_visibility", "privacy_visibility", "selection", values=(("portal", "internal"),)),
        ),
        leave=(
            ("auto_assignment", "Handing out new tickets is switched on again by hand: it would hand out the old ones."),
            ("auto_close_ticket", "Closing silent tickets is switched on again by hand: it would close the old ones."),
            ("alias_id", "The team's email address is entered again on the server."),
            ("to_stage_id", "Belongs to closing silent tickets, which is switched on again by hand."),
        ),
    ),
    TableRule(
        table="helpdesk_sla", target_model="helpdesk.sla", mode="carried", order=125,  # after the tickets: no old one is promised anew
        fields=_fields(
            _rule("name", "name", required=True, translated=True),
            _rule("team_id", "team_id", "many2one", target_table="helpdesk_team", required=True),
            _rule("stage_id", "stage_id", "many2one", target_table="helpdesk_stage", required=True),
        ),
    ),
    TableRule(
        table="helpdesk_ticket", target_model="helpdesk.ticket", mode="carried", order=124,
        fields=_fields(
            _rule("name", "name", required=True),
            _rule("team_id", "team_id", "many2one", target_table="helpdesk_team", required=True),
        ),
        leave=(("ticket_ref", OWN_NUMBERING),),
    ),
)

HOURS_TABLES = (
    TableRule(
        table="resource_calendar", target_model="resource.calendar", mode="carried", order=100, shipped=True,
        fields=_fields(_rule("name", "name", required=True)),
    ),
    TableRule(
        table="resource_calendar_attendance", target_model="resource.calendar.attendance", mode="carried", order=101,
        part_of="calendar_id",
        fields=_fields(_rule("calendar_id", "calendar_id", "many2one", target_table="resource_calendar", required=True)),
        skip_rows=(
            ("day_period", "lunch", "a break: nobody works then"),
            ("display_type", "*", "a heading between the lines"),
            ("week_type", "1", "of the second of two weeks in turn; Strata has one week"),
            ("resource_id", "*", "the hours of one person or machine alone"),
        ),
    ),
    TableRule(
        table="resource_calendar_leaves", target_model="resource.calendar.leaves", mode="carried", order=102,
        part_of="calendar_id",
        fields=_fields(
            _rule("name", "name", required=True),
            _rule("calendar_id", "calendar_id", "many2one", target_table="resource_calendar", required=True),
        ),
        skip_rows=(("resource_id", "*", "one person's absence, not a day the company is closed"),),
    ),
)

# What a new warehouse makes for itself, by the column that names it.
WAREHOUSE_TWINS = (
    ("view_location_id", "stock_location"), ("lot_stock_id", "stock_location"), ("wh_input_stock_loc_id", "stock_location"),
    ("wh_qc_stock_loc_id", "stock_location"), ("wh_output_stock_loc_id", "stock_location"),
    ("wh_pack_stock_loc_id", "stock_location"),
    ("in_type_id", "stock_picking_type"), ("qc_type_id", "stock_picking_type"), ("store_type_id", "stock_picking_type"),
    ("int_type_id", "stock_picking_type"), ("pick_type_id", "stock_picking_type"), ("pack_type_id", "stock_picking_type"),
    ("out_type_id", "stock_picking_type"),
    ("reception_route_id", "stock_route"), ("delivery_route_id", "stock_route"),
)

WAREHOUSE_TABLES = (
    TableRule(
        table="stock_warehouse", target_model="stock.warehouse", mode="carried", order=130,
        twins=WAREHOUSE_TWINS,
        fields=_fields(
            _rule("name", "name", required=True),
            _rule("code", "code", required=True),
            _rule("company_id", "company_id", "many2one", target_table="res_company", required=True),
        ),
    ),
    TableRule(
        table="stock_location", target_model="stock.location", mode="carried", order=131, shipped=True,
        hierarchy_column="location_id",
        fields=_fields(
            _rule("name", "name", required=True),
            _rule("usage", "usage", "selection", required=True),
            _rule("location_id", "location_id", "many2one", target_table="stock_location"),
            _rule("company_id", "company_id", "many2one", target_table="res_company"),
        ),
        leave=(("storage_category_id", "Storage categories stay behind for now."),
               ("removal_strategy_id", "The order goods are taken in is chosen again on the server.")),
    ),
    TableRule(
        table="stock_picking_type", target_model="stock.picking.type", mode="carried", order=132,
        fields=_fields(
            _rule("name", "name", required=True, translated=True),
            _rule("code", "code", "selection", required=True),
            _rule("company_id", "company_id", "many2one", target_table="res_company", required=True),
            _rule("return_picking_type_id", "return_picking_type_id", "many2one", target_table="stock_picking_type", late=True),
        ),
        leave=(("sequence_id", OWN_NUMBERING),),
    ),
    TableRule(
        table="stock_route", target_model="stock.route", mode="carried", order=133, shipped=True,
        fields=_fields(_rule("name", "name", required=True, translated=True)),
    ),
    TableRule(
        table="stock_rule", target_model="stock.rule", mode="carried", order=134, part_of="route_id",
        fields=_fields(
            _rule("name", "name", required=True, translated=True),
            _rule("action", "action", "selection", required=True),
            _rule("route_id", "route_id", "many2one", target_table="stock_route", required=True),
        ),
        skip_rows=(
            ("action", "buy", "Strata buys by the vendor prices of a product, not by a rule of a route"),
            ("action", "manufacture", "manufacturing is not there yet"),
        ),
    ),
    TableRule(
        table="stock_package_type", target_model="stock.package.type", mode="carried", order=135, shipped=True,
        fields=_fields(_rule("name", "name", required=True)),
        leave=(("sequence_id", OWN_NUMBERING),),
    ),
    TableRule(
        table="stock_lot", target_model="stock.lot", mode="carried", order=136,
        fields=_fields(
            _rule("name", "name", required=True),
            _rule("product_id", "product_id", "many2one", target_table="product_product", required=True),
            _rule("company_id", "company_id", "many2one", target_table="res_company"),
        ),
    ),
    TableRule(
        table="stock_warehouse_orderpoint", target_model="stock.warehouse.orderpoint", mode="carried", order=137,
        fields=_fields(
            _rule("product_id", "product_id", "many2one", target_table="product_product", required=True),
            _rule("warehouse_id", "warehouse_id", "many2one", target_table="stock_warehouse", required=True),
            _rule("location_id", "location_id", "many2one", target_table="stock_location"),
            # Nothing is in stock yet: a rule that works by itself would order all of it this very night.
            _rule("trigger", "trigger", "selection", values=(("auto", "manual"),)),
        ),
        leave=(("name", OWN_NUMBERING), ("qty_to_order", "What is to be ordered is worked out anew."), ("qty_to_order_manual", "What is to be ordered is worked out anew."),
               ("snoozed_until", "It is looked at again at once.")),
    ),
)

PRICE_TABLES = (
    TableRule(
        table="product_pricelist", target_model="product.pricelist", mode="carried", order=140,
        fields=_fields(
            _rule("name", "name", required=True, translated=True),
            _rule("currency_id", "currency_id", "many2one", target_table="res_currency", required=True),
            _rule("company_id", "company_id", "many2one", target_table="res_company", keep_empty=True),
        ),
    ),
    TableRule(
        table="product_pricelist_item", target_model="product.pricelist.item", mode="carried", order=141, special="price_rule",
        fields=_fields(
            _rule("pricelist_id", "pricelist_id", "many2one", target_table="product_pricelist", required=True),
            _rule("product_id", "product_id", "many2one", target_table="product_product", made=True),
            _rule("price_markup", "price_markup", made=True),
        ),
    ),
    TableRule(
        table="product_supplierinfo", target_model="product.supplierinfo", mode="carried", order=142, special="vendor_price",
        fields=_fields(
            _rule("partner_id", "partner_id", "many2one", target_table="res_partner", required=True),
            _rule("product_id", "product_id", "many2one", target_table="product_product", required=True, made=True),
            _rule("uom_id", "uom_id", "many2one", target_table="uom_uom", required=True, made=True),
            _rule("currency_id", "currency_id", "many2one", target_table="res_currency", required=True),
            _rule("company_id", "company_id", "many2one", target_table="res_company", keep_empty=True),
        ),
    ),
)

BUSINESS_TABLES: dict[str, TableRule] = {
    rule.table: rule for rule in HOURS_TABLES + PROJECT_TABLES + HELPDESK_TABLES + WAREHOUSE_TABLES + PRICE_TABLES
}

# What of a record the server made by itself is brought in line with Odoo's; the rest of it stays the server's.
TWIN_FIELDS: dict[str, tuple[str, ...]] = {
    "stock_location": ("name", "barcode"),
    "stock_picking_type": (
        "name", "barcode", "sequence", "sequence_code", "reservation_method", "reservation_days_before",
        "reservation_days_before_priority", "move_type", "create_backorder", "use_create_lots", "use_existing_lots",
    ),
}

RELATIONS: tuple[RelationRule, ...] = (
    RelationRule("res_partner_res_partner_category_rel", "res_partner", ("partner_id", "res_partner_id"),
                 "res_partner_category", ("category_id", "res_partner_category_id"), "tag_ids"),
    RelationRule("res_company_users_rel", "res_users", ("user_id", "uid"), "res_company", ("cid", "company_id"), "company_ids"),
    RelationRule("project_task_type_rel", "project_project", ("project_id",), "project_task_type", ("type_id",), "type_ids"),
    RelationRule("project_project_project_tags_rel", "project_project", ("project_project_id",),
                 "project_tags", ("project_tags_id",), "tag_ids"),
    RelationRule("project_task_user_rel", "project_task", ("task_id",), "res_users", ("user_id",), "user_ids"),
    RelationRule("project_tags_project_task_rel", "project_task", ("project_task_id",),
                 "project_tags", ("project_tags_id",), "tag_ids"),
    RelationRule("task_dependencies_rel", "project_task", ("task_id",), "project_task", ("depends_on_id",), "depend_on_ids"),
    RelationRule("team_stage_rel", "helpdesk_team", ("helpdesk_team_id",), "helpdesk_stage", ("helpdesk_stage_id",), "stage_ids"),
    RelationRule("helpdesk_team_res_users_rel", "helpdesk_team", ("helpdesk_team_id",), "res_users", ("res_users_id",), "member_ids"),
    RelationRule("helpdesk_tag_helpdesk_ticket_rel", "helpdesk_ticket", ("helpdesk_ticket_id",),
                 "helpdesk_tag", ("helpdesk_tag_id",), "tag_ids"),
    RelationRule("helpdesk_sla_helpdesk_tag_rel", "helpdesk_sla", ("helpdesk_sla_id",), "helpdesk_tag", ("helpdesk_tag_id",), "tag_ids"),
    RelationRule("stock_route_warehouse", "stock_route", ("route_id",), "stock_warehouse", ("warehouse_id",), "warehouse_ids"),
    RelationRule("stock_route_categ", "product_category", ("categ_id",), "stock_route", ("route_id",), "route_ids"),
    RelationRule("stock_route_product", "product_template", ("product_id",), "stock_route", ("route_id",), "route_ids"),
)
