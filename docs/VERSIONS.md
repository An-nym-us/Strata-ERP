# What each version changed

Written by `node tools/versions.mjs --write` from what the program says it promises ([STABILITY.md](STABILITY.md)), kept at each release in
tests/versions, and from the first sentences of what [CHANGES.md](../CHANGES.md) says of the version, which has the rest. Not edited by hand.

## 0.9.0, not released yet

Since 2026-12-22:

**To know before updating**

- Do not build with Microsoft's compiler 14.51 or 14.52.
- The first login needs a code.
- The database manager is reached with a key.
- PostgreSQL on another computer needs a certificate that can be checked (`db_sslmode = verify-full`, `db_sslrootcert`).
- Memory is limited unless said otherwise (`limit_memory_mb`).
- What a request may hold counts its answer too, and all requests of a server together have a limit of their own (`limit_memory_all_mb`, half of the computer's memory unless said).
- A server that cannot take up another server's change of apps answers `503` until it can, and does no background job meanwhile.
- A change of apps is not taken for failed when it was saved.
- Work that was saved in part when another server changed the apps is not done again.
- A record rule that forbids, and that no installed app declares, forbids every record of its model to the roles it is on.
- A record named several times in `"ids"` is answered once, where it first stood.
- A background job may use an hour of the processor's time (`limit_time_cpu_cron`) and is stopped for good past it.
- Inventory's locations have shorter names, as in Odoo.
- A wrong password takes twice as long to refuse.
- A custom filter on a field that leads to other records can ask for text in their name again.
- The moving background of the home screen moves only where a graphics card draws it.
- Every start warns of a PostgreSQL user who may do too much.
- The certificate given on the Settings screen is shown only for the names it is made for.
- A Settings administrator no longer opens the PDF of a document that waits for a printer, and sees only what waits for printers of their companies.
- A document nobody printed for a week is deleted, one sender has at most 25 of a printer's 50 places, and in a copied or restored database what waited is put aside until somebody chooses Print again.
- On Windows the start also looks at a disk that is mounted in a folder.
- `strata apps check --rebuild` builds nothing where another account could change the compiler, the linker, the build tool or another file the build folder names, unless `--allow-unsafe-start` is typed.
- `strata master-password` leaves the owner, the group and the rights of `strata.conf` as they are, and changes nothing where it may not.
- Give the print helper an account of its own (tools/print-helper/README.md).
- On an encrypted connection a request has a set time to arrive, however it is cut up.
- Bringing a backup back takes three days at the most (`limit_time_restore`; `0` for no limit, as before), and the user it is brought back as should write nothing in PostgreSQL's own log.
- With `dbfilter`, `limit_memory_all_mb` is never exceeded by the databases together.
- A backup that could not be read whole is refused, while it is made and while it is brought back.
- A whole number above 9223372036854775807 in a request is refused (`400`; `422` where a session's companies are chosen), as a value and as an id.
- A file asked for in more than 16 pieces at once is sent whole.
- Files leave half a gigabyte of the disk free (`files_free_mb`).
- A piece of a file is 256 KB at the least, but for the last one.
- `strata.apps.…` in the system parameters is written by `strata apps check` and the Apps screen alone, as `database.…` is by Strata itself.
- An all-or-nothing batch (`/api/rpc/atomic`) may last ten minutes (`limit_time_batch`), all its calls together; past that it is stopped and nothing of it is kept.
- Files imported at the same moment that name the same external ids are done one after the other, so that each finds what the one before it made.
- What keeps a record from being deleted is said only to who may know of it.
- A request may last an hour (`limit_time_request`), all the calls it brings together; it had no limit before.
- Reading a file into rows (`POST /api/sheets/read`) is for whoever may import (`base.group_allow_import`), as the import screen always was, and one file is read at a time.
- Behind a front door (`dbfilter`) a request ends when its browser goes away, where a server without one ended it already.
- What a request takes to read is counted by what it is made of, for every address, `/api/session` too, where it was not counted at all.
- A search counts what it finds while it finds it, toward `limit_memory_mb`.
- The conditions of a search follow at most 1,000 links to other records (`partner_id.name`, `tag_ids`, `any`).
- A text for emails that comes out longer than 1 MB is not sent, however short it is written.
- The inbox and the activities in the top bar show the first 1,000 bytes of a long text (message, summary, name of a record, of a person or of a kind of activity) and the people named in what they show; the record shows all of it.
- An answer to a page opened from an email is 64 KB at the most (`/open/`, status 413).
- Menu entries deeper than ten levels are not shown.
- A background import or export counts the request it was started with, as that request itself was counted, and gives up at once when it is too large.
- Printing, exporting and importing count all the memory they take against `limit_memory_mb`, before they take it, and what is past it is refused in plain words.
- What is too long for the paper is cut.
- Changes to a view keep to a view's limits after each of them, not only once all are made, and an XPath counts for more of what they may cost together.
- Moving an element into itself, or into the place of itself that is replaced, is refused; the first did nothing, the second lost the element.
- Some texts have a longest length when they are written.
- `web.base.url` counts for the website only as an address of at most 300 letters that begins with `http://` or `https://`.
- A page of the website has at most 5,000 lines and cells in its lists and tables together, and an arrangement of a screen or a page 150,000 commas and opening brackets.
- A filter made in Studio has 200 rules together with those about linked records, and the way to a field 200 letters.
- What a request or a background job takes of the computer's memory counts whole, not only its records and its answer.
- On Windows, build your own apps anew to have their memory counted (`strata_add_app` does the rest).
- A list and a board follow what is typed in the search field, a moment after the last letter and without Enter.
- The counter of a list takes places.
- Sales needs Inventory now.
- Inventory insists on less, as in Odoo.
- A delivery or a receipt in several steps goes one step at a time, as in Odoo since 18.
- Goods that arrive are held for the deliveries that wait for them, first come first served, and a delivery made to order waits for its own goods and takes none from the shelf.
- A confirmed order is cancelled, not deleted, and a line of it is set to 0.
- A company with records of its own is archived, not deleted.
- An update goes through a large table in parts of 10,000 records, so a table may be larger than the memory.
- Reordering rules are looked at as soon as goods are asked for, not only once a day.
- A customer's credit limit warns and never refuses.
- An order starts in its salesperson's own warehouse where they have one.
- Several batches can be merged into one.
- A wave is a pick round over chosen lines.
- Inventory's menus are fewer, and each thing has one place.
- A lot, a serial number or an expiration date is asked for only of products that have them.
- A transfer has buttons for its scrap, returns, corrections and backorders only once it has some.
- Settings.
- A button that counts records and finds none stands behind "More", on every form; on a phone it is the last of the row.
- On a round more can be picked than was asked for, and the goods can be said to come from another shelf.
- A batch's day can be typed, for all its transfers, and goods can be packed into several new packages of one size.
- A cancelled order set back to a draft may ask for less than was delivered or received.
- Packages can stand in packages, one transfer can be split into two, and alike lines of a transfer become one.
- A sales order has a promised day, a shipping policy and a lock.
- A delivery is in the product's own unit, whatever unit the order's line is in.
- A purchase above the company's amount waits for approval by a Purchase administrator, once the company switches that on.
- A vendor can be reminded by email some days before their goods are expected, once the company switches that on and the vendor is set to it.
- The products of an order can be chosen from their cards.
- Goods of one line that are put on several shelves go on by the rule of their own shelf, each with a step of its own, and those of a shelf no rule names stay there.
- Purchase agreements, an app of their own.
- Labels for products, for what a transfer moves, for lots, locations and packages, on a roll or on sheets, with their barcode.
- Requests to one vendor can be merged by hand, and a vendor's contact says how much of what they were to deliver came by the promised day.
- Each vendor says which needs share one request.
- A reordering rule may name a vendor's price and a multiple, a manual one may be snoozed and given a number by hand, and Replenish on a product orders without a rule.
- A reordering rule may be for one location.
- The Replenishment menu shows what runs short by itself.
- A confirmed sales order is not confirmed a second time.
- What was delivered or received of a service is typed; goods are counted from their transfers.
- A person's columns, kept filters and their defaults are each person's own; a default filter counts for one company.
- A quotation or a purchase order goes out by one button, Send by Email, with its PDF.
- Discounts, once Settings > Sales switches them on.
- An order line may ask for less than nothing.
- A reordering rule says by which day to order.
- A reordering rule suggests its minimum and maximum.
- Price lists, once Settings > Sales switches them on.
- A line of a confirmed order may sell another product while nothing of it is under way; the other one is delivered then.
- A product's form leads to its reordering rules, and Automate lets a manual rule order now and by itself from then on.
- The Sales menu is laid out anew.
- A list's own buttons stand beside its title while records are picked, no longer inside the gear (on a phone they stay there).
- An administrator changes a screen's XML in the browser, in debug mode.
- What an unsorted letter quotes is asked for by another name.
- Settings > Emails says how email stands.
- What stays as it is, is written down (docs/STABILITY.md), and Strata has a version of its own from here on.
- Two methods of the mail app take something else.
- Strata connects to no address inside on a record's word.
- Kept mail passwords and what providers permitted are sealed anew at the first start, which needs the key.
- An upgrade leaves the addresses of a mail provider that has a client ID alone (the sign-in page, the address for permissions and its mail servers), so that a tenant written into them stays.
- From people nobody here knows at most 100 letters go on records by themselves within two hours, or as many megabytes as `mail.tray_megabytes` says; what comes after waits under Emails to Sort.
- What an email to sort quotes below its own words is shown only to those who may read the record it answers, and so is the file with the whole letter.
- What a phone makes its two-factor codes from is sealed in the database, those there are at the first start.
- Every server of a database needs the same `secrets.key`, and one that has another says so in its log at each start and in Settings, Notices.
- On Windows a crash leaves none either, and no entry in the Application log.
- What is saved is worked out from what counts at that moment.
- The notice of a crash is there now.
- A server that ended without being able to write anything down is told of too.
- A sequence gives its numbers to code alone.
- An error that was passed over is told or stands in the log now.
- A trouble in one thread of the server no longer ends the server.
- A mail provider's next permission is asked for only where it can be saved.
- Wrong passwords count for the address they come from as well, whatever logins they were for.
- One address holds only so many of the server's threads by sending slowly.
- Where a user's links to choose a password go is for the user and for who manages users (Access Rights) to say.
- What a company shows of its contact (name, tax number, address) is written by who may write that company.
- Whoever manages users does it for users the record rules let them change.
- A scheduled action (`ir.cron`) calls only a method whose name begins with `_cron_`, one its model has.
- Nobody writes rows of `ir.job` by hand, whatever the access rights say; `stop`, `try_again` and `put_aside` are for whoever sees the job.
- People take turns.
- `Base::Later` is refused to an AI agent, as its requests for later were.
- The search field looks for typed words in one field at a time as well, records of a link chosen by name among them, and offers for every model, without a line in its search view, the list's columns to search and group by, the months, quarters and years of its dates, and what is archived.
- A kept search (`ir.filters`) can be the one a screen starts with (`is_default`, for the window action in `action_id`, 0 for all of the model).
- A text looked for in a link (`[('partner_id', 'ilike', 'acme')]`, and `like`, `=ilike` and their opposites) is looked for in the names of the records it leads to, as in Odoo; so far it was refused, also when a custom filter said "name contains".
- `read_group` takes `"limit"` with `"expand".
- A view is refused whose widget cannot draw its field, naming both.
- A page's `Content-Security-Policy` can ask for less than the web client's, and no longer for more.
- A text or a list of conditions that an app hands over with a length and no start, or from an address where none can stand, refuses the one request.
- A text, a list of ids or a list of conditions too long for its length in 32 bits is refused.
- A view can be a layer (`ir.ui.view.layer`).
- Inside the `<field>` of a link a client is sent views of the linked model only.
- `optional="1"` on one change of a view leaves it out while what it writes of is not there.
- `and_groups` on a part of a view.
- `Base::WholeView` gives a view with the roles of its parts and what was left out, under `Sudo()` alone.
- `Optional()` and `_optional` for what an app adds to a model that may not be installed; `Env.HasModel` and `Records.HasField` ask.
- `ir.client.screen`.
- A search method is given the value in the field's own kind (a day, a moment, "not set" as the empty value), and never one the field could not hold.
- A typed call works as the records it is called on, also inside the engine.
- `<button type="email" name="%(app.text)d" document="%(app.document)d"/>` gets a letter ready in the chatter.
- `_document_sent` and `_document_taken_back` (`Mail::DocumentSent`, `Mail::DocumentTakenBack`) are called on the record once its document went to a customer, and once that was taken back in the seconds there are for it.
- A model that links to another has a smart button on its form by itself, with a count of what the reader may read.
- The button box is drawn in the top row beside the record's name, no longer in the sheet; views need no change.
- `InsidersOnly("kind=note")`, in a class `static constexpr FInsidersOnly _insiders_only{"kind=note"};`.
- Notes stand below the messages in a place of their own, for Internal Users alone.
- An email text that names `message_ids` is refused, and one kept before leaves the place open.
- A screen's XML can be changed in the browser by the Settings role (README.md, "Views, actions and menus").
- A link of none read by its name (`Related("parent_id")`) or its typed field is none of the model it leads to, as `Mapped` gives.
- `Increment` past the largest or smallest whole number is refused, on both storages.
- A method called by its name or a route that runs out of memory while its answer is made says so as an error instead of ending the server.
- A library built before its interface was released (its table of host functions is not the one that interface ended with) is refused.
- A link marked `CheckCompany()` on `res.company` must lead to a record that company shares.
- A file row that names bytes in the store, made, copied or changed, is refused before it is written unless another file still names them or the same work stored them.
- The furthest days, those of the furthest moments, are kept in PostgreSQL as its infinities, and its infinities are read as the furthest moments and days also from totals it writes out.
- `AddByKey` adds to a record that is there without holding its key, and holds the key only to make one.
- Deleting a record with children very deep below it no longer ends the server.
- A program that works with Strata itself (`Strata/Host.h`; apps do not) makes a `Host::FProgramRun` first in its `main()` and keeps it to the end.
- What works with the SDK and has neither `STRATA_APP()` nor the host (a small program of your own, a second library beside an app, a library with a `strata_app_entry` written by hand) writes `STRATA_KEEPS` once, in one of its files and outside of any namespace.
- `Detail::BindKeys()` is gone.
- The apps of a folder are mounted in the order of what they depend on, no longer by name alone, and a method means what the app says that has it, no longer what the first app says that calls it.
- A search path goes through at most 8 fields (`order_id.partner_id.name` goes through three), in a search, a rule, a filter, a view and a printed layout.
- A view's change may not replace the whole view (`<xpath expr="/" position="replace">`).

**Gone**

`mail.received.earlier`, `res.partner.sale_default_credit`

**Changed**

- was: method mail.mailbox.connect_mailbox takes (integer, text, text, text) and gives boolean
- was: method mail.notification.mark_read takes () and gives boolean
- was: option limit_memory_mb unless said 0

**New models**

`ir.apart`, `ir.client.screen`, `ir.follow`, `ir.follower`, `ir.outgoing`, `ir.ui.view.change`, `mail.mailbox.attempt`, `product.category`, `product.label.layout`, `product.label.layout.line`, `product.pricelist`, `product.pricelist.item`, `product.product`, `product.product.activity`, `product.product.message`, `product.removal`, `product.replenish`, `product.supplierinfo`, `product.tag`, `purchase.order`, `purchase.order.activity`, `purchase.order.line`, `purchase.order.message`, `purchase.requisition`, `purchase.requisition.activity`, `purchase.requisition.line`, `purchase.requisition.message`, `purchase.vendor.reminder`, `sale.customer.credit`, `sale.customer.pricelist`, `sale.order.discount`, `stock.add.to.wave`, `stock.at.date`, `stock.at.date.line`, `stock.backorder.confirmation`, `stock.backorder.confirmation.goods`, `stock.backorder.confirmation.line`, `stock.change.product.qty`, `stock.contact.places`, `stock.correction`, `stock.correction.activity`, `stock.correction.line`, `stock.correction.message`, `stock.count`, `stock.count.activity`, `stock.count.line`, `stock.count.message`, `stock.forecast`, `stock.forecast.line`, `stock.location`, `stock.lot`, `stock.lot.activity`, `stock.lot.message`, `stock.move`, `stock.move.line`, `stock.orderpoint.snooze`, `stock.package`, `stock.package.type`, `stock.picking`, `stock.picking.activity`, `stock.picking.batch`, `stock.picking.message`, `stock.picking.type`, `stock.put.in.pack`, `stock.put.in.pack.line`, `stock.putaway.rule`, `stock.quant`, `stock.quant.relocate`, `stock.replenishment.info`, `stock.return.picking`, `stock.return.picking.line`, `stock.route`, `stock.rule`, `stock.scrap`, `stock.scrap.activity`, `stock.scrap.message`, `stock.scrap.reason.tag`, `stock.storage.category`, `stock.storage.category.capacity`, `stock.user.warehouse`, `stock.warehouse`, `stock.warehouse.orderpoint`, `stock.warehouse.orderpoint.activity`, `stock.warehouse.orderpoint.message`, `studio.screen`, `studio.side`, `studio.version`, `uom.category`, `uom.uom`, `website`, `website.forward`, `website.message`, `website.page`, `website.page.version`, `website.picture`, `website.section`, `website.version`

**New fields**

`helpdesk.team.message` (`by_email`, `record_went_on`), `helpdesk.ticket.message` (`by_email`, `record_went_on`), `ir.filters` (`action_id`), `ir.mail_server` (`last_error`, `last_sent`, `tested_on`), `ir.model.data` (`changed`), `ir.module.module` (`front_page`), `ir.notice.message` (`by_email`, `record_went_on`), `ir.printer.job` (`aside`, `of_other_account`, `waits_since`), `ir.ui.view` (`layer`), `loyalty.card` (`buyer_id`, `company_credit_limit`, `consignment_vendor`, `credit_to_invoice`, `group_on`, `group_rfq`, `on_time_rate`, `picking_warn`, `picking_warn_msg`, `property_product_pricelist`, `property_stock_customer`, `property_stock_supplier`, `purchase_order_count`, `purchase_order_ids`, `receipt_reminder_email`, `reminder_date_before_receipt`, `show_credit_limit`, `use_partner_credit_limit`), `mail.mail` (`came_back`, `server_id`), `mail.message` (`by_email`, `record_went_on`), `mail.received` (`meant_for`, `problem`, `quoted`), `project.project` (`all_tasks_closed`, `first_date`, `first_date_start`, `task_completion_percentage`), `project.project.message` (`by_email`, `record_went_on`), `project.task` (`first_date_begin`, `first_date_deadline`), `project.task.message` (`by_email`, `record_went_on`), `res.company` (`internal_transit_location_id`, `inventory_loss_location_id`, `scrap_location_id`), `res.config.settings` (`count_approval_value`, `days_to_purchase`, `front_page_id`, `group_auto_done_setting`, `group_discount_per_so_line`, `group_lot_on_delivery_slip`, `group_product_pricelist`, `group_send_reminder`, `group_stock_multi_locations`, `group_stock_picking_batch`, `group_stock_production_lot`, `group_stock_tracking_owner`, `group_tracking_lot`, `group_uom`, `group_warning_stock`, `horizon_days`, `po_double_validation_amount`, `po_lock`, `po_order_approval`, `quotation_validity_days`, `security_lead`, `stock_approvals`, `use_credit_limit`), `res.partner` (`buyer_id`, `company_credit_limit`, `consignment_vendor`, `credit_to_invoice`, `group_on`, `group_rfq`, `on_time_rate`, `picking_warn`, `picking_warn_msg`, `property_product_pricelist`, `property_stock_customer`, `property_stock_supplier`, `purchase_order_count`, `purchase_order_ids`, `receipt_reminder_email`, `reminder_date_before_receipt`, `show_credit_limit`, `use_partner_credit_limit`), `res.partner.message` (`by_email`, `record_went_on`), `res.users` (`buyer_id`, `company_credit_limit`, `consignment_vendor`, `credit_to_invoice`, `email_awaits_confirmation`, `email_until_confirmed`, `group_on`, `group_rfq`, `on_time_rate`, `picking_warn`, `picking_warn_msg`, `property_product_pricelist`, `property_stock_customer`, `property_stock_supplier`, `property_warehouse_id`, `purchase_order_count`, `purchase_order_ids`, `receipt_reminder_email`, `reminder_date_before_receipt`, `show_credit_limit`, `use_partner_credit_limit`), `res.users.session` (`wrong_codes`), `res.users.settings` (`gantt_moves_waiting`, `property_warehouse_id`), `sale.order` (`client_order_ref`, `commitment_date`, `currency_id`, `currency_rate`, `date_confirmed`, `delivery_count`, `delivery_status`, `effective_date`, `expected_date`, `is_expired`, `locked`, `partner_credit_warning`, `partner_shipping_id`, `picking_ids`, `picking_policy`, `pricelist_id`, `total_in_company`, `warehouse_id`), `sale.order.line` (`currency_id`, `customer_lead`, `discount`, `move_ids`, `price_proposed`, `price_subtotal`, `product_id`, `product_uom_category_id`, `product_uom_id`, `product_uom_qty`, `product_updatable`, `qty_available_today`, `qty_delivered`, `qty_delivered_method`, `route_ids`, `virtual_available_at_date`), `sale.order.message` (`by_email`, `record_went_on`)

**New methods**

`ir.mail_server` (`send_test_letter`), `ir.printer.job` (`print_again`, `take_back`), `project.project` (`action_plan_anew`), `res.config.settings` (`mail_state`, `mail_test`), `res.partner` (`action_new_order`), `sale.order` (`action_cancel`, `action_draft`, `action_lock`, `action_quotation_sent`, `action_unlock`, `catalog_cards`, `catalog_put`)

**New settings**

`allow_unsafe_start`, `apps_allowed`, `apps_read_once`, `apps_trust_folder`, `db_maxconn`, `db_read_hosts`, `db_restore_password`, `db_restore_user`, `db_sslrootcert`, `demo_disk_mb`, `files_free_mb`, `files_most_mb`, `limit_memory_all_mb`, `limit_time_batch`, `limit_time_cpu_cron`, `limit_time_request`, `limit_time_restore`, `mail_connections`, `mail_inside_addresses`, `mail_refused_addresses`, `public_demo`
