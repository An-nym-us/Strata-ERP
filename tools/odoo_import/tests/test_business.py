"""Projects, warehouses and prices: what goes along, what the server has or makes by itself, and what stays behind."""

from __future__ import annotations

from odoo_import.checks import run_check
from odoo_import.commands import perform_plan, perform_upload, perform_verify

from .business_models import business_server, business_tables
from .fake_server import FakeStrata, FakeStrataServer, field
from .fixtures import ATTACHMENT_BYTES, ATTACHMENT_STORE
from .helpers import Table, create_backup
from .test_real_shapes import RealShapeCase


class BusinessCase(RealShapeCase):
    def bring(self, fake: FakeStrata, tables: list[Table] | None = None) -> str:
        """Check, plan and upload; the address of the pretended server."""
        create_backup(self.backup, tables or business_tables(), files={ATTACHMENT_STORE: ATTACHMENT_BYTES})
        run_check(self.backup, self.work)
        server = FakeStrataServer(fake)
        server.__enter__()
        self.addCleanup(server.__exit__)
        self.again(server.address)
        return server.address

    def again(self, address: str) -> None:
        perform_plan(self.work, address, api_key="k")
        perform_upload(self.work, address, api_key="k", confirmation="YES")

    def compared(self, address: str) -> list[tuple]:
        """What the comparison finds wrong."""
        perform_verify(self.work, address, api_key="k")
        return self.ask("SELECT kind,message FROM verify_results WHERE severity='error'")

    def reason(self, table: str, odoo_id: int) -> str:
        found = self.ask("SELECT reason FROM left_out_rows WHERE table_name=? AND odoo_id=?", table, odoo_id)
        return found[0][0] if found else ""

    def notices(self, kind: str) -> list[str]:
        return [message for (message,) in self.ask("SELECT message FROM issues WHERE kind=? ORDER BY id", kind)]

    @staticmethod
    def names_as_listed(fake: FakeStrata) -> None:
        """The records' outside names, as the real server lists them."""
        for (model, external), number in list(fake.ext_ids.items()):
            module, name = external.split(".", 1)
            fake.add_record("ir.model.data", {"module": module, "name": name, "model": model, "res_id": number})

    @staticmethod
    def named(fake: FakeStrata, model: str) -> dict[str, dict]:
        records = {record["name"]: record for record in fake.records[model].values()}
        assert len(records) == len(fake.records[model]), f"two of one name in {model}"
        return records


class ProjectTests(BusinessCase):
    def test_projects_and_tasks_keep_their_links(self) -> None:
        fake = business_server()
        address = self.bring(fake)
        projects, tasks = self.named(fake, "project.project"), self.named(fake, "project.task")
        stages, people = self.named(fake, "project.task.type"), fake.records["res.users"]
        self.assertEqual(sorted(projects), ["House", "Quiet"])
        self.assertEqual(projects["House"]["type_ids"], [stages["To Do"]["id"]])
        self.assertEqual((projects["House"]["privacy_visibility"], projects["Quiet"]["privacy_visibility"]), ("employees", "followers"))
        self.assertEqual(sorted(tasks), ["Private", "Roof", "Tiles"])
        self.assertEqual(tasks["Tiles"]["parent_id"], tasks["Roof"]["id"])
        self.assertEqual(tasks["Roof"]["depend_on_ids"], [tasks["Tiles"]["id"]])
        self.assertEqual(tasks["Roof"]["user_ids"], list(people))
        self.assertEqual(self.compared(address), [])

    def test_a_project_nobody_leads_does_not_become_the_importers(self) -> None:
        fake = business_server()
        self.bring(fake)
        projects = self.named(fake, "project.project")
        self.assertIsNone(projects["Quiet"]["user_id"])
        self.assertIsNotNone(projects["House"]["user_id"])

    def test_templates_and_private_columns_stay_behind_with_their_tasks(self) -> None:
        fake = business_server()
        self.bring(fake)
        self.assertEqual(sorted(self.named(fake, "project.task.type")), ["To Do"])
        self.assertIn("template", self.reason("project_project", 3))
        self.assertIn("project_project#3", self.reason("project_task", 4))
        self.assertIn("one person's own board", self.reason("project_task_type", 2))
        self.assertEqual(len(self.notices("closed_projects")), 1)

    def test_a_private_task_the_key_may_not_read_is_said_not_taken_for_lost(self) -> None:
        fake = business_server()
        address = self.bring(fake)
        fake.closed.add(("project.task", self.named(fake, "project.task")["Private"]["id"]))
        self.assertEqual(self.compared(address), [])
        self.assertEqual(self.ask("SELECT COUNT(*) FROM verify_results WHERE kind='closed_to_key'"), [(1,)])
        self.names_as_listed(fake)
        self.again(address)
        self.assertEqual(self.ask("SELECT state,error FROM upload_rows WHERE state='failed'"), [])
        self.assertEqual(len(self.notices("closed_to_key")), 1)
        self.assertEqual(self.compared(address), [])
        fake.closed.add(("project.task", self.named(fake, "project.task")["Roof"]["id"]))
        self.assertIn("missing_record", [kind for kind, _message in self.compared(address)])


