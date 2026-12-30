// A pick round's life: transfers join and leave it, it starts, is finished or called off, and its state follows its
// transfers'. Which transfers go together is in StockBatchMake.cpp, what is picked in StockBatchPick.cpp.
//
// The order of locks goes on from the one at the top of StockEngine.cpp: after everything a step keeps there come the
// names of the operation types batched, in name order, then the batches, by id, always last. A step that begins at a batch
// reads which transfers it has, keeps those, and reads again which it has.
#include "StockBatch.h"
#include "StockApproval.h"
#include "StockBackorder.h"
#include "StockEngineParts.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "base/models/ir_sequence.h"
#include "stock/StockMoves.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

// ---- steps, and what follows at their end ----

namespace
{
	constinit thread_local FBatchedStep* GInnermost = nullptr; // of the steps under way in this thread: each lies within the one before it
	constinit thread_local int GWritingBatches = 0;

	// Those of the ready transfers that are still ready, in no batch, and of an operation type that batches by itself.
	FRecordset ToBatchByThemselves(const FEnv& System, const std::set<st_id>& Ready)
	{
		const FRecordset Transfers = System["stock.picking"];
		// The switch of the whole feature: with it off nothing is batched, whatever an operation type says.
		if (Ready.empty() || !System.Setting("group_stock_picking_batch").AsBool())
		{
			return Transfers.Browse(std::vector<st_id>{});
		}
		return Base::Search(Transfers, FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(std::vector<st_id>(Ready.begin(), Ready.end()))}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "assigned"}, {.Field = "batch_id", .OperatorCode = ST_EQ, .Value = FValue()}, {.Field = "picking_type_id.auto_batch", .OperatorCode = ST_EQ, .Value = true}});
	}

	// How many of a batch's transfers are open, done and cancelled, and when the first open one is planned.
	struct FRoundCount
	{
		int64_t Open = 0, Done = 0, Cancelled = 0;
		FValue First{};
	};
	FRoundCount CountRound(const FRecordset& Batch)
	{
		FRoundCount Count;
		for (const std::vector<FValue>& Row : Batch.Env()["stock.picking"].ReadGroup({{.Field = "batch_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Batch.Id())}}, {"state"}, {"__count"}))
		{
			const std::string State(Row.at(0).AsStr());
			const int64_t Some = Row.at(1).AsInt();
			if (State == "done")
			{
				Count.Done += Some;
			}
			else if (State == "cancel")
			{
				Count.Cancelled += Some;
			}
			else
			{
				Count.Open += Some;
			}
		}
		const FRecordset First = Base::Search(Batch.Env()["stock.picking"], FDomain{{.Field = "batch_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Batch.Id())}, {.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}}.OrderBy("scheduled_date, id").Limit(1));
		Count.First = First.IsEmpty() ? FValue() : First.Get("scheduled_date");
		return Count;
	}
	// The one place that says what a batch's state is.
	std::string StateOfRound(const FRecordset& Batch, const FRoundCount& Count)
	{
		const bool bStarted = !Batch.Get("date_started").IsNull();
		const bool bCalledOff = Batch.Get("called_off").AsBool();
		if (Count.Open > 0)
		{
			return bStarted ? "in_progress" : "draft";
		}
		if (Count.Done > 0)
		{
			return "done";
		}
		// Of no transfers yet, a new batch waits for its first; one whose transfers all went away is over.
		return bCalledOff || bStarted || Count.Cancelled > 0 ? "cancel" : "draft";
	}

	// The batch, kept, says how its transfers stand; those of a round that is over are free of it.
	void FollowOneBatch(const FRecordset& Batch, const std::set<st_id>& Picked)
	{
		if (IsFinished(Batch))
		{
			return; // what was done stays as it was done
		}
		const FRoundCount Count = CountRound(Batch);
		const std::string State = StateOfRound(Batch, Count);
		// Over, it keeps the date its last transfer was planned for.
		const FValue First = Count.First.IsNull() ? Batch.Get("scheduled_date") : Count.First;
		const FValue DoneOn = State == "done" ? FValue(Now()) : FValue();
		WriteWhatDiffers(Batch, {{"state", FValue(std::string_view(State))}, {"picking_count", FValue(Count.Open + Count.Done + Count.Cancelled)}, {"scheduled_date", First}, {"date_done", DoneOn}});
		if (!Batch.Get("date_started").IsNull())
		{
			FollowPickLines(Batch, Picked);
		}
	}

	void FollowNotes(const FEnv& Env, const FBatchNotes& Notes)
	{
		// access: what the engine keeps of batches follows changes to transfers and lines, each asked of the user where it was made
		const FEnv System = Env.Sudo();
		const auto Those = [&](std::string_view Model, const std::set<st_id>& Ids)
		{ return System[Model].Browse(std::vector<st_id>(Ids.begin(), Ids.end())); };
		FRecordset Batches = Those("stock.picking.batch", Notes.Batches) | LinkedNow(Those("stock.picking", Notes.Transfers), "batch_id", "stock.picking.batch");
		const FRecordset Ready = ToBatchByThemselves(System, Notes.Ready);
		if (!Ready.IsEmpty())
		{
			Batches = Batches | Those("stock.picking.batch", PutInBatches(Ready, Batches).Batches);
		}
		Batches.LockForChange();
		for (const FRecordset&& Batch : Batches.Exists())
		{
			FollowOneBatch(Batch, Notes.Picked);
		}
	}
} // namespace

namespace StockEngine
{
	FBatchedStep* FBatchedStep::Outermost(const FEnv& Env) noexcept
	{
		for (const FBatchedStep* Step = GInnermost; Step != nullptr; Step = Step->Before)
		{
			if (Step->Where.Raw()->main == Env.Raw()->main)
			{
				return Step->Outer;
			}
		}
		return nullptr;
	}
	FBatchedStep::FBatchedStep(const FEnv& Env, bool bValidating)
		: Where(Env), bValidates(bValidating), Before(GInnermost), Outer(Outermost(Env))
	{
		if (Outer == nullptr)
		{
			Outer = this;
		}
		Outer->Validations += bValidates ? 1 : 0;
		GInnermost = this;
	}
	FBatchedStep::~FBatchedStep()
	{
		GInnermost = Before;
		Outer->Validations -= bValidates ? 1 : 0;
	}
	bool FBatchedStep::IsOutermost() const noexcept
	{
		return Outer == this;
	}
	bool FBatchedStep::IsValidating(const FEnv& Env) noexcept
	{
		const FBatchedStep* const Found = Outermost(Env);
		return (Found != nullptr) && Found->Validations > 0;
	}
	void FBatchedStep::Follow()
	{
		FBatchNotes Now; // taken out first: what follows notes more
		Now.Swap(Notes);
		if (!Now.IsEmpty())
		{
			FollowNotes(Where, Now);
		}
	}
	void FBatchedStep::Note(const FBatchNotes& More)
	{
		Notes.Transfers.insert(More.Transfers.begin(), More.Transfers.end());
		Notes.Ready.insert(More.Ready.begin(), More.Ready.end());
		Notes.Batches.insert(More.Batches.begin(), More.Batches.end());
		Notes.Picked.insert(More.Picked.begin(), More.Picked.end());
	}
	void NoteForBatches(const FEnv& Env, const FBatchNotes& More)
	{
		if (More.IsEmpty())
		{
			return;
		}
		if (FBatchedStep* const Step = FBatchedStep::Outermost(Env))
		{
			Step->Note(More);
			return;
		}
		FollowNotes(Env, More);
	}
	std::set<st_id> IdSet(const FRecordset& Records)
	{
		const std::vector<st_id> Ids = Records.Ids();
		std::set<st_id> Found(Ids.begin(), Ids.end());
		return Found;
	}

	FWritingBatches::FWritingBatches() noexcept
	{
		++GWritingBatches;
	}
	FWritingBatches::~FWritingBatches()
	{
		--GWritingBatches;
	}
	bool FWritingBatches::IsOn() noexcept
	{
		return GWritingBatches > 0;
	}
	void WriteForBatches(const FRecordset& Records, const FVals& Vals)
	{
		const FWritingBatches Writing;
		// access: every caller has asked the user's right to the batch or its transfers, or follows a change that was asked
		Base::Write(Records.Sudo(), Vals);
	}

	namespace
	{
		bool IsSame(const FValue& One, const FValue& Other)
		{
			if (One.IsNull() || Other.IsNull())
			{
				return One.IsNull() && Other.IsNull();
			}
			if (One.IsText())
			{
				return One.AsStr() == Other.AsStr();
			}
			return One.Raw.type == ST_FLOAT || Other.Raw.type == ST_FLOAT ? IsAboutZero(One.AsFloat() - Other.AsFloat()) : One.AsInt() == Other.AsInt();
		}
	} // namespace
	void WriteWhatDiffers(const FRecordset& Record, std::initializer_list<std::pair<std::string_view, FValue>> Values)
	{
		FVals Different = Record.Env().Vals({});
		bool bAny = false;
		for (const auto& Wanted : Values)
		{
			if (!IsSame(Record.Get(Wanted.first), Wanted.second)) // untested (always so): the same written again only costs a write
			{
				Different.Set(Wanted.first, Wanted.second);
				bAny = true;
			}
		}
		if (bAny)
		{
			WriteForBatches(Record, Different);
		}
	}

	FRecordset LinkedNow(const FRecordset& Records, std::string_view Link, std::string_view Model)
	{
		std::vector<st_id> Ids;
		const std::string Field(Link);
		for (const std::vector<FValue>& Row : Records.Env()[Records.Model()].ReadGroup({{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Records)}, {.Field = Field, .OperatorCode = ST_NE, .Value = FValue()}}, {Link}, {"__count"}))
		{
			Ids.push_back(Row.at(0).AsInt());
		}
		return Records.Env()[Model].Browse(Ids);
	}
	FRecordset TransfersOf(const FRecordset& Batches)
	{
		return Base::Search(Batches.Env().Sudo()["stock.picking"], FDomain{{.Field = "batch_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Batches)}});
	}
	namespace
	{
		void RequireSameTransfers(const FRecordset& Batches, const FRecordset& Transfers)
		{
			if (IdSet(TransfersOf(Batches)) != IdSet(Transfers))
			{
				throw FError(LOCTEXT("BatchChanged", "Transfers joined or left this batch at this very moment. Look at it again, then repeat this."));
			}
		}
	} // namespace
	FRecordset KeepTransfersOf(const FRecordset& Batches)
	{
		const FRecordset Transfers = TransfersOf(Batches);
		const FRecordset Reach = ValidationReach(Transfers.Mapped("move_ids"));
		(Transfers | Reach.Mapped("picking_id")).LockForChange();
		Reach.LockForChange();
		RequireSameTransfers(Batches, Transfers);
		return Transfers;
	}
	void KeepBatches(const FRecordset& Batches, const FRecordset& Transfers)
	{
		Batches.Sudo().LockForChange();
		RequireSameTransfers(Batches, Transfers); // one may have joined until the batch itself was kept
	}
	void TakeOutOfBatches(const FRecordset& Transfers)
	{
		NoteForBatches(Transfers.Env(), {.Batches = IdSet(Transfers.Sudo().Mapped("batch_id"))});
		WriteForBatches(Transfers, Transfers.Env().Vals({{"batch_id", FValue()}, {"batch_slot", FValue()}, {"being_picked", false}}));
	}
	void GiveSlots(const FRecordset& Batch)
	{
		std::set<int64_t> Taken;
		std::vector<FRecordset> Without;
		for (const FRecordset&& Transfer : TransfersOf(Batch))
		{
			const FValue Slot = Transfer.Get("batch_slot");
			if (Slot.IsNull() || Slot.AsInt() < 1)
			{
				Without.push_back(Transfer);
				continue;
			}
			Taken.insert(Slot.AsInt());
		}
		int64_t Free = 1;
		for (const FRecordset& Transfer : Without)
		{
			while (Taken.contains(Free))
			{
				++Free;
			}
			WriteForBatches(Transfer, Transfer.Env().Vals({{"batch_slot", FValue(Free)}}));
			Taken.insert(Free);
		}
	}
} // namespace StockEngine

bool Stock::IsBeingPicked(const FRecordset& Transfer)
{
	return !Transfer.IsEmpty() && Transfer.Sudo().Get("being_picked").AsBool();
}
bool Stock::TakesNewMoves(const FRecordset& Transfer)
{
	const FRecordset Round = Transfer.Sudo().Related("batch_id");
	return !IsBeingPicked(Transfer) && (Round.IsEmpty() || !Round.Get("is_wave").AsBool());
}
FDomain Stock::MayTakeMoves(const FEnv& Env, const FDomain& Wanted)
{
	const FDomain Free = Wanted && FDomain{{.Field = "being_picked", .OperatorCode = ST_EQ, .Value = false}};
	// access: which transfers are on a wave is asked as the system, as batches are not everybody's to see; the search this
	// narrows is the user's
	const FRecordset OnWaves = Base::Search(Env.Sudo()["stock.picking"], Free && FDomain{{.Field = "batch_id.is_wave", .OperatorCode = ST_EQ, .Value = true}});
	return OnWaves.IsEmpty() ? Free : Free && FDomain{{.Field = "id", .OperatorCode = ST_NOT_IN, .Value = FValue::Ids(OnWaves)}};
}

// ---- transfers join and leave ----

namespace
{
	constexpr auto BatchLink = std::to_array<std::pair<std::string_view, std::string_view>>({{"batch_id", "stock.picking.batch"}});
	constexpr auto TransferLink = std::to_array<std::pair<std::string_view, std::string_view>>({{"picking_id", "stock.picking"}});

	// A transfer in a batch is of its operation type and company; finished, it stays in the batch it was done in.
	void RefuseJoinOutOfTurn(const FRecordset& Transfer, const FRecordset& Batch)
	{
		if (IsFinished(Transfer))
		{
			throw FError(LOCTEXT("FinishedInBatch", "A done or cancelled transfer does not join or leave a batch, or change its slot."));
		}
		if (Batch.IsEmpty())
		{
			return;
		}
		if (IsFinished(Batch))
		{
			throw FError(LOCTEXT("BatchIsOver", "This batch is over: no transfer joins it, leaves it or changes its slot."));
		}
		if (IdIn(Transfer, "picking_type_id") != IdIn(Batch, "picking_type_id") || IdIn(Transfer, "company_id") != IdIn(Batch, "company_id"))
		{
			throw FError(LOCTEXT("BatchOfOneType", "The transfers of a batch are all of its operation type and its company."));
		}
	}

	// The transfer gets the slot asked for; the one that had it gets the slot this one leaves.
	void SwapSlots(const FRecordset& Transfer, const FValue& Before)
	{
		const FValue Wanted = Transfer.Get("batch_slot");
		if (Wanted.IsNull())
		{
			return; // GiveSlots finds one
		}
		if (Wanted.AsInt() < 1)
		{
			throw FError(LOCTEXT("SlotFromOne", "The slots of a batch are numbered from 1."));
		}
		const FRecordset Other = TransfersOf(Transfer.Sudo().Related("batch_id")).Filtered([&](const FRecordset& One)
		{ return One.Id() != Transfer.Id() && !One.Get("batch_slot").IsNull() && One.Get("batch_slot").AsInt() == Wanted.AsInt(); });
		if (!Other.IsEmpty())
		{
			WriteForBatches(Other, Transfer.Env().Vals({{"batch_slot", Before}}));
		}
	}

	// One that joins a round under way, as in Odoo, is confirmed as the others were when it started.
	// review: confirming takes names of transfer groups after the transfers' rows, as starting a batch does
	void ConfirmForStarted(const FRecordset& Transfers)
	{
		Cast<FStockPicking>(Transfers.Filtered([](const FRecordset& Transfer)
		{ const FRecordset Batch = Transfer.Sudo().Related("batch_id"); return StateOf(Transfer) == "draft" && !Batch.IsEmpty() && StateOf(Batch) == "in_progress"; }))
			.ActionConfirm();
	}

	// After transfers were given a batch or a slot, all of them kept: the batches they left and joined are kept, asked
	// whether they may change, and their slots put right. `Was`: the batch and slot of each transfer before.
	void SettleJoined(const FRecordset& Transfers, const std::map<st_id, std::pair<st_id, FValue>>& Was, bool bSlotGiven)
	{
		const FRecordset System = Transfers.Sudo();
		ConfirmForStarted(Transfers);
		const FRecordset Batches = System.Env()["stock.picking.batch"];
		std::set<st_id> Touched = IdSet(System.Mapped("batch_id"));
		for (const auto& [Transfer, Before] : Was)
		{
			Touched.insert(Before.first);
		}
		Touched.erase(0);
		const FRecordset Kept = Batches.Browse(std::vector<st_id>(Touched.begin(), Touched.end()));
		Kept.LockForChange();
		for (const FRecordset&& Transfer : System)
		{
			const auto Found = Was.find(Transfer.Id());
			const auto [OldBatch, OldSlot] = Found == Was.end() ? std::pair<st_id, FValue>{} : Found->second;
			const FRecordset Batch = Transfer.Related("batch_id");
			RefuseJoinOutOfTurn(Transfer, Batch);
			if ((OldBatch != 0) && OldBatch != IdIn(Transfer, "batch_id"))
			{
				RefuseJoinOutOfTurn(Transfer, Batches.Browse({OldBatch}));
			}
			if (Batch.IsEmpty() || (OldBatch != Batch.Id() && !bSlotGiven))
			{
				WriteForBatches(Transfer, Transfer.Env().Vals({{"batch_slot", FValue()}}));
			}
			else if (bSlotGiven)
			{
				SwapSlots(Transfer, OldBatch == Batch.Id() ? OldSlot : FValue());
			}
			// On the picker's list, or off it again: what was picked stays picked on its own lines.
			if (const bool bPicked = !Batch.IsEmpty() && StateOf(Batch) == "in_progress"; bPicked != Transfer.Get("being_picked").AsBool())
			{
				WriteForBatches(Transfer, Transfer.Env().Vals({{"being_picked", bPicked}}));
			}
		}
		for (const FRecordset&& Batch : Kept)
		{
			GiveSlots(Batch);
		}
		NoteForBatches(Transfers.Env(), {.Batches = Touched});
	}
} // namespace

FRecordset FStockPickingInBatch::JoinOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, BatchLink);
	FRecordset Made;
	InBatchedStep(Env(), [&]
	{
		Made = Super(Vals);
		if (Vals.Has("batch_id") && !Vals.Get("batch_id").IsNull())
		{
			SettleJoined(Made, {}, Vals.Has("batch_slot"));
		}
	});
	return Made;
}

bool FStockPickingInBatch::JoinOnWrite_Implementation(FSuper Super, FVals Vals)
{
	if (FWritingBatches::IsOn())
	{
		return Super(Vals);
	}
	const bool bJoins = Vals.Has("batch_id") || Vals.Has("batch_slot");
	const bool bOther = Vals.Has("picking_type_id") || Vals.Has("company_id");
	RequireGivenSeen(Env(), Vals, BatchLink);
	bool bDone = false;
	InBatchedStep(Env(), [&]
	{
		if (!bJoins && !bOther)
		{
			bDone = Super(Vals);
			return;
		}
		RequireSeen(*this);
		CheckAccess(EPerm::Write); // before anyone's rows are waited for
		// The others of their batches are kept with them: one of those may give its slot up.
		(Sudo() | TransfersOf(LinkedNow(Sudo(), "batch_id", "stock.picking.batch"))).LockForChange();
		std::map<st_id, std::pair<st_id, FValue>> Was;
		for (const FRecordset&& Transfer : Sudo())
		{
			Was[Transfer.Id()] = {IdIn(Transfer, "batch_id"), Transfer.Get("batch_slot")};
		}
		bDone = Super(Vals);
		if (bJoins || !Sudo().Mapped("batch_id").IsEmpty())
		{
			SettleJoined(*this, Was, Vals.Has("batch_slot"));
		}
	});
	return bDone;
}

bool FStockPickingInBatch::LeaveOnUnlink_Implementation(FSuper Super)
{
	bool bDone = false;
	InBatchedStep(Env(), [&]
	{
		const std::set<st_id> Batches = IdSet(LinkedNow(Sudo(), "batch_id", "stock.picking.batch"));
		bDone = Super();
		NoteForBatches(Env(), {.Batches = Batches});
	});
	return bDone;
}

bool FStockPickingInBatch::ValidateInStep_Implementation(FSuper Super)
{
	bool bDone = false;
	InBatchedStep(Env(), [&]
	{ bDone = Super(); });
	return bDone;
}

namespace
{
	// The transfers that may be in a batch: not those made just now without one, which nobody else has seen yet.
	std::set<st_id> MayBeInBatch(const FRecordset& Transfers)
	{
		std::set<st_id> May;
		for (const FRecordset&& Transfer : Transfers.Sudo())
		{
			if (!Transfer.IsMadeNow() || !Transfer.Get("batch_id").IsNull())
			{
				May.insert(Transfer.Id());
			}
		}
		return May;
	}
} // namespace

void FStockPickingInBatch::AfterState_Implementation()
{
	FBatchNotes Notes{.Transfers = MayBeInBatch(*this)};
	for (const FRecordset& Transfer : *this)
	{
		if (StateOf(Transfer) == "assigned")
		{
			Notes.Ready.insert(Transfer.Id());
		}
	}
	NoteForBatches(Env(), Notes);
}

void FStockPickingInBatch::AfterPlan_Implementation()
{
	NoteForBatches(Env(), {.Transfers = MayBeInBatch(*this)});
}

// ---- the steps of moves and lines ----

namespace
{
	// A transfer on a pick round under way is given no new move: the picker's list would grow behind their back. The rest a
	// validation splits off a move is made in the same transfer before it goes to the backorder, and is no new move.
	void RefuseMoveWhilePicked(const FRecordset& Moves, const FVals& Vals)
	{
		if (!Vals.Has("picking_id") || Vals.Get("picking_id").IsNull() || FBatchedStep::IsValidating(Moves.Env()))
		{
			return;
		}
		RequireSeen(Moves);
		RequireGivenSeen(Moves.Env(), Vals, TransferLink); // one not seen is answered as one not there, not as one being picked
		const st_id Given = Vals.Get("picking_id").AsInt();
		const FRecordset Transfer = Moves.Env().Sudo()["stock.picking"].Browse({Given});
		// With the transfers the moves leave, in id order, as the write itself keeps them next.
		(Transfer | Moves.Sudo().Mapped("picking_id")).LockForChange();
		const bool bNew = Moves.IsEmpty() || !Moves.Filtered([&](const FRecordset& Move)
		{ return IdIn(Move, "picking_id") != Given; })
		                                          .IsEmpty();
		if (bNew && Stock::IsBeingPicked(Transfer))
		{
			throw FError(LOCTEXT("MoveWhilePicked", "This transfer is being picked in a batch that has started, and takes no new products until the batch is finished or called off."));
		}
	}
} // namespace

FRecordset FStockMoveInBatch::CreateInStep_Implementation(FSuper Super, FVals Vals)
{
	FRecordset Made;
	InBatchedStep(Env(), [&]
	{
		TakeStartingLinks(*this, Vals, TransferLink);
		RefuseMoveWhilePicked(Browse({}), Vals);
		Made = Super(Vals);
	});
	return Made;
}

bool FStockMoveInBatch::WriteInStep_Implementation(FSuper Super, FVals Vals)
{
	bool bDone = false;
	InBatchedStep(Env(), [&]
	{
		RefuseMoveWhilePicked(*this, Vals);
		bDone = Super(Vals);
	});
	return bDone;
}

bool FStockMoveInBatch::UnlinkInStep_Implementation(FSuper Super)
{
	bool bDone = false;
	InBatchedStep(Env(), [&]
	{
		RequireSeen(*this); // one not seen is answered as one not there: before its transfer is looked for
		const FBatchNotes Notes{.Transfers = IdSet(Sudo().Mapped("picking_id"))};
		bDone = Super();
		NoteForBatches(Env(), Notes);
	});
	return bDone;
}

void FStockMoveInBatch::ConfirmInStep_Implementation(FSuper Super)
{
	InBatchedStep(Env(), [&]
	{ Super(); });
}

void FStockMoveInBatch::AssignInStep_Implementation(FSuper Super)
{
	InBatchedStep(Env(), [&]
	{ Super(); });
}

void FStockMoveInBatch::FinishInStep_Implementation(FSuper Super, bool bCancelRest)
{
	InBatchedStep(Env(), [&]
	{ Super(bCancelRest); },
	              true);
}

void FStockMoveInBatch::CancelInStep_Implementation(FSuper Super)
{
	InBatchedStep(Env(), [&]
	{ Super(); });
}

void FStockMoveInBatch::UnreserveInStep_Implementation(FSuper Super)
{
	InBatchedStep(Env(), [&]
	{ Super(); });
}

FRecordset FStockMoveLineInBatch::CreateInStep_Implementation(FSuper Super, FVals Vals)
{
	FRecordset Made;
	InBatchedStep(Env(), [&]
	{
		Made = Super(Vals);
		NoteForBatches(Env(), {.Transfers = IdSet(Made.Sudo().Mapped("picking_id"))});
	});
	return Made;
}

bool FStockMoveLineInBatch::WriteInStep_Implementation(FSuper Super, FVals Vals)
{
	bool bDone = false;
	InBatchedStep(Env(), [&]
	{
		RequireSeen(*this); // one not seen is answered as one not there: before its transfer is looked for
		const FBatchNotes Left{.Transfers = Vals.Has("picking_id") ? IdSet(Sudo().Mapped("picking_id")) : std::set<st_id>{}};
		bDone = Super(Vals);
		NoteForBatches(Env(), Left);
	});
	return bDone;
}

bool FStockMoveLineInBatch::UnlinkInStep_Implementation(FSuper Super)
{
	bool bDone = false;
	InBatchedStep(Env(), [&]
	{
		RequireSeen(*this); // one not seen is answered as one not there: before its transfer is looked for
		const FBatchNotes Notes{.Transfers = IdSet(Sudo().Mapped("picking_id"))};
		bDone = Super();
		NoteForBatches(Env(), Notes);
	});
	return bDone;
}

void FStockMoveLineInBatch::AfterLine_Implementation()
{
	NoteForBatches(Env(), {.Transfers = IdSet(Sudo().Mapped("picking_id"))});
}

// ---- the batch itself ----

namespace
{
	constexpr auto GivenToBatch = std::to_array<std::pair<std::string_view, std::string_view>>({{"user_id", "res.users"}, {"picking_type_id", "stock.picking.type"}, {"picking_ids", "stock.picking"}});

	// A round is given to somebody who works in its company: another company's person could not open it.
	void RequireOwnPeople(const FRecordset& Batches)
	{
		for (const FRecordset&& Batch : Batches.Sudo())
		{
			const FRecordset Person = Batch.Related("user_id");
			if (!Person.IsEmpty() && !Person.Related("company_ids").Contains(IdIn(Batch, "company_id")))
			{
				throw FError(LOCTEXT("BatchPerson", "The person a batch is given to works in the company of the batch."));
			}
		}
	}
	// The buttons ask the user's right to the batches and to every transfer in them before anyone's rows are waited for.
	void RequireRoundIsTheirs(const FRecordset& Batches)
	{
		RequireSeen(Batches);
		Batches.CheckAccess(EPerm::Write);
		const FRecordset Transfers = Batches.Env()["stock.picking"].Browse(TransfersOf(Batches).Ids());
		RequireSeen(Transfers);
		Transfers.CheckAccess(EPerm::Write);
	}
	// Refuses a batch that is not in one of these states now, its transfers being kept.
	void RequireRoundIs(const FRecordset& Batches, std::initializer_list<FValue> States)
	{
		const FRecordset Fitting = Base::Search(Batches.Env().Sudo()["stock.picking.batch"], FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Batches)}} && FDomain::In("state", States));
		if (Fitting.Ids().size() != Batches.Ids().size())
		{
			throw FError(LOCTEXT("BatchNotInState", "This batch has moved on: it was started, finished or called off meanwhile. Look at it again."));
		}
	}
} // namespace

namespace
{
	// A day given to batches is every open transfer's of theirs, as in Odoo. Emptied, it is the first transfer's again.
	void PlanTransfersOf(const FRecordset& Batches, const FValue& Day)
	{
		if (!Day.IsNull())
		{
			Base::Write(Batches.Env()["stock.picking"].Browse(Unfinished(TransfersOf(Batches)).Ids()), Batches.Env().Vals({{"scheduled_date", Day}}));
		}
		NoteForBatches(Batches.Env(), {.Batches = IdSet(Batches)});
	}
} // namespace

FRecordset FStockPickingBatch::NumberOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, GivenToBatch);
	const st_id Type = Vals.Has("picking_type_id") && !Vals.Get("picking_type_id").IsNull() ? Vals.Get("picking_type_id").AsInt() : 0;
	if (Type == 0)
	{
		throw FError(LOCTEXT("BatchWithoutType", "Choose the operation type whose transfers the batch is for."));
	}
	// The number is the sequence's, whoever makes the batch, and the company the operation type's: only C++ can give another,
	// the field being read-only.
	if (!Vals.Has("company_id"))
	{
		Vals.Set("company_id", Env().Sudo()["stock.picking.type"].Browse({Type}).Get("company_id"));
	}
	Vals.Set("name", FValue(std::string_view(FIrSequence::Next(Env().Sudo(), "stock.picking.batch"))));
	FRecordset Made;
	InBatchedStep(Env(), [&]
	{
		Made = Super(Vals);
		RequireOwnPeople(Made);
		PlanTransfersOf(Made, Vals.Get("scheduled_date"));
	});
	return Made;
}

// review: transfers given through the batch's own list are kept after the batch's row when the same write changes the batch
// too, against the order at the top; PostgreSQL ends a circle by refusing one of the two, who is run again
bool FStockPickingBatch::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	if (FWritingBatches::IsOn())
	{
		return Super(Vals);
	}
	RequireGivenSeen(Env(), Vals, GivenToBatch);
	bool bDone = false;
	InBatchedStep(Env(), [&]
	{
		if (Vals.Has("scheduled_date"))
		{
			RequireSeen(*this);
			KeepBatches(*this, KeepTransfersOf(*this));
			RequireRoundIs(*this, {"draft", "in_progress"});
		}
		if (Vals.Has("picking_type_id"))
		{
			RequireSeen(*this);
			if (!TransfersOf(*this).IsEmpty())
			{
				throw FError(LOCTEXT("BatchTypeStays", "A batch with transfers keeps its operation type: take them out first."));
			}
			Vals.Set("company_id", Env().Sudo()["stock.picking.type"].Browse({Vals.Get("picking_type_id").AsInt()}).Get("company_id"));
		}
		bDone = Super(Vals);
		if (Vals.Has("user_id") || Vals.Has("picking_type_id"))
		{
			RequireOwnPeople(*this);
		}
		if (Vals.Has("scheduled_date"))
		{
			PlanTransfersOf(*this, Vals.Get("scheduled_date"));
		}
	});
	return bDone;
}

