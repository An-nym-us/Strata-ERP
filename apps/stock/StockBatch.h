// Batch picking: one pick round for one person over whole transfers of one operation type. What a round is and does is in
// StockBatch.cpp, which transfers go together in StockBatchMake.cpp, what is picked in StockBatchPick.cpp.
#pragma once

#include "StockMoves.h"

#include <initializer_list>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	// Those of the transfers such a condition finds that new moves may join: once a transfer's pick round has started, what is
	// on the picker's list stays whole, and a wave holds what somebody chose for it, as in Odoo.
	Strata::FDomain MayTakeMoves(const Strata::FEnv& Env, const Strata::FDomain& Wanted);
	// The same of one transfer, which is kept.
	bool TakesNewMoves(const Strata::FRecordset& Transfer);
	// Whether the transfer is on a pick round under way. The answer stands once the transfer is kept: a round starts and
	// ends only with all its transfers kept.
	bool IsBeingPicked(const Strata::FRecordset& Transfer);
} // namespace Stock

namespace StockEngine
{
	// What changed in a step that batches are to follow.
	struct FBatchNotes
	{
		std::set<st_id> Transfers{}; // changed, or their lines
		std::set<st_id> Ready{};     // became ready just now: these may be batched by themselves
		std::set<st_id> Batches{};   // given or losing transfers
		std::set<st_id> Picked{};    // the picker's lines somebody said the picked quantity of
		[[nodiscard]] bool IsEmpty() const noexcept
		{
			return Transfers.empty() && Ready.empty() && Batches.empty() && Picked.empty();
		}
		void Swap(FBatchNotes& Other) noexcept
		{
			Transfers.swap(Other.Transfers);
			Ready.swap(Other.Ready);
			Batches.swap(Other.Batches);
			Picked.swap(Other.Picked);
		}
	};
	// Every step that changes transfers or their lines runs in one of these (InBatchedStep): the batches follow once, at the
	// end of the outermost, inside its transaction. So batch names and rows are kept after everything else the engine keeps
	// (the order at the top of StockEngine.cpp), and two steps never wait for each other in a circle over them.
	class FBatchedStep
	{
	public:
		FBatchedStep(const Strata::FEnv& Env, bool bValidating);
		~FBatchedStep();
		FBatchedStep(const FBatchedStep&) = delete;
		FBatchedStep& operator=(const FBatchedStep&) = delete;
		FBatchedStep(FBatchedStep&&) = delete;
		FBatchedStep& operator=(FBatchedStep&&) = delete;
		[[nodiscard]] bool IsOutermost() const noexcept;
		// The batches follow what was noted since the step began.
		void Follow();
		// Whether moves are being done in this environment: the rest split off a move is made in the same transfer.
		static bool IsValidating(const Strata::FEnv& Env) noexcept;
		// The outermost step under way in this thread in this environment, a sudo twin's being the plain one's; none, when none is.
		static FBatchedStep* Outermost(const Strata::FEnv& Env) noexcept;
		// Adds to what follows at its end; asked of the outermost.
		void Note(const FBatchNotes& More);

	private:
		Strata::FEnv Where;
		bool bValidates;
		FBatchedStep* const Before; // the step this thread was in already, in whichever environment
		FBatchedStep* Outer;        // this one, when it is the outermost
		int Validations = 0;        // of the outermost: how many steps within it validate, itself included
		FBatchNotes Notes{};        // of the outermost; those of a step refused go with it
	};
	// Runs the step. The outermost is one transaction with what follows from it; what the step changed is settled, and so
	// noted, when the inner one ends.
	// speed: two savepoints for each outermost step, a line written by hand included
	template <class BodyType>
	void InBatchedStep(const Strata::FEnv& Env, const BodyType& Body, bool bValidating = false)
	{
		FBatchedStep Step(Env, bValidating);
		if (!Step.IsOutermost())
		{
			Body();
			return;
		}
		Env.Atomic([&]
		{
			Env.Atomic(Body);
			Step.Follow();
		});
	}
	// Adds to what the step under way follows; with none under way the batches follow at once.
	void NoteForBatches(const Strata::FEnv& Env, const FBatchNotes& More);
	std::set<st_id> IdSet(const Strata::FRecordset& Records);

