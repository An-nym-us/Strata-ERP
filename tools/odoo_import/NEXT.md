# What comes after the first version

Research notes only — from this checkout's Strata models and Odoo 18's public schema vocabulary.
No Odoo or Enterprise code was copied. Every table named here is already **left out** by the
first-version map, with counts, numeric sums and reasons in the report; its non-secret rows are
written to `not_carried/<table>.jsonl`.

The common reason these tables are not simply run through `/api/models/<model>/import` is that
they represent things that already happened. Importing a row must not send mail, confirm an
order a second time, move stock again or post an accounting entry again. The API's import mode
saves field values; it does not have a "historical, already done" mode for these models.

## Sales orders and lines

Odoo tables: `sale_order`, `sale_order_line`, `sale_order_option`, `sale_order_tag_rel`,
`sale_order_transaction_rel`, `sale_advance_payment_inv`, `sale_order_template`,
`sale_order_template_line`. Main columns on `sale_order`: `name`, `partner_id`, `state`,
`date_order`, `validity_date`, `client_order_ref`, `origin`, `user_id`, `company_id`,
`pricelist_id`, `currency_id`, `amount_untaxed`, `amount_tax`, `amount_total`, `note`; on
`sale_order_line`: `order_id`, `product_id`, `name`, `product_uom_qty`, `price_unit`,
`discount`, `price_subtotal`, `price_total`, `qty_delivered`, `qty_invoiced`, `display_type`.

Odoo states are `draft` (Quotation), `sent` (Quotation Sent), `sale` (Sales Order) and
`cancel`. Strata has `sale.order` and `sale.order.line` with those same four states. Its own
`SaleOrder::OnCreate` notices a new order created with `state='sale'`, first holds it as draft
so its lines can exist, then confirms it by writing `sale` — confirmation runs the sale engine
and creates deliveries. Saving a historical Odoo order with state `sale` through the ordinary
import would therefore perform that work again (or fail because lines are absent at
confirmation). Draft/sent/cancel orders may still run validation, company and product rules.
Nested `sale.order.line` rows cannot be represented by this flat table importer either.

What is needed: a deliberate migration path that either (a) creates the order without
confirmation and has a server operation restore its historical state and totals, or (b) imports
only non-confirmed orders and leaves historical confirmed ones out with a clear decision. The
server would refuse today: order state/side effects on create, missing lines at confirm time,
read-only computed totals (`amount_total` is computed), product/company rules, and any
delivery-generation side effect.

## Purchase orders

Odoo tables: `purchase_order`, `purchase_order_line`, `purchase_order_group_rel` and supplier/
picking relations. `purchase_order.state` is roughly `draft`, `sent`, `to approve`, `purchase`
(done) and `cancel`, with `date_order`, `partner_id`, `currency_id`, `amount_total`,
`picking_type_id`, `dest_address_id`. Strata has purchase models, but a confirmed purchase
creates receipt operations through the same stock engine. Importing it as done needs the same
historical-state design as sales orders, not a generic import.

## Stock: pickings, moves, move lines, quants

Odoo tables: `stock_picking`, `stock_move`, `stock_move_line`, `stock_quant`, `stock_location`,
`stock_warehouse`, `stock_picking_type`, `stock_route`, `stock_rule`, `stock_lot`,
`stock_package`, `stock_scrap`, `stock_inventory`, and their relation tables.
`stock_move.state` comes as `draft`, `waiting`, `confirmed`, `partially_available`,
`assigned`, `done`, `cancel`; `stock_move.product_uom_qty` is demand, `quantity`/`quantity_done`
depends on the Odoo minor version, and `stock_move_line` carries `quantity`, `picked`, `lot_id`,
`location_id`, `location_dest_id`. `stock_picking.state` mirrors its moves
(`draft`/`waiting`/`confirmed`/`assigned`/`done`/`cancel`).

Strata has `stock.move`, `stock.move.line`, `stock.picking` and `stock.quant`. In Strata,
done stock is history: `stock.move.state` is read-only, a done move's unit and history are
protected, and `_action_confirm` / `_action_assign` / `_action_done` are the engine's own
operations. Ordinary import cannot set the read-only state and would, at best, create draft
documents; calling the buttons would move stock a second time and change on-hand quantities.
There is no documented API operation that says "these moves and quants are history, do not
execute them". Needed: an explicit opening-balance / historical-stock migration endpoint (or a
server-side import mode) that writes quants and done move records as done, verifies quantities,
and resets sequences without running procurement. Keep pickings, moves and quants out until that
exists. `stock.location` and `stock.warehouse` could become an earlier narrow import once a
company/location mapping is decided.

## Invoices and accounting

Odoo tables: `account_move` (invoices/credit notes/journal entries), `account_move_line`,
`account_account`, `account_journal`, `account_payment`, `account_tax`, `account_tax_group`,
`account_analytic_line`, `account_reconcile_model`, `account_bank_statement` and payment
relations. Odoo 18 `account_move.state` is `draft`/`posted`/`cancel`; `move_type` includes
`out_invoice`, `out_refund`, `in_invoice`, `in_refund`, `entry`; `payment_state` is
`not_paid`/`in_payment`/`paid`/`partial`/`reversed`.