class WarehouseTests(BusinessCase):
    def test_a_new_warehouse_and_its_own_places_become_one(self) -> None:
        fake = business_server()
        address = self.bring(fake)
        warehouse = self.named(fake, "stock.warehouse")["Main"]
        places, kinds = self.named(fake, "stock.location"), self.named(fake, "stock.picking.type")
        self.assertEqual(sorted(places), ["Odoo Input", "Odoo Output", "Odoo Packing", "Odoo Quality", "Odoo Stock", "Partners", "Production",
                                          "Scrap", "Shelf", "WH"])
        self.assertEqual(warehouse["lot_stock_id"], places["Odoo Stock"]["id"])
        self.assertEqual((places["Odoo Stock"]["barcode"], places["WH"]["barcode"]), ("B11", None))
        self.assertEqual(places["Shelf"]["location_id"], places["Odoo Stock"]["id"])
        self.assertEqual(len(kinds), 9)
        self.assertEqual(warehouse["out_type_id"], kinds["Odoo Deliveries"]["id"])
        self.assertEqual(kinds["Odoo Returns"]["return_picking_type_id"], kinds["Odoo Deliveries"]["id"])
        self.assertEqual(kinds["Odoo Repairs"]["return_picking_type_id"], kinds["Odoo Returns"]["id"])
        self.assertEqual(self.compared(address), [])

    def test_only_routes_of_ones_own_bring_their_rules(self) -> None:
        fake = business_server()
        self.bring(fake)
        routes = self.named(fake, "stock.route")
        self.assertEqual(sorted(routes), ["Buy", "Deliver", "Our Own", "Receive"])
        self.assertEqual(sorted(self.named(fake, "stock.rule")), ["Of our own"])
        for product in fake.records["product.product"].values():
            self.assertEqual(product["route_ids"], sorted([routes["Buy"]["id"], routes["Our Own"]["id"]]))

    def test_a_warehouse_that_is_there_is_linked_and_never_changed(self) -> None:
        fake = business_server()
        fake.add_record("stock.warehouse", {"name": "Hall", "code": "wh", "company_id": 1})
        before = {model: {key: dict(record) for key, record in fake.records[model].items()} for model in ("stock.warehouse", "stock.picking.type")}
        address = self.bring(fake)
        self.assertEqual(fake.records["stock.warehouse"], before["stock.warehouse"])
        for key, record in before["stock.picking.type"].items():
            self.assertEqual(fake.records["stock.picking.type"][key], record)
        self.assertEqual(self.named(fake, "stock.location")["Shelf"]["location_id"], fake.records["stock.warehouse"][1]["lot_stock_id"])
        self.assertEqual(len(self.notices("warehouse_there")), 1)
        self.assertEqual(self.compared(address), [])

    def test_a_second_run_makes_nothing_twice(self) -> None:
        fake = business_server()
        address = self.bring(fake)
        self.names_as_listed(fake)
        before, files = {model: len(records) for model, records in fake.records.items()}, len(fake.files)
        self.again(address)
        self.assertEqual(len(fake.files), files)
        self.assertEqual({model: len(records) for model, records in fake.records.items()}, before)
        self.assertEqual(self.notices("warehouse_there"), [])
        self.assertEqual(self.compared(address), [])

    def test_nothing_is_ordered_by_itself_yet(self) -> None:
        fake = business_server()
        self.bring(fake)
        (rule,) = fake.records["stock.warehouse.orderpoint"].values()
        self.assertEqual((rule["trigger"], rule["product_min_qty"]), ("manual", 3.0))

    def test_without_the_names_of_shipped_records_none_is_made_twice(self) -> None:
        fake = business_server()
        del fake.models["ir.model.data"]
        self.bring(fake)
        self.assertNotIn("Our Own", self.named(fake, "stock.route"))
        self.assertIn("administrator", self.ask("SELECT reason FROM plan_tables WHERE table_name='stock_route'")[0][0])

    def test_a_company_the_key_does_not_work_in_is_named(self) -> None:
        fake = business_server()
        fake.not_worked_in.add(1)
        self.bring(fake)
        self.assertEqual(fake.records["stock.warehouse"], {})
        self.assertIn("does not work in it", self.notices("company_not_worked_in")[0])