	// While it lives, batches, their lines and what transfers know of them are written as given: by the engine, which has
	// kept them and asked everything already. Only C++ sets it; no request can.
	class FWritingBatches
	{
	public:
		FWritingBatches() noexcept;
		~FWritingBatches();
		FWritingBatches(const FWritingBatches&) = delete;
		FWritingBatches& operator=(const FWritingBatches&) = delete;
		FWritingBatches(FWritingBatches&&) = delete;
		FWritingBatches& operator=(FWritingBatches&&) = delete;
		static bool IsOn() noexcept;
	};
	// Writes as the system what the engine keeps of batches (FWritingBatches).
	void WriteForBatches(const Strata::FRecordset& Records, const Strata::FVals& Vals);
	// The same for one record, of the values only those it does not have yet: screens hear of changes, not of repeats.
	void WriteWhatDiffers(const Strata::FRecordset& Record, std::initializer_list<std::pair<std::string_view, Strata::FValue>> Values);

	// The records a link leads to, read from the database now rather than from what this request read before.
	Strata::FRecordset LinkedNow(const Strata::FRecordset& Records, std::string_view Link, std::string_view Model);
	// The transfers of the batches, read from the database now, whoever may see them; as the system.
	Strata::FRecordset TransfersOf(const Strata::FRecordset& Batches);
	// Keeps the batches' transfers, with their moves and what a validation of them reads, then refuses when a batch was given
	// others meanwhile. Gives the transfers, as the system.
	Strata::FRecordset KeepTransfersOf(const Strata::FRecordset& Batches);
	// Then keeps the batches themselves, and refuses likewise.
	void KeepBatches(const Strata::FRecordset& Batches, const Strata::FRecordset& Transfers);
	// Takes the kept transfers out of their batches, which follow at the end of the step.
	void TakeOutOfBatches(const Strata::FRecordset& Transfers);
	// Ends the round: validates its transfers and tells what was done, or gives the window that asks what has to be decided
	// first. `Answered`: what the question was about when somebody answered it (StockBackorder.h); empty when nobody was asked.
	Strata::FVals FinishRound(const Strata::FRecordset& Batch, const std::string& Answered = {});
	// Ends every round that is not over as "Call off" does, whoever's it is, once batch picking is switched off: nobody could
	// finish it, and its transfers would take no new products. What was picked stays picked.
	void CallOffOpenBatches(const Strata::FEnv& Where);
	// Makes the stops of the rounds under way anew once packages are switched on or off: goods in a package are a stop of
	// their own only while the picker is shown the package (StockLoose.h).
	void FollowOpenBatches(const Strata::FEnv& Where);
	// Gives each transfer of the kept batch without a slot the lowest one free.
	void GiveSlots(const Strata::FRecordset& Batch);

	// What came of putting transfers in batches.
	struct FBatching
	{
		std::set<st_id> Batches{};     // made, or added to
		std::vector<st_id> TooLarge{}; // the transfers beyond the limits even alone
		FBatching() = default;
		FBatching(const FBatching&) = default;
		FBatching& operator=(const FBatching&) = default;
		FBatching(FBatching&&) noexcept(false) = default; // a std::set takes memory for the one it leaves behind, on Windows
		FBatching& operator=(FBatching&&) noexcept(false) = default;
		~FBatching() = default;
	};
	// Puts the transfers, kept and in no batch, in batches of their operation type, by its limits and grouping: a fitting
	// batch that has not started, else a new one (StockBatchMake.cpp). Keeps the names of the operation types in name
	// order, then by id the batches that have not started together with those of `Follow`, which are to follow next.
	FBatching PutInBatches(const Strata::FRecordset& Transfers, const Strata::FRecordset& Follow);
	// The transfer that goes on a wave for these lines of one: itself when they are all it can move, else a new one with these
	// alone (StockWave.cpp). Its moves are kept already.
	Strata::FRecordset GoingFor(const Strata::FRecordset& Transfer, const Strata::FRecordset& Lines);
	// Whether the operation type says how transfers are put together: with no limit and no grouping, all would go in one.
	bool SaysHowToBatch(const Strata::FRecordset& OperationType);

