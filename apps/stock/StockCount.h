// Counts: the document in which people write down what is really on the shelves (stock.count, stock.count.line), what it
// adds to products, places, stock and settings. The steps are in StockCount.cpp
// (the document), StockCountLine.cpp (counting), StockCountPost.cpp (approving and posting), StockCountCorrected.cpp (what
// a correction of a transfer does to them) and StockCountCycle.cpp (the counts that make themselves, and "Request a Count").
#pragma once

#include "StockMoves.h"

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	// What one unit of a product is worth when a count's differences are added up. `bVouchedFor`: an Inventory administrator
	// set it, so it may decide whether a counter posts alone; the sales price does not, as every Inventory user changes it.
	struct FUnitValue
	{
		double Value = 0;
		bool bVouchedFor = false;
	};
	FUnitValue UnitValueOf(const Strata::FRecordset& Product);
} // namespace Stock

// class ResConfigSettings(models.TransientModel):
//     _inherit = 'res.config.settings'
//
// What a counter may post without an administrator, for each company.
struct FStockCountSettings : Strata::TExtend<FStockCountSettings, FStockSettings>
{
	STRATA_MODEL_CLASS(FStockCountSettings)
	Strata::FFloat CountApprovalValue = Float("count_approval_value").String("Count differences posted without approval").Help("A counter posts a count whose differences are worth this much together, or less. Above it, and for products without a \"Value in Counts\", an Inventory administrator approves. 0: every difference is approved.").Default(0.0);
};

// class ProductProduct(models.Model):
//     _inherit = 'product.product'
struct FStockCountProduct : Strata::TExtend<FStockCountProduct, FProductProduct>
{
	STRATA_MODEL_CLASS(FStockCountProduct)
	Strata::FChar Barcode = Char("barcode").Copy(false).Index().Help("What a scanner reads on the product.");
	// later: the product's cost (standard_price) takes its place once there is one for each company (framework piece F8).
	Strata::FMonetary CountValue = Monetary("count_value").String("Value in Counts").Groups("stock.group_stock_manager").Help("What one unit is worth when it is decided whether a counter may post a difference alone. Empty or 0: an administrator approves every difference of the product.");

	Strata::FConstraint CountValueNotNegative = Check("count_value_not_negative", Strata::FDomain{{.Field = "count_value", .OperatorCode = ST_GE, .Value = 0.0}}, "The value in counts cannot be negative.");
};

// class StockLocation(models.Model):
//     _inherit = 'stock.location'
//
// When a place is counted next follows how often it is to be counted.
struct FStockCountPlace : Strata::TExtend<FStockCountPlace, FStockLocation>
{
	STRATA_MODEL_CLASS(FStockCountPlace)
	STRATA_AFTER_CHANGE("_plan_next_count", PlanNextCount, "cyclic_inventory_frequency", "next_inventory_date")
	void PlanNextCount_Implementation();
};

// class StockQuant(models.Model):
//     _inherit = 'stock.quant'
struct FStockCountQuant : Strata::TExtend<FStockCountQuant, FStockQuant>
{
	STRATA_MODEL_CLASS(FStockCountQuant)
	// Asks for the selected stock to be counted: a count of each warehouse with exactly these lines, started.
	STRATA_METHOD("action_request_count", RequestCount)
	std::string RequestCount_Implementation();
};

// class StockCount(models.Model):
//     _name = 'stock.count'
//
// A count: which stock is counted, by whom, and what came of it. Nothing stands still while people count: a line remembers
// what stock said when it was counted, and what is posted is the difference between the two, whatever moved since.
struct FStockCount : Strata::TModel<FStockCount>
{
	STRATA_MODEL_CLASS(FStockCount)
	static constexpr auto _name = "stock.count";
	static constexpr auto _description = "Stock Count";
	static constexpr auto _inherit = "mail.thread, mail.activity.mixin";
	static constexpr auto _order = "id desc";