bool FStockPickingBatch::LetGoOnUnlink_Implementation(FSuper Super)
{
	RequireSeen(*this);
	CheckAccess(EPerm::Unlink);
	RequireMayChange(Env()["stock.picking"].Browse(TransfersOf(*this).Ids())); // they are taken out of it
	bool bDone = false;
	InBatchedStep(Env(), [&]
	{
		const FRecordset Transfers = KeepTransfersOf(*this);
		KeepBatches(*this, Transfers);
		RequireRoundIs(*this, {"draft", "cancel"});
		TakeOutOfBatches(Transfers);
		bDone = Super();
	});
	return bDone;
}

// review: confirming the drafts takes names of transfer groups after their rows, as a validation of drafts does
std::string FStockPickingBatch::ActionStart_Implementation()
{
	RequireRoundIsTheirs(*this);
	InBatchedStep(Env(), [&]
	{
		const FRecordset Transfers = KeepTransfersOf(*this);
		RequireRoundIs(*this, {"draft"});
		const FRecordset Own = Env()["stock.picking"].Browse(Unfinished(Transfers).Ids());
		Cast<FStockPicking>(Own.Filtered([](const FRecordset& Transfer)
		{ return StateOf(Transfer) == "draft"; }))
			.ActionConfirm();
		KeepBatches(*this, Transfers);
		for (const FRecordset& Batch : *this)
		{
			const FRecordset Going = Unfinished(TransfersOf(Batch));
			if (Going.IsEmpty())
			{
				throw FError(LOCTEXT("BatchEmpty", "There is nothing to pick: put transfers in the batch first."));
			}
			FVals Values = Env().Vals({{"date_started", FValue(Now())}});
			if (Batch.Get("user_id").IsNull())
			{
				Values.Set("user_id", FValue::Ref(Env().Uid()));
			}
			WriteForBatches(Batch, Values);
			WriteForBatches(Going, Env().Vals({{"being_picked", true}}));
		}
		NoteForBatches(Env(), {.Batches = IdSet(*this)});
	});
	return {};
}