	// The picker's lines of the kept batch follow its transfers' lines. `Picked`: those somebody just said the quantity of
	// (StockBatchPick.cpp).
	void FollowPickLines(const Strata::FRecordset& Batch, const std::set<st_id>& Picked);
} // namespace StockEngine

// class StockPickingBatch(models.Model):
//     _name = 'stock.picking.batch'
//
// A pick round: whole transfers of one operation type and company that one person picks in one walk, each into its own slot
// of the cart. Its state is worked out from its transfers' states, and is nobody's to write.
struct FStockPickingBatch : Strata::TModel<FStockPickingBatch>
{
	STRATA_MODEL_CLASS(FStockPickingBatch)
	static constexpr auto _name = "stock.picking.batch";
	static constexpr auto _description = "Batch Transfer";
	static constexpr auto _inherit = "mail.thread, mail.activity.mixin";
	static constexpr auto _order = "scheduled_date, id desc";

	Strata::FChar Name = Char("name").String("Batch Transfer").Default("/").Required().Index().Copy(false).Readonly();
	Strata::FMany2one UserId = Many2one("user_id", "res.users").String("Responsible").Index().Help("Who walks the round. Whoever starts one of nobody takes it.");
	Strata::FMany2one PickingTypeId = Many2one("picking_type_id", "stock.picking.type").String("Operation Type").Required().Index().OnDelete(Strata::Restrict);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().Index().Readonly();
	Strata::FSelection State = Selection("state", {{"draft", "Draft"}, {"in_progress", "In progress"}, {"done", "Done"}, {"cancel", "Cancelled"}}).String("State").Default("draft").Required().Index().Readonly().Copy(false);
	Strata::FDatetime ScheduledDate = Datetime("scheduled_date").String("Scheduled Date").Index().Copy(false).Help("When the first of its open transfers is planned. Another day given here is every one's.");
	Strata::FDatetime DateStarted = Datetime("date_started").String("Started on").Readonly().Copy(false);
	Strata::FDatetime DateDone = Datetime("date_done").String("Done on").Readonly().Copy(false);
	Strata::FBoolean IsWave = Boolean("is_wave").String("Is a Wave").Default(false).Readonly().Copy(false).Help("Made of chosen lines, also of parts of transfers, and no batch of whole ones.");
	Strata::FBoolean CalledOff = Boolean("called_off").String("Called Off").Default(false).Readonly().Copy(false);
	Strata::FText Note = Text("note").String("Note for the Picker");
	Strata::FOne2many PickingIds = One2many("picking_ids", "stock.picking", "batch_id").String("Transfers").Copy(false);
	Strata::FOne2many LineIds = One2many("line_ids", "stock.picking.batch.line", "batch_id").String("Lines to Pick").Readonly().Copy(false);
	Strata::FInteger PickingCount = Integer("picking_count").String("Number of Transfers").Readonly().Copy(false);
	Strata::FInteger LineCount = Integer("line_count").String("Lines").Readonly().Copy(false);
	Strata::FInteger PickedCount = Integer("picked_count").String("Lines Picked").Readonly().Copy(false);
	Strata::FBoolean HasExpiredLots = Boolean("has_expired_lots").String("Expired Goods").Groups("stock.group_production_lot").Compute("_compute_has_expired_lots").Depends({"state", "picking_ids.state", "picking_ids.move_ids.move_line_ids.quantity", "picking_ids.move_ids.move_line_ids.picked", "picking_ids.has_expired_lots"}).Help("Goods past their expiration date would go if the round were finished now.");

