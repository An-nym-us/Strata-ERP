# The same work as bench/StockWork.cpp, done with Odoo's Inventory: goods received, deliveries made, confirmed, reserved and
# shipped, and what is on hand and forecasted read. Run through Odoo's shell, which provides `env`, on a new database that has
# only the app `stock`:
#     odoo-bin shell -d <database> --no-http < bench_stock.py
# With WORK_TRADE=1, on a database with `sale_stock` and `purchase_stock`: the goods come by purchase orders and go by sales orders.
# WORK_PRODUCTS (5000) and WORK_DELIVERIES (2000) say how much. Each line: what; how many; seconds; seconds of them this
# program worked itself (the rest is waiting for PostgreSQL).
import os
import time

PRODUCTS = int(os.environ.get("WORK_PRODUCTS", "5000"))
DELIVERIES = int(os.environ.get("WORK_DELIVERIES", "2000"))
LINES = 5
RECEIVED = 1000
AT_ONCE = 100


def timed(what, things, step):
    began, worked = time.perf_counter(), time.process_time()
    made = step()
    print("%s;%d;%.3f;%.3f" % (what, things, time.perf_counter() - began, time.process_time() - worked), flush=True)
    return made


def in_parts(model, ids, body):
    """Each part in a transaction and with an empty cache of its own, as a request has."""
    for start in range(0, len(ids), AT_ONCE):
        body(env[model].browse(ids[start:start + AT_ONCE]))
        env.cr.commit()
        env.invalidate_all()


env = env(user=2)  # the administrator as a person who logged in: what they may do is asked at every step
warehouse = env["stock.warehouse"].search([], limit=1)
shelf = warehouse.lot_stock_id
vendors = env.ref("stock.stock_location_suppliers")
customers = env.ref("stock.stock_location_customers")
print("Odoo %s; %d products, %d deliveries of %d" % (__import__("odoo").release.version, PRODUCTS, DELIVERIES, LINES))


def make_products():
    made = []
    for start in range(0, PRODUCTS, 1000):
        made += env["product.product"].create([{"name": "Work %d" % number, "is_storable": True} for number in range(start, min(PRODUCTS, start + 1000))]).ids
        env.cr.commit()
        env.invalidate_all()
    return made


def make_transfers(kind, source, target, wanted):
    """`wanted`: a list of [(product id, quantity), ...], one for each transfer."""
    made = []
    for start in range(0, len(wanted), AT_ONCE):
        transfers = env["stock.picking"].create([{
            "picking_type_id": kind.id, "location_id": source.id, "location_dest_id": target.id,
            "move_ids": [(0, 0, {"product_id": product, "product_uom_qty": quantity, "location_id": source.id, "location_dest_id": target.id, **NAMED}) for product, quantity in lines],
        } for lines in wanted[start:start + AT_ONCE]])
        made += transfers.ids
        env.cr.commit()
        env.invalidate_all()
    return made


# A move has a name of its own in some versions, and none in others.
NAMED = {"name": "work"} if env["stock.move"]._fields.get("name") and env["stock.move"]._fields["name"].required else {}


def ship(transfers):
    transfers.move_ids.picked = True
    transfers.with_context(skip_backorder=True, skip_sms=True).button_validate()


def make_orders(model, quantity, partner, wanted):
    """`wanted`: as make_transfers takes it; `quantity`: the field of a line that says how much."""
    made = []
    for start in range(0, len(wanted), AT_ONCE):
        made += env[model].create([{"partner_id": partner, "order_line": [(0, 0, {"product_id": product, quantity: many, "price_unit": 2.0}) for product, many in lines]} for lines in wanted[start:start + AT_ONCE]]).ids
        env.cr.commit()
        env.invalidate_all()
    return made


def trade():
    partner = env["res.partner"].create({"name": "Work"}).id
    requests = timed("make purchase requests, a product a line", PRODUCTS, lambda: make_orders("purchase.order", "product_qty", partner, to_receive))
    timed("confirm purchase orders", len(requests), lambda: in_parts("purchase.order", requests, lambda some: some.button_confirm()))
    timed("receive their goods", len(requests), lambda: in_parts("purchase.order", requests, lambda some: ship(some.picking_ids)))
    orders = timed("make quotations", DELIVERIES, lambda: make_orders("sale.order", "product_uom_qty", partner, wanted))
    timed("confirm sales orders", DELIVERIES, lambda: in_parts("sale.order", orders, lambda some: some.action_confirm()))
    timed("ship their deliveries", DELIVERIES, lambda: in_parts("sale.order", orders, lambda some: ship(some.picking_ids)))
    print("result: received %.0f, delivered %.0f" % (sum(env["purchase.order.line"].search([]).mapped("qty_received")), sum(env["sale.order.line"].search([]).mapped("qty_delivered"))))


products = timed("make products", PRODUCTS, make_products)
to_receive = [[(one, RECEIVED) for one in products[start:start + LINES]] for start in range(0, PRODUCTS, LINES)]
wanted = [[(products[(number * LINES + line * 7) % PRODUCTS], 1 + (number + line) % 5) for line in range(LINES)] for number in range(DELIVERIES)]
if os.environ.get("WORK_TRADE"):
    trade()
    raise SystemExit
receipts = timed("make receipts, a product a line", PRODUCTS, lambda: make_transfers(warehouse.in_type_id, vendors, shelf, to_receive))
timed("confirm receipts", len(receipts), lambda: in_parts("stock.picking", receipts, lambda some: some.action_confirm()))
timed("receive the goods", len(receipts), lambda: in_parts("stock.picking", receipts, ship))
deliveries = timed("make deliveries", DELIVERIES, lambda: make_transfers(warehouse.out_type_id, shelf, customers, wanted))
timed("confirm deliveries", DELIVERIES, lambda: in_parts("stock.picking", deliveries, lambda some: some.action_confirm()))
timed("reserve deliveries", DELIVERIES, lambda: in_parts("stock.picking", deliveries, lambda some: some.action_assign()))


def read_quantities():
    env.invalidate_all()
    everything = env["product.product"].browse(products)
    return sum(one.qty_available for one in everything), sum(one.virtual_available for one in everything), sum(one.free_qty for one in everything)


before = timed("on hand, free and forecasted of every product", PRODUCTS, read_quantities)
timed("ship deliveries", DELIVERIES, lambda: in_parts("stock.picking", deliveries, ship))
after = timed("the same after shipping", PRODUCTS, read_quantities)
moves = env["stock.move"].search_count([("state", "=", "done")])
open_moves = env["stock.move"].search_count([("state", "not in", ("done", "cancel"))])
print("result: before %.0f %.0f %.0f, after %.0f %.0f %.0f, moves done %d, open %d" % (*before, *after, moves, open_moves))