	Strata::FChar Name = Char("name").String("Number").Required().Default("/").Copy(false).Readonly().Index();
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().DefaultFrom("_default_company").Index();
	Strata::FMany2one WarehouseId = Many2one("warehouse_id", "stock.warehouse").String("Warehouse").DefaultFrom("_default_warehouse").Index().OnDelete(Strata::Restrict);
	Strata::FSelection Kind = Selection("kind", {{"full", "Full"}, {"cycle", "Cycle"}, {"spot", "Spot"}}).String("Kind").Required().Default("full").Help("Full: everything there is. Cycle: the places whose turn it is. Spot: what somebody asked for.");
	Strata::FMany2many LocationIds = Many2many("location_ids", "stock.location").String("Locations").Help("What is in these places and under them. Empty: the whole warehouse.");
	Strata::FMany2many ProductIds = Many2many("product_ids", "product.product").String("Products").Help("Only these products, and those of the categories chosen. Both empty: every product.");
	Strata::FMany2many CategIds = Many2many("categ_ids", "product.category").String("Product Categories");
	Strata::FBoolean Blind = Boolean("blind").Default(false).Tracking().Help("Those who count do not see what stock says, only that they are to count. Only an Inventory administrator sees it, and switches this off again.");
	Strata::FSelection State = Selection("state", {{"draft", "Draft"}, {"in_progress", "Counting"}, {"to_approve", "To Approve"}, {"posted", "Posted"}, {"cancel", "Cancelled"}}).String("Status").Required().Default("draft").Readonly().Copy(false).Tracking().Index();
	Strata::FMany2one UserId = Many2one("user_id", "res.users").String("Responsible").DefaultFrom("_default_user").Tracking().Assigns();
	// For numbers written on paper and typed in later: they are compared with the stock of that moment, not of now.
	Strata::FDatetime CountedAt = Datetime("counted_at").String("Sheet Counted At").Copy(false).Tracking().Help("When the shelves were counted, for numbers typed in later from a printed sheet. Empty: each number counts from the moment it is typed.");
	Strata::FDatetime DateStart = Datetime("date_start").String("Started").Readonly().Copy(false);
	Strata::FDatetime DatePosted = Datetime("date_posted").String("Posted On").Readonly().Copy(false).Index();
	Strata::FMany2one PostedById = Many2one("posted_by_id", "res.users").String("Posted By").Readonly().Copy(false);
	Strata::FMany2one ApprovedById = Many2one("approved_by_id", "res.users").String("Approved By").Readonly().Copy(false).Help("Empty where the differences were small enough for the counter to post alone.");
	// The day the cycle job made it for: one count of a warehouse and day, however many servers run the job.
	Strata::FDate CycleDate = Date("cycle_date").String("Cycle Day").Readonly().Copy(false);
	Strata::FOne2many LineIds = One2many("line_ids", "stock.count.line", "count_id").String("Lines").Copy(false);

	// Whether those who count may not know what stock says: while it is blind and not posted. Kept apart from both, and
	// secret: a form being filled in may say anything of "blind" and "state" (the server takes them as they would be saved,
	// to answer it), and must not be answered with what they hide.
	Strata::FBoolean HidesStock = Boolean("hides_stock").Default(true).Copy(false).Secret();

	// Kept when it is posted, for the reports.
	Strata::FFloat Accuracy = Float("accuracy").String("Accuracy (%)").Digits(1).Readonly().Copy(false).Help("Of the lines counted, those where stock was right.");
	Strata::FMonetary ValueLost = Monetary("value_lost").String("Value Missing").Readonly().Copy(false);
	Strata::FMonetary ValueFound = Monetary("value_found").String("Value Found").Readonly().Copy(false);

	// Worked out for whoever reads it. What tells of differences is empty for those who may not know them (StockCountLine.cpp).
	Strata::FInteger LineCount = Integer("line_count").String("Lines to Count").Compute("_compute_progress").Depends({"line_ids", "line_ids.counted_at"});
	Strata::FInteger CountedCount = Integer("counted_count").String("Lines Counted").Compute("_compute_progress").Depends({"line_ids", "line_ids.counted_at"});
	Strata::FFloat Progress = Float("progress").String("Progress").Digits(0).Compute("_compute_progress").Depends({"line_ids", "line_ids.counted_at"});
	Strata::FInteger DifferenceCount = Integer("difference_count").String("Lines That Differ").Compute("_compute_differences").Depends({"hides_stock", "state", "value_lost", "value_found", "line_ids", "line_ids.hides_stock", "line_ids.counted_at", "line_ids.stock_difference", "line_ids.product_id"});
	Strata::FMonetary DifferenceValue = Monetary("difference_value").String("Value of the Differences").Compute("_compute_differences").Depends({"hides_stock", "state", "value_lost", "value_found", "line_ids", "line_ids.hides_stock", "line_ids.counted_at", "line_ids.stock_difference", "line_ids.product_id"}).Help("What is missing and what is too much, added up.");