bool FStockPickingBatch::ActionAssign_Implementation()
{
	RequireRoundIsTheirs(*this);
	Cast<FStockPicking>(Env()["stock.picking"].Browse(Unfinished(TransfersOf(*this)).Ids())).ActionAssign();
	return true; // untested (return false): the screens read the record again whatever a button answers
}

namespace
{
	// Ends rounds without validating, in a step of their own: their open transfers are on their own again.
	void EndRounds(const FRecordset& Batches)
	{
		InBatchedStep(Batches.Env(), [&]
		{
			const FRecordset Transfers = KeepTransfersOf(Batches);
			KeepBatches(Batches, Transfers);
			RequireRoundIs(Batches, {"draft", "in_progress"});
			TakeOutOfBatches(Unfinished(Transfers)); // what was picked stays picked on each transfer's lines
			WriteForBatches(Batches, Batches.Env().Vals({{"called_off", true}}));
			NoteForBatches(Batches.Env(), {.Batches = IdSet(Batches)});
		});
	}
} // namespace

// review: a batch somebody makes while the switch is being turned off is not seen here; nothing starts it any more
void StockEngine::CallOffOpenBatches(const FEnv& Where)
{
	// access: the switch is one for every company, so the rounds of all of them end with it
	const FRecordset Open = Base::Search(Where.Sudo()["stock.picking.batch"], FDomain::In("state", {"draft", "in_progress"}));
	if (!Open.IsEmpty()) // untested: it only spares a step about no batches
	{
		EndRounds(Open);
	}
}