This checkout has **no accounting app and no `account.move` model** (grep finds only comments
about invoices and invoice address types). There is therefore nothing in Strata to receive the
rows. Even when an accounting app exists, posted entries must be imported as posted without
posting again or computing taxes again; that needs a dedicated migration mode. Keep all
`account_*` out from the first version.

## Messages, chatter, activities and mail

Odoo tables: `mail_message`, `mail_followers`, `mail_activity`, `mail_activity_type`,
`mail_template_attachment_rel`, `mail_notify_force_send`/settings, `mail_alias` and
`mail_tracking_value`. `mail_message` carries `model`, `res_id`, `message_type` (`email`,
`comment`, `notification`, `user_notification`, `auto_comment`, `email_outgoing`), `body`
(HTML), `subject`, `author_id`, `email_from`, `date`, `parent_id`, `subtype_id`, `attachment_ids`;
followers carry partner/channel and subtypes; activities carry `res_model`, `res_id`,
`activity_type_id`, `user_id`, `date_deadline`, `summary`, `note`.

Strata has a `mail` app with `mail.message`, `mail.thread` and activity mixins, and `res.partner`
has chatter. Importing messages through the ordinary import could trigger follower
notifications, activity assignments or mail scheduling. `tracking: false` and
`tracking_disable`/`import_file` context in Strata's import suppress notification and history
for records changed by an import, but that is a promise for imported records, not a guarantee
that every mail/follower/activity table and its HTML bodies can be reproduced without sending
anything. Attachments on messages also depend on a carried message's external id. Needed:
decide whether historical chatter is imported at all; if yes, send with a dedicated
"silent history" mode and test that no mail job/notification is created. Keep `mail_*` out now.

## Projects and tasks

Odoo tables: `project_project`, `project_task`, `project_task_user_rel`, `project_tags`,
`project_tag_rel`, `project_stage`, `project_task_type`, `project_milestone`,
`project_update`, and `project_task` hierarchy (`parent_id`, `child_ids`). Tasks carry
`name`, `project_id`, `stage_id`, `kanban_state` (`normal`, `done`, `blocked`), `priority`,
`date_deadline`, `planned_date_begin`, `allocated_hours`, `effective_hours`, `remaining_hours`,
`parent_id`, `user_ids`, `partner_id`, `tag_ids`, `description` (HTML), `active`.

Strata has `project.project`, `project.task`, `project.tags` and stages. Historical tasks and
their timesheets should be carried after contacts and products; the state (`stage_id`) is a
normal selection/foreign key, not a document confirmation, so this is a promising next step.
The HTML description needs a safe text/html decision, and `effective_hours`/remaining-hours
fields must be checked against what Strata computes rather than blindly written.

## Helpdesk, website, HR, POS and manufacturing

These all have substantial tables and are left out now. Strata has `helpdesk.ticket`,
`helpdesk.team`, tags and SLA models; Odoo's `helpdesk_ticket` has `team_id`, `stage_id`,
`partner_id`, `user_id`, `priority`, `ticket_type_id`, `sla_status`, and tags/relations.
Projects and helpdesk are the nearest candidates after products and contacts. Website pages,
HR/employees/leaves, POS orders/sessions and MRP orders all need decisions about whether they
are historical records, whether they trigger actions, and which Strata apps already exist.

## Smaller follow-ups found while building the first version

- Dynamic custom **many2many** fields and custom binary/file fields are not yet mapped from
  their Odoo relation tables; the first version carries custom scalar/selection/date/number/
  JSON/many2one fields when the exact model/field name exists on the server.
- `ir.model` metadata can name custom models whose table name differs from `model.replace('.','_')`
  only in unusual edited apps; the first version tries the metadata model name, the table name
  and the dot form, then leaves the table out safely if none is exposed.
- Odoo 18 can have translated fields as JSONB; the first version takes English (`en_US`, then
  another `en*`) and lists other-language values as notices. A language with only non-English
  content is left out with a reason. A later version could carry chosen languages once Strata
  has a language catalogue.
- Match rules for Odoo `ir_model_data`: existing currencies are found by ISO code and left as they are, countries/states by code, companies by exact name
  or `--company`. Other app-shipped external ids (roles, groups, users) are not remapped yet;
  users are always imported inactive without a password.
- The local page is intentionally synchronous per job (one job at a time) with a small
  meta-refresh progress page; a production UI could show per-table progress counters and allow
  cancelling between batches. The SQLite state already stores per-batch and per-file checkpoints.
- Files over 2 GB, and a single row/JSON request over Strata's 32 MB body limit, are refused by
  the server and listed; rows are split on request-size errors, but a single huge text value
  cannot be carried through the JSON import API. A future chunked text endpoint would be needed.
- Upload does not use Strata's `"good"` import mode; it uses `"test"` then `"save"` all-or-
  nothing batches, splitting refusals by half. This gives a clear refusing row and keeps
  external-id retries safe. Large imports make many `test` requests; a future server endpoint
  could validate a batch without a separate round-trip.
- Only Odoo 18.0 is accepted, with plain-SQL `COPY` dumps. 17/19, `INSERT` dumps and `PGDMP`
  are refused with a sentence. Real-world community/Enterprise/custom schemas were simulated
  with metadata tables and edited columns in tests, not tried against a real database.
- Real PostgreSQL/Odoo backups can have tables this map has never heard of; the `unknown` group,
  four-group invariant, warning banner and `not_carried` safety file are the intended way to
  discover and widen the map from real data.