	Strata::FConstraint OneCycleADay = Unique("stock_count_cycle_day_uniq", {"warehouse_id", "cycle_date"}, "The cycle count of this warehouse and day is there already.");
	Strata::FRecordRule CompanyRule = Rule("stock_count_comp_rule", LOCTEXT("RuleCountCompany", "Counts of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	STRATA_METHOD("_default_company", DefaultCompany)
	Strata::FValue DefaultCompany_Implementation();
	STRATA_METHOD("_default_warehouse", DefaultWarehouse)
	Strata::FValue DefaultWarehouse_Implementation();
	STRATA_METHOD("_default_user", DefaultUser)
	Strata::FValue DefaultUser_Implementation();
	STRATA_METHOD("_compute_progress", ComputeProgress)
	void ComputeProgress_Implementation();
	STRATA_METHOD("_compute_differences", ComputeDifferences)
	void ComputeDifferences_Implementation();

	STRATA_METHOD("create", NumberOnCreate)
	Strata::FRecordset NumberOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", GuardOnWrite)
	bool GuardOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", GuardOnUnlink)
	bool GuardOnUnlink_Implementation(Strata::FSuper Super);

	// The buttons, each with what there is to say.
	STRATA_METHOD("action_start", Start)
	std::string Start_Implementation();
	STRATA_METHOD("action_zero_rest", ZeroRest)
	std::string ZeroRest_Implementation();
	STRATA_METHOD("action_finish", Finish)
	std::string Finish_Implementation();
	STRATA_METHOD("action_approve", Approve)
	std::string Approve_Implementation();
	STRATA_METHOD("action_send_back", SendBack)
	void SendBack_Implementation();
	STRATA_METHOD("action_cancel", Cancel)
	bool Cancel_Implementation();

	// Every day, for the places whose turn it is: a draft count of each warehouse (data/count_data.xml).
	STRATA_METHOD("_cron_make_cycle_counts", MakeCycleCounts)
	void MakeCycleCounts_Implementation();
};

// class StockCountLine(models.Model):
//     _name = 'stock.count.line'
//
// One product at one place, of one lot, package and owner, and how much of it was counted.
struct FStockCountLine : Strata::TModel<FStockCountLine>
{
	STRATA_MODEL_CLASS(FStockCountLine)
	static constexpr auto _name = "stock.count.line";
	static constexpr auto _description = "Stock Count Line";
	static constexpr auto _rec_name = "product_id";
	static constexpr auto _order = "location_id, product_id, id";

	Strata::FMany2one CountId = Many2one("count_id", "stock.count").String("Count").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Related("count_id.company_id").Store().Readonly().Index();
	Strata::FMany2one LocationId = Many2one("location_id", "stock.location").String("Location").Required().OnDelete(Strata::Restrict).Index();
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Required().OnDelete(Strata::Restrict).Index();
	Strata::FMany2one LotId = Many2one("lot_id", "stock.lot").String("Lot/Serial Number").Groups("stock.group_production_lot").OnDelete(Strata::Restrict);
	Strata::FBoolean HasLots = Boolean("has_lots").String("Has Lots or Serial Numbers").Related("product_id.has_lots").Groups("stock.group_production_lot").Readonly();
	Strata::FChar LotName = Char("lot_name").String("New Lot/Serial").Groups("stock.group_production_lot").Help("The number on the goods, when it is not among the known ones yet.");
	Strata::FMany2one PackageId = Many2one("package_id", "stock.package").String("Package").Groups("stock.group_tracking_lot").OnDelete(Strata::Restrict);
	Strata::FMany2one OwnerId = Many2one("owner_id", "res.partner").String("Owner").OnDelete(Strata::Restrict);
	Strata::FMany2one UomId = Many2one("uom_id", "uom.uom").String("Unit").Related("product_id.uom_id").Readonly();
	Strata::FFloat QtyCounted = Float("qty_counted").String("Counted").Digits(Stock::QuantityDigits).Help("Empty until somebody counted it. 0: there is none.");
	Strata::FDatetime CountedAt = Datetime("counted_at").String("Counted At").Readonly().Copy(false);
	Strata::FMany2one CountedById = Many2one("counted_by_id", "res.users").String("Counted By").Readonly().Copy(false);
	Strata::FBoolean Unexpected = Boolean("unexpected").String("Found").Readonly().Default(false).Help("Found on the shelf without being on the list.").Copy(false);
	Strata::FText Note = Text("note").String("Note");
	Strata::FSelection State = Selection("state", {{"draft", "Draft"}, {"in_progress", "Counting"}, {"to_approve", "To Approve"}, {"posted", "Posted"}, {"cancel", "Cancelled"}}).String("Status").Required().Default("draft").Readonly().Copy(false);

	// What stock said when the line was counted (never copied to another line, as the rest of what was counted), and how far that is from what was counted. Never sent to anybody: the
	// fields below show them to those who may know.
	Strata::FFloat StockWhenCounted = Float("stock_when_counted").Digits(Stock::QuantityDigits).Default(0.0).Secret().Copy(false);
	Strata::FFloat StockDifference = Float("stock_difference").Digits(Stock::QuantityDigits).Default(0.0).Secret().Copy(false);
	// The pieces were counted one by one, and stock said something else in between: nobody knows whether those that left or
	// came are in the number. Shown to administrators alone, as it tells a blind counter something of the stock.
	Strata::FBoolean ChangedWhileCounted = Boolean("changed_while_counted").String("Stock Changed While Counting").Default(false).Readonly().Copy(false).Groups("stock.group_stock_manager").Help("Goods moved between the first and the last piece counted here. Have the line counted again when the difference is not what you expect.");
	// As its count's: a form may give the line any count.
	Strata::FBoolean HidesStock = Boolean("hides_stock").Default(true).Secret().Copy(false);
	// 0 while the line is counted and its count is open, else the count's own id: the key below then lets no two open
	// counts have the same stock counted, which would post one difference twice.
	Strata::FInteger OpenSlot = Integer("open_slot").Required().Default(0).Secret().Copy(false);

	Strata::FFloat QtyExpected = Float("qty_expected").String("Expected").Digits(Stock::QuantityDigits).Compute("_compute_expected").Depends({"hides_stock", "state", "counted_at", "stock_when_counted", "stock_difference", "unit_value", "product_id", "location_id", "lot_id", "package_id", "owner_id"});
	Strata::FFloat QtyDifference = Float("qty_difference").String("Difference").Digits(Stock::QuantityDigits).Compute("_compute_expected").Depends({"hides_stock", "state", "counted_at", "stock_when_counted", "stock_difference", "unit_value", "product_id", "location_id", "lot_id", "package_id", "owner_id"});
	Strata::FMonetary DifferenceValue = Monetary("difference_value").String("Value").Compute("_compute_expected").Depends({"hides_stock", "state", "counted_at", "stock_when_counted", "stock_difference", "unit_value", "product_id", "location_id", "lot_id", "package_id", "owner_id"});

	// Kept when the count is posted, for history and the reports.
	Strata::FSelection Outcome = Selection("outcome", {{"right", "Right"}, {"missing", "Missing"}, {"found", "Too Much"}}).String("Outcome").Readonly().Copy(false);
	Strata::FDatetime DatePosted = Datetime("date_posted").String("Posted On").Readonly().Index().Copy(false);
	Strata::FMonetary UnitValue = Monetary("unit_value").String("Unit Value").Readonly().Copy(false);
	Strata::FMany2one MoveId = Many2one("move_id", "stock.move").String("Adjustment").Readonly().OnDelete(Strata::Restrict).Index().Copy(false);

	// What a scanner or a person types to find a line: the place's barcode or name, the product's, the lot, the package.
	Strata::FChar FindText = Char("find_text").String("Place, Product or Number").Compute("_compute_find_text").Depends({"location_id", "product_id", "lot_id", "package_id"}).Search("_search_find_text");

	Strata::FConstraint OncePerCount = UniqueKey("stock_count_line_key", {"count_id", "product_id", "location_id", "lot_id", "package_id", "owner_id"}, "This count has a line for that already: search for it and count it there.");
	Strata::FConstraint OnceAmongOpen = UniqueKey("stock_count_line_open_key", {"open_slot", "product_id", "location_id", "lot_id", "package_id", "owner_id"}, "Another count that is still open has counted this already.");
	Strata::FConstraint CountedNotNegative = Check("qty_counted_not_negative", Strata::FDomain{{.Field = "qty_counted", .OperatorCode = ST_GE, .Value = 0.0}}, "Nobody counts less than nothing.");
	Strata::FRecordRule CompanyRule = Rule("stock_count_line_comp_rule", LOCTEXT("RuleCountLineCompany", "Count lines of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	STRATA_METHOD("_compute_expected", ComputeExpected)
	void ComputeExpected_Implementation();
	STRATA_METHOD("_compute_find_text", ComputeFindText)
	void ComputeFindText_Implementation();
	STRATA_METHOD("_search_find_text", SearchFindText)
	Strata::FValue SearchFindText_Implementation(int64_t Comparison, Strata::FValue Wanted);

	STRATA_METHOD("create", FindOnCreate)
	Strata::FRecordset FindOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", CountOnWrite)
	bool CountOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", GuardOnUnlink)
	bool GuardOnUnlink_Implementation(Strata::FSuper Super);

	// The buttons of the counting cards: one more, none here, and as many as stock says (never in a blind count).
	STRATA_METHOD("action_one_more", OneMore)
	void OneMore_Implementation();
	STRATA_METHOD("action_none_here", NoneHere)
	void NoneHere_Implementation();
	STRATA_METHOD("action_as_expected", AsExpected)
	void AsExpected_Implementation();
	// An administrator has the lines counted again; the rest of their count keeps its numbers.
	STRATA_METHOD("action_count_again", CountAgain)
	void CountAgain_Implementation();
};

#undef LOCTEXT_NAMESPACE