void StockEngine::FollowOpenBatches(const FEnv& Where)
{
	// access: the switch is one for every company; only what the engine itself keeps of their rounds is written again
	NoteForBatches(Where, {.Batches = IdSet(Base::Search(Where.Sudo()["stock.picking.batch"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "in_progress"}}))});
}

bool FStockPickingBatch::ActionCallOff_Implementation()
{
	RequireRoundIsTheirs(*this);
	EndRounds(*this);
	return true; // untested (return false): the screens read the record again whatever a button answers
}

// ---- merging ----

namespace
{
	// Refuses batches that are not one round together: several, of one operation type, all not started or all under way.
	void RequireOneRoundOf(const FRecordset& Batches)
	{
		if (IdSet(Batches).size() < 2)
		{
			throw FError(LOCTEXT("MergeSeveral", "Choose two batches or more to merge."));
		}
		const size_t Waves = Batches.Filtered([](const FRecordset& Batch)
		{ return Batch.Get("is_wave").AsBool(); })
		                         .Num();
		if (Waves != 0 && Waves != Batches.Num())
		{
			throw FError(LOCTEXT("MergeWaves", "Waves are merged with waves, and batches with batches."));
		}
		if (Batches.Mapped("picking_type_id").Ids().size() != 1)
		{
			throw FError(LOCTEXT("MergeOneType", "Only batches of one operation type are merged."));
		}
		if (!Batches.Filtered(&IsFinished).IsEmpty())
		{
			throw FError(LOCTEXT("MergeOver", "A batch that is done or cancelled is not merged."));
		}
		const std::string State(StateOf(Batches.Browse({Batches.Ids().front()})));
		if (!Batches.Filtered([&](const FRecordset& Batch)
		{ return StateOf(Batch) != State; })
		         .IsEmpty())
		{
			throw FError(LOCTEXT("MergeOneState", "Only batches that have not started are merged with each other, or ones that all have."));
		}
	}
	// The batch planned first, whose person and note the merged one takes; the first given when none has a date.
	FRecordset PlannedFirst(const FRecordset& Batches)
	{
		const FRecordset Planned = Batches.Filtered([](const FRecordset& Batch)
		{ return !Batch.Get("scheduled_date").IsNull(); });
		const FRecordset Among = Planned.IsEmpty() ? Batches : Planned.Sorted("scheduled_date");
		return Batches.Browse({Among.Ids().front()});
	}
} // namespace