	// speed: the batches a transfer could join
	Strata::FConstraint NotStarted = Index("draft_type", {"picking_type_id"}, Strata::FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}});

	Strata::FRecordRule BatchCompanyRule = Rule("stock_picking_batch_comp_rule", LOCTEXT("RuleBatchCompany", "Batches of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	// A batch is numbered, and of its operation type's company (StockBatch.cpp).
	STRATA_METHOD("create", NumberOnCreate)
	Strata::FRecordset NumberOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// Only a batch not started, or cancelled, is deleted; its transfers stay.
	STRATA_METHOD("unlink", LetGoOnUnlink)
	bool LetGoOnUnlink_Implementation(Strata::FSuper Super);

	STRATA_METHOD("_compute_has_expired_lots", ComputeHasExpiredLots)
	void ComputeHasExpiredLots_Implementation();

	// The buttons. Starting confirms the transfers that are drafts; from then on they take no new moves.
	STRATA_METHOD("action_start", ActionStart)
	std::string ActionStart_Implementation();
	STRATA_METHOD("action_assign", ActionAssign)
	bool ActionAssign_Implementation();
	// Validates the transfers and tells what was done, or gives the one window that asks what to do with what was not picked and
	// with goods past their expiration date, over all of them (StockBackorder.h).
	STRATA_METHOD("action_done", ActionFinish)
	Strata::FVals ActionFinish_Implementation();
	// Ends the round without validating: its open transfers go back to being on their own.
	STRATA_METHOD("action_call_off", ActionCallOff)
	bool ActionCallOff_Implementation();
	// Makes one of several batches not started, or of several under way: the first keeps its number and takes all transfers.
	STRATA_METHOD("action_merge", ActionMerge)
	std::string ActionMerge_Implementation();
};

// class StockPickingBatchLine(models.Model):
//     _name = 'stock.picking.batch.line'
//
// One stop of a pick round: what to take of one product, lot and package at one place, for all the transfers together. It
// mirrors the transfers' own lines and is made and changed by the engine alone, but for the quantity picked: writing it
// picks on the transfers' lines (StockBatchPick.cpp).
struct FStockPickingBatchLine : Strata::TModel<FStockPickingBatchLine>
{
	STRATA_MODEL_CLASS(FStockPickingBatchLine)
	static constexpr auto _name = "stock.picking.batch.line";
	static constexpr auto _description = "Batch Line to Pick";
	static constexpr auto _order = "walk_sequence, walk_name, id";
	static constexpr auto _rec_name = "product_id";

	Strata::FMany2one BatchId = Many2one("batch_id", "stock.picking.batch").String("Batch Transfer").Required().Index().Readonly().OnDelete(Strata::Cascade);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().Index().Readonly();
	Strata::FInteger WalkSequence = Integer("walk_sequence").String("Walking Order").Readonly();
	Strata::FChar WalkName = Char("walk_name").String("Place").Readonly();
	Strata::FMany2one LocationId = Many2one("location_id", "stock.location").String("From").Required().Readonly().OnDelete(Strata::Cascade);
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Required().Readonly().OnDelete(Strata::Cascade);
	Strata::FMany2one LotId = Many2one("lot_id", "stock.lot").String("Lot/Serial Number").Groups("stock.group_production_lot").Readonly().OnDelete(Strata::Cascade);
	Strata::FMany2one PackageId = Many2one("package_id", "stock.package").String("Package").Groups("stock.group_tracking_lot").Readonly().OnDelete(Strata::Cascade);
	Strata::FSelection PastDate = Selection("past_date", {{"removal", "To Remove"}, {"expired", "Expired"}}).String("Past Its Date").Groups("stock.group_production_lot").Compute("_compute_past_date").Depends({"pick_state", "lot_id", "lot_id.removal_date", "lot_id.expiration_date"}).Help("The lot asked for here is past its removal date, or past its expiration date: take another on its transfer.");
	Strata::FMany2one UomId = Many2one("uom_id", "uom.uom").String("Unit").Related("product_id.uom_id");
	Strata::FFloat Quantity = Float("quantity").String("To Pick").Digits(Stock::QuantityDigits).Readonly();
	Strata::FFloat QuantityPicked = Float("quantity_picked").String("Picked").Digits(Stock::QuantityDigits).Help("What was taken in all. When it is less than asked for, the last slots go short; open the slots to share it out otherwise.");
	Strata::FChar Slots = Char("slots").String("Slots").Readonly().Help("How many go into which slot of the cart.");
	Strata::FOne2many SlotIds = One2many("slot_ids", "stock.picking.batch.line.slot", "line_id").String("By Slot").Readonly();
	Strata::FBoolean Changed = Boolean("changed").String("Changed Meanwhile").Readonly().Help("The quantity asked for changed after the round started: say how many you took.");
	Strata::FSelection PickState = Selection("pick_state", {{"to_pick", "To pick"}, {"short", "Partly picked"}, {"picked", "Picked"}}).String("Status").Readonly();
	Strata::FMany2one PickedBy = Many2one("picked_by", "res.users").String("Picked by").Index().Readonly();
	Strata::FDatetime PickedOn = Datetime("picked_on").String("Picked on").Readonly();

	Strata::FRecordRule BatchLineCompanyRule = Rule("stock_picking_batch_line_comp_rule", LOCTEXT("RuleBatchLineCompany", "Batch lines of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	STRATA_METHOD("write", PickOnWrite)
	bool PickOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("_compute_past_date", ComputePastDate)
	void ComputePastDate_Implementation();
	// The buttons of a stop: all of it was taken, or nothing yet.
	STRATA_METHOD("action_pick_all", ActionPickAll)
	bool ActionPickAll_Implementation();
	STRATA_METHOD("action_pick_none", ActionPickNone)
	bool ActionPickNone_Implementation();
	// Opens the transfers' lines at this stop, to say that the goods are taken from another shelf.
	STRATA_METHOD("action_stop_lines", ActionStopLines)
	Strata::FVals ActionStopLines_Implementation();
};

// class StockPickingBatchLineSlot(models.Model):
//     _name = 'stock.picking.batch.line.slot'
//
// The part of a stop that goes into one slot, for one transfer. Writing the quantity picked picks for that transfer alone:
// this is how the picker says who goes short.
struct FStockPickingBatchLineSlot : Strata::TModel<FStockPickingBatchLineSlot>
{
	STRATA_MODEL_CLASS(FStockPickingBatchLineSlot)
	static constexpr auto _name = "stock.picking.batch.line.slot";
	static constexpr auto _description = "Slot of a Batch Line";
	static constexpr auto _order = "slot, id";
	static constexpr auto _rec_name = "slot";

	Strata::FMany2one LineId = Many2one("line_id", "stock.picking.batch.line").String("Batch Line").Required().Index().Readonly().OnDelete(Strata::Cascade);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().Index().Readonly();
	Strata::FMany2one PickingId = Many2one("picking_id", "stock.picking").String("Transfer").Required().Index().Readonly().OnDelete(Strata::Cascade);
	Strata::FInteger Slot = Integer("slot").String("Slot").Readonly();
	Strata::FFloat Quantity = Float("quantity").String("To Pick").Digits(Stock::QuantityDigits).Readonly();
	Strata::FFloat QuantityPicked = Float("quantity_picked").String("Picked").Digits(Stock::QuantityDigits);

	Strata::FRecordRule BatchSlotCompanyRule = Rule("stock_picking_batch_line_slot_comp_rule", LOCTEXT("RuleBatchSlotCompany", "Slots of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	STRATA_METHOD("write", PickOnWrite)
	bool PickOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class StockPicking(models.Model):
//     _inherit = 'stock.picking'
//
// The batch a transfer is picked in, and its slot of the cart.
struct FStockPickingInBatch : Strata::TExtend<FStockPickingInBatch, FStockPicking>
{
	STRATA_MODEL_CLASS(FStockPickingInBatch)
	Strata::FMany2one BatchId = Many2one("batch_id", "stock.picking.batch").String("Batch Transfer").Groups("stock.group_stock_picking_batch").Index().Copy(false).Help("The pick round this transfer is part of. It joins and leaves a round only before the round starts.");
	Strata::FInteger BatchSlot = Integer("batch_slot").String("Slot").Groups("stock.group_stock_picking_batch").Copy(false).Help("Its place on the cart. Given a slot another transfer has, the two change places.");
	Strata::FBoolean BeingPicked = Boolean("being_picked").String("Being Picked").Default(false).Readonly().Copy(false).Help("Its pick round has started: it takes no new moves until the round is over.");

	STRATA_METHOD("create", JoinOnCreate)
	Strata::FRecordset JoinOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", JoinOnWrite)
	bool JoinOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", LeaveOnUnlink)
	bool LeaveOnUnlink_Implementation(Strata::FSuper Super);
	STRATA_METHOD("button_validate", ValidateInStep)
	bool ValidateInStep_Implementation(Strata::FSuper Super);
	// The chosen transfers of a list become one new batch.
	STRATA_METHOD("action_put_in_batch", ActionPutInBatch)
	std::string ActionPutInBatch_Implementation();

	STRATA_AFTER_CHANGE("_batch_after_state", AfterState, "state")
	void AfterState_Implementation();
	STRATA_AFTER_CHANGE("_batch_after_plan", AfterPlan, "scheduled_date")
	void AfterPlan_Implementation();
};

// class StockMove(models.Model):
//     _inherit = 'stock.move'
//
// The steps of moves, each with the batches following once at its end; and no new move for a transfer being picked.
struct FStockMoveInBatch : Strata::TExtend<FStockMoveInBatch, FStockMove>
{
	STRATA_MODEL_CLASS(FStockMoveInBatch)
	STRATA_METHOD("create", CreateInStep)
	Strata::FRecordset CreateInStep_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", WriteInStep)
	bool WriteInStep_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", UnlinkInStep)
	bool UnlinkInStep_Implementation(Strata::FSuper Super);
	STRATA_METHOD("_action_confirm", ConfirmInStep)
	void ConfirmInStep_Implementation(Strata::FSuper Super);
	STRATA_METHOD("_action_assign", AssignInStep)
	void AssignInStep_Implementation(Strata::FSuper Super);
	STRATA_METHOD("_action_done", FinishInStep)
	void FinishInStep_Implementation(Strata::FSuper Super, bool bCancelRest);
	STRATA_METHOD("_action_cancel", CancelInStep)
	void CancelInStep_Implementation(Strata::FSuper Super);
	STRATA_METHOD("_do_unreserve", UnreserveInStep)
	void UnreserveInStep_Implementation(Strata::FSuper Super);
};

// class StockMoveLine(models.Model):
//     _inherit = 'stock.move.line'
//
// The lines whose changes the picker's list follows.
struct FStockMoveLineInBatch : Strata::TExtend<FStockMoveLineInBatch, FStockMoveLine>
{
	STRATA_MODEL_CLASS(FStockMoveLineInBatch)
	STRATA_METHOD("create", CreateInStep)
	Strata::FRecordset CreateInStep_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", WriteInStep)
	bool WriteInStep_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", UnlinkInStep)
	bool UnlinkInStep_Implementation(Strata::FSuper Super);

	STRATA_AFTER_CHANGE("_batch_after_line", AfterLine, "quantity_product_uom", "picked", "location_id", "product_id", "lot_id", "package_id", "picking_id")
	void AfterLine_Implementation();
};

// class StockPickingType(models.Model):
//     _inherit = 'stock.picking.type'
//
// Whether an operation type's transfers are batched by themselves, and the button that batches them by hand.
struct FStockPickingTypeOfBatches : Strata::TExtend<FStockPickingTypeOfBatches, FStockPickingType>
{
	STRATA_MODEL_CLASS(FStockPickingTypeOfBatches)
	Strata::FBoolean AutoBatch = Boolean("auto_batch").String("Automatic Batches").Groups("stock.group_stock_picking_batch").Default(false).Help("A transfer that becomes ready joins a fitting batch that has not started, or starts a new one.");

	// With one of these it makes waves (StockWave.h) of the lines that share all it groups by, and no batches of whole transfers.
	Strata::FBoolean WaveGroupByProduct = Boolean("wave_group_by_product").String("Waves by Product").Groups("stock.group_stock_picking_batch").Default(false).Help("The goods of one product are picked together, whichever transfers they are of.");
	Strata::FBoolean WaveGroupByCategory = Boolean("wave_group_by_category").String("Waves by Product Category").Groups("stock.group_stock_picking_batch").Default(false);
	Strata::FMany2many WaveCategoryIds = Many2many("wave_category_ids", "product.category").String("Categories Picked in Waves").Groups("stock.group_stock_picking_batch").Help("Goods of other categories stay out of waves.");
	Strata::FBoolean WaveGroupByLocation = Boolean("wave_group_by_location").String("Waves by Location").Groups("stock.group_stock_picking_batch").Default(false);
	Strata::FMany2many WaveLocationIds = Many2many("wave_location_ids", "stock.location").String("Locations Picked in Waves").Groups("stock.group_stock_picking_batch").Domain("[('usage', '=', 'internal')]").Help("Goods are picked together with those at or under the same of these places, the nearest one. What lies elsewhere stays out of waves.");
	Strata::FBoolean WaveGroupByDate = Boolean("wave_group_by_date").String("Waves by Date").Groups("stock.group_stock_picking_batch").Default(false);
	Strata::FSelection WaveDateGranularity = Selection("wave_date_granularity", {{"day", "Day"}, {"week", "Week"}}).String("Together When Planned for the Same").Groups("stock.group_stock_picking_batch").Default("day").Required();

	// What the overview's card asks before it offers to batch: without a limit or a grouping the button only refuses.
	Strata::FBoolean SaysHowToBatch = Boolean("says_how_to_batch").String("Says How to Batch").Compute("_compute_says_how_to_batch").Depends({"batch_max_lines", "batch_max_pickings", "batch_max_weight", "batch_group_by_partner", "batch_group_by_destination", "batch_group_by_src_loc", "batch_group_by_dest_loc", "wave_group_by_product", "wave_group_by_category", "wave_group_by_location", "wave_group_by_date"}).Groups("stock.group_stock_picking_batch");

	Strata::FConstraint BatchLimitsNotNegative = Check("batch_limits_not_negative", Strata::FDomain{{.Field = "batch_max_lines", .OperatorCode = ST_GE, .Value = 0}, {.Field = "batch_max_pickings", .OperatorCode = ST_GE, .Value = 0}, {.Field = "batch_max_weight", .OperatorCode = ST_GE, .Value = 0.0}}, "A batch cannot be limited to less than nothing.");

	STRATA_CONSTRAINS("_check_auto_batch", CheckAutoBatch, "auto_batch", "batch_max_lines", "batch_max_pickings", "batch_max_weight", "batch_group_by_partner", "batch_group_by_destination", "batch_group_by_src_loc", "batch_group_by_dest_loc", "wave_group_by_product", "wave_group_by_category", "wave_group_by_location", "wave_group_by_date", "wave_category_ids", "wave_location_ids")
	void CheckAutoBatch_Implementation();
	STRATA_METHOD("_compute_says_how_to_batch", ComputeSaysHowToBatch)
	void ComputeSaysHowToBatch_Implementation();
	STRATA_METHOD("action_make_batches", ActionMakeBatches)
	std::string ActionMakeBatches_Implementation();
};

#undef LOCTEXT_NAMESPACE