class PriceTests(BusinessCase):
    def test_a_price_of_a_product_becomes_one_of_each_variant(self) -> None:
        fake = business_server()
        address = self.bring(fake)
        rules = [rule for rule in fake.records["product.pricelist.item"].values() if rule["applied_on"] == "0_product_variant"]
        self.assertEqual(sorted(rule["product_id"] for rule in rules), sorted(fake.records["product.product"]))
        self.assertEqual({rule["fixed_price"] for rule in rules}, {9.5})
        self.assertEqual(self.compared(address), [])

    def test_a_percentage_is_nothing_but_its_discount(self) -> None:
        fake = business_server()
        self.bring(fake)
        rules = [(rule["compute_price"], rule["price_discount"], rule["price_markup"], rule["price_surcharge"])
                 for rule in fake.records["product.pricelist.item"].values() if rule["applied_on"] == "3_global"]
        self.assertEqual(rules, [("discount", 10.0, 0.0, None), ("markup", 0.0, 25.0, 2.0)])
        self.assertIn("cost", self.reason("product_pricelist_item", 4))
        self.assertIn("product is not carried", self.reason("product_pricelist_item", 5))

    def test_a_pricelist_of_every_company_stays_one(self) -> None:
        fake = business_server()
        self.bring(fake)
        self.assertIsNone(self.named(fake, "product.pricelist")["Retail"]["company_id"])

    def test_vendor_prices_name_a_product_and_its_unit(self) -> None:
        fake = business_server()
        address = self.bring(fake)
        prices = sorted((price["price"], price["product_id"], price["company_id"]) for price in fake.records["product.supplierinfo"].values())
        self.assertEqual(prices, [(7.0, 2, None), (7.25, 1, 1), (7.25, 2, 1)])
        self.assertEqual({price["uom_id"] for price in fake.records["product.supplierinfo"].values()}, set(fake.records["uom.uom"]))
        self.assertEqual(self.compared(address), [])


class OrderTests(BusinessCase):
    def test_links_in_a_circle_are_written_last(self) -> None:
        """A contact names its buyer, a user, and every user names a contact."""
        tables = business_tables()
        contacts = next(table for table in tables if table.name == "res_partner")
        contacts.columns.append(("buyer_id", "integer"))
        for row, buyer in zip(contacts.rows, (1, None)):
            row.append(buyer)
        next(table for table in tables if table.name == "ir_model_fields").rows.append(
            [500, "res.partner", "buyer_id", "many2one", "res.users", "base"])
        fake = business_server()
        fake.models["res.partner"].append(field("buyer_id", "many2one", model="res.users"))
        address = self.bring(fake, tables)
        self.assertEqual(self.notices("table_dependency_cycle"), [])
        (person,) = [user for user in fake.records["res.users"].values() if user.get("login") == "ada"]
        buyers = [contact.get("buyer_id") for contact in fake.records["res.partner"].values()]
        self.assertEqual(sorted(buyers, key=str), [person["id"], None])
        self.assertEqual(self.compared(address), [])