// As Odoo's: who picks and the note are those of the batch planned first, also when it says none; the others are deleted.
std::string FStockPickingBatch::ActionMerge_Implementation()
{
	RequireRoundIsTheirs(*this);
	RequireOneRoundOf(Sudo());
	const FRecordset Batches = Env()["stock.picking.batch"];
	const FRecordset Kept = Batches.Browse({Ids().front()});
	const FRecordset Others = Batches.Browse(Ids()).Filtered([&](const FRecordset& Batch)
	{ return Batch.Id() != Kept.Id(); });
	Others.CheckAccess(EPerm::Unlink);
	const std::string Stage(StateOf(Kept));
	std::string Words;
	InBatchedStep(Env(), [&]
	{
		const FRecordset Transfers = KeepTransfersOf(*this);
		KeepBatches(*this, Transfers);
		RequireRoundIs(*this, {FValue(std::string_view(Stage))});
		const FRecordset First = PlannedFirst(Sudo());
		Base::Write(Kept, Env().Vals({{"user_id", First.Get("user_id")}, {"note", First.Get("note")}}));
		const FRecordset Moved = Transfers.Filtered([&](const FRecordset& Transfer)
		{ return IdIn(Transfer, "batch_id") != Kept.Id(); });
		WriteForBatches(Moved, Env().Vals({{"batch_id", FValue::Ref(Kept.Id())}, {"batch_slot", FValue()}}));
		GiveSlots(Kept);
		WriteForBatches(Others, Env().Vals({{"state", "cancel"}})); // empty now, and one under way is not deleted
		Base::Unlink(Others);
		NoteForBatches(Env(), {.Batches = IdSet(Kept)});
		Words = FLocText::Format(LOCTEXT("BatchesMerged", "{0} has the transfers of all {1} batches now."), std::string(Base::DisplayName(Kept)), std::to_string(Ids().size()));
	});
	return Words;
}

// ---- finishing ----

namespace
{
	FRecordset LinesWith(const FRecordset& Transfer, const FDomain& More)
	{
		return Base::Search(Transfer.Env().Sudo()["stock.move.line"], FDomain{{.Field = "picking_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Transfer.Id())}, {.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}, {.Field = "quantity", .OperatorCode = ST_GT, .Value = 0.0}} && More);
	}
	// The transfers a finished round validates: those something was picked for; when nothing was picked at all, those
	// something is held back for, done with all of it, as a transfer's own button does.
	FRecordset GoingAtTheEnd(const FRecordset& Open)
	{
		const FRecordset Picked = Open.Filtered([](const FRecordset& Transfer)
		{ return !LinesWith(Transfer, {{.Field = "picked", .OperatorCode = ST_EQ, .Value = true}}).IsEmpty(); });
		return !Picked.IsEmpty() ? Picked : Open.Filtered([](const FRecordset& Transfer)
		{ return !LinesWith(Transfer, FDomain()).IsEmpty(); });
	}
	// A package that was to go whole, but of which something stays behind, was opened: what was picked of it goes loose. Only
	// where something was picked; where nothing was, all goes, packages with it.
	void OpenPackagesPickedInPart(const FRecordset& Transfers)
	{
		for (const FRecordset&& Transfer : Transfers)
		{
			const FRecordset Whole = LinesWith(Transfer, {{.Field = "package_id", .OperatorCode = ST_NE, .Value = FValue()}}).Filtered([](const FRecordset& Line)
			{ return IdIn(Line, "package_id") == IdIn(Line, "result_package_id"); });
			const FRecordset Picked = Whole.Filtered([](const FRecordset& Line)
			{ return Line.Get("picked").AsBool(); });
			const std::set<st_id> Opened = IdSet((Whole - Picked).Mapped("package_id"));
			const FRecordset TakenOut = Picked.Filtered([&](const FRecordset& Line)
			{ return Opened.contains(IdIn(Line, "package_id")); });
			if (!TakenOut.IsEmpty())
			{
				Base::Write(Transfer.Env()["stock.move.line"].Browse(TakenOut.Ids()), Transfer.Env().Vals({{"result_package_id", FValue()}}));
			}
		}
	}
	void ValidateRound(const FRecordset& Transfers)
	{
		OpenPackagesPickedInPart(Transfers);
		Transfers.Call(Stock::ValidateTransfer);
	}
	// Validates the transfers in one step of the engine; refused, each in a step of its own, so that one that cannot go
	// keeps nobody else back and is never half done. Gives what was refused, by transfer.
	std::vector<std::pair<FRecordset, std::string>> ValidateTogetherOrApart(const FRecordset& Transfers)
	{
		std::vector<std::pair<FRecordset, std::string>> Refused;
		const FEnv Where = Transfers.Env();
		try
		{
			Where.Atomic([&]
			{ ValidateRound(Transfers); });
			return Refused;
		}
		catch (const FFault&)
		{
			throw;
		}
		catch (const FError& Problem)
		{
			if (Transfers.Ids().size() == 1)
			{
				Refused.emplace_back(Transfers, Problem.what());
				return Refused;
			}
		}
		for (const FRecordset&& Transfer : Transfers)
		{
			try
			{
				Where.Atomic([&]
				{ ValidateRound(Transfer); });
			}
			catch (const FFault&)
			{
				throw;
			}
			catch (const FError& Problem)
			{
				Refused.emplace_back(Transfer, Problem.what());
			}
		}
		return Refused;
	}
	std::string ToldOfLeftOut(const FRecordset& LeftOut)
	{
		return LeftOut.IsEmpty() ? std::string() : "\n" + FLocText::Format(LOCTEXT("BatchLeftOut", "Nothing was picked for {0}: taken out of the batch, to be picked another time."), NamesOf(LeftOut));
	}
	// What a finished round tells its picker.
	std::string ToldAtTheEnd(size_t Done, const FRecordset& LeftOut, const std::vector<std::pair<FRecordset, std::string>>& Refused)
	{
		std::string Words = FLocText::Format(LOCTEXT("BatchFinished", "Transfers done: {0}."), std::to_string(Done)) + ToldOfLeftOut(LeftOut);
		for (const auto& [Transfer, Why] : Refused)
		{
			Words += "\n" + FLocText::Format(LOCTEXT("BatchRefused", "{0} could not be done and stays in the batch: {1}"), std::string(Base::DisplayName(Transfer)), Why);
		}
		return Words;
	}
	// The end of a round whose picker may not validate its transfers, all of them being of one operation type and company: no
	// goods move. Those that would have gone wait for approval and stay in the round, picked as they are, and the round stays
	// under way until an administrator finishes it, or validates or sends back each transfer. What becomes of a rest and of
	// goods past their date is asked of the administrator then.
	std::string AskForRound(const FRecordset& Going, const FRecordset& LeftOut)
	{
		StockApproval::AskFor(Going);
		TakeOutOfBatches(LeftOut);
		return FLocText::Format(LOCTEXT("BatchWaits", "Thank you. An Inventory administrator approves {0} before the goods move. The batch stays open until then."), NamesOf(Going)) + ToldOfLeftOut(LeftOut);
	}
} // namespace

FVals FStockPickingBatch::ActionFinish_Implementation()
{
	return FinishRound(*this);
}

void FStockPickingBatch::ComputeHasExpiredLots_Implementation()
{
	for (const FStockPickingBatch& Batch : *this)
	{
		// access: whoever reads the batch is told whether goods past their date are in it, and nothing else of its transfers
		Batch.HasExpiredLots = !IsFinished(Batch) && !GoingAtTheEnd(Unfinished(Batch.Sudo().Related("picking_ids"))).Filtered([](const FRecordset& Transfer)
		{ return Transfer.Get("has_expired_lots").AsBool(); })
		                                                  .IsEmpty();
	}
}

FVals StockEngine::FinishRound(const FRecordset& Batch, const std::string& Answered)
{
	RequireRoundIsTheirs(Batch);
	Batch.EnsureOne();
	const FEnv Env = Batch.Env();
	return StockBackorder::AskWhenOpen(Env, Answered, [&]
	{
		std::string Words;
		InBatchedStep(Env, [&]
		{
			const FRecordset Transfers = Env["stock.picking"].Browse(Unfinished(KeepTransfersOf(Batch)).Ids());
			RequireRoundIs(Batch, {"in_progress"});
			const FRecordset Going = GoingAtTheEnd(Transfers);
			const FRecordset LeftOut = Transfers - Going;
			if (Going.IsEmpty())
			{
				throw FError(LOCTEXT("BatchNothingToDo", "There is nothing to finish: no quantity is held back or picked for any transfer of this batch."));
			}
			if (StockApproval::MustAskAny(Going))
			{
				Words = AskForRound(Going, LeftOut);
				return;
			}
			StockBackorder::RequireDecided(Going, Batch.Id(), Answered);
			// The key StockPackage.cpp reads: a package named to go whole of which the picker left something is opened.
			const auto Opened = Env.WithContext({{"open_packages", true}});
			const auto Refused = ValidateTogetherOrApart(Going);
			const size_t Done = Going.Ids().size() - Refused.size();
			if (Done == 0)
			{
				throw FError(Refused.front().second); // nothing changed, and nothing is taken out
			}
			TakeOutOfBatches(LeftOut);
			if (Done < Transfers.Ids().size())
			{
				Words = ToldAtTheEnd(Done, LeftOut, Refused);
			}
		});
		return Words.empty() ? Env.Vals() : StockBackorder::WindowTelling(Env, Words);
	});
}

#undef LOCTEXT_NAMESPACE
