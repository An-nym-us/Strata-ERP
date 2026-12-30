// A transfer as a whole: made with its number, given another type or places, its buttons, which work on all its moves, and
// deleted with them. What a step does to each move is in StockEngine.cpp, with the order rows are kept in at its top.
#include "StockEngineParts.h"
#include "StockTransferNumber.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockMoves.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	constexpr auto TransferLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"location_id", "stock.location"}, {"location_dest_id", "stock.location"}, {"picking_type_id", "stock.picking.type"}, {"backorder_id", "stock.picking"}, {"return_id", "stock.picking"}, {"company_id", "res.company"}, {"user_id", "res.users"}});
	// A transfer and the places it goes from and to, as the user sees them: what moves it is the user's when they are.
	void RequireTransferPlacesSeen(const FRecordset& Transfers)
	{
		RequireSeen(Transfers);
		RequireSeen(AllLinked(Transfers, "location_id"));
		RequireSeen(AllLinked(Transfers, "location_dest_id"));
	}
} // namespace

FRecordset StockEngine::MakeTransfers(const FEnv& Env, const std::vector<FVals>& Rows)
{
	FRecordset Made;
	Env.Atomic([&]
	{
		FAskingOnce Asking(Env);
		RequireGivenSeen(Env, Rows, TransferLinks);       // of all of them at once: each transfer's own create finds it asked
		const FNumbersTogether Numbers(Env.Sudo(), Rows); // access: the numbering is the operation type's, whoever makes the transfer
		Made = Env["stock.picking"].CreateMany(Rows);
		Asking.AskAgain(Env);
	});
	return Made;
}

FRecordset FStockPicking::NumberOnCreate_Implementation(FSuper Super, FVals Vals)
{
	FAskingOnce Asking(Env());                     // its moves are made in here, all from and to the same places
	TakeStartingLinks(*this, Vals, TransferLinks); // a copy too: of what the user sees, at places they see
	const bool bGiven = FNumbersTogether::HasGiven(Vals);
	const bool bTyped = !bGiven && Vals.Has("name") && Vals.Get("name").AsStr() != "/";
	if (!bGiven && !bTyped)
	{
		const FRecordset Type = Env()["stock.picking.type"].Browse({Vals.Get("picking_type_id").AsInt()});
		// The numbering is the operation type's, whoever makes the transfer: users of Inventory do not read sequences.
		const FRecordset Numbering = Type.Related("sequence_id").Sudo(); // a type that is gone was refused with the links above
		if (!Numbering.IsEmpty())
		{
			Vals.Set("name", FValue(std::string_view(NextFreeNumber(Numbering, Vals.Get("company_id").AsInt()))));
		}
	}
	FRecordset Made;
	Env().Atomic([&]
	{
		if (Vals.Has("name"))
		{
			KeepNumber(Vals);
		}
		Made = Super(Vals);
		if (bTyped)
		{
			RequireNumbersFree(Made); // after the rights: who may not make one is not told which numbers there are
		}
		Asking.AskAgain(Env());
	});
	return Made;
}

// A transfer given another type or places is one the user sees, at places they see, before and after.
namespace
{
	// As Odoo: a transfer of another operation type gets the next number of that one.
	void NumberAnew(const FRecordset& Transfers)
	{
		for (const FRecordset&& Transfer : Transfers.Sudo()) // access: the numbering is the operation type's, whoever chooses it
		{
			const FRecordset Numbering = Transfer.Related("picking_type_id").Related("sequence_id");
			if (!Numbering.IsEmpty())
			{
				const std::string Number = NextFreeNumber(Numbering, IdIn(Transfer, "company_id"));
				Base::Write(Transfer, Transfer.Env().Vals({{"name", FValue(std::string_view(Number))}}));
			}
		}
	}
	// What says what a transfer moved, from where to where, for whom: not changed once it is done or cancelled.
	constexpr auto TransferFrozenOnceDone = std::to_array<std::string_view>({"picking_type_id", "location_id", "location_dest_id", "partner_id", "owner_id", "name", "move_type", "company_id"});
} // namespace

bool FStockPicking::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	const bool bMoved = Vals.Has("picking_type_id") || Vals.Has("location_id") || Vals.Has("location_dest_id");
	RequireGivenSeen(Env(), Vals, TransferLinks);
	if (bMoved)
	{
		RequireTransferPlacesSeen(*this);
	}
	bool bDone = false;
	Env().Atomic([&]
	{
		// As Odoo's _autoconfirm_picking: what is added to a transfer under way is under way too, not left a draft in it.
		const FRecordset UnderWay = Vals.Has("move_ids") ? FRecordset::Filtered([](const FRecordset& Transfer)
		{ return StateOf(Transfer) != "draft" && !IsFinished(Transfer); })
		                                                 : Env()["stock.picking"];
		if (GivesAny(Vals, TransferFrozenOnceDone))
		{
			RequireSeen(*this);     // one not seen is answered as one not there, not as one done
			Sudo().LockForChange(); // its state read as kept
			if (!Sudo().Filtered(&IsFinished).IsEmpty())
			{
				throw FError(LOCTEXT("FinishedTransfer", "A done or cancelled transfer is not changed in what it moved, from where, to where or for whom: what was moved is corrected by a move back."));
			}
		}
		const FRecordset Retyped = Vals.Has("picking_type_id") && !Vals.Has("name") ? FRecordset::Filtered([&](const FRecordset& Transfer)
		{ return IdIn(Transfer, "picking_type_id") != Vals.Get("picking_type_id").AsInt(); })
		                                                                            : Env()["stock.picking"];
		const FRecordset Renumbered = WhoseNumberChanges(*this, Vals);
		if (Vals.Has("name") && !Renumbered.IsEmpty())
		{
			KeepNumber(Vals);
		}
		bDone = Super(Vals);
		NumberAnew(Retyped);
		RequireNumbersFree(Renumbered);
		if (bMoved)
		{
			RequireTransferPlacesSeen(*this);
		}
		if (!UnderWay.IsEmpty())
		{
			Cast<FStockMove>(AllLinked(UnderWay, "move_ids")).ActionConfirm(); // the drafts among them
			JoinAlike(UnderWay);
		}
	});
	return bDone;
}

// A transfer's buttons work on all its moves: one the user may not see refuses the step (RequirePlacesSeen) rather than
// being left out of it.
bool FStockPicking::ActionConfirm_Implementation()
{
	RequireMayChangeTransfers(*this);
	Env().Atomic([&]
	{
		Cast<FStockMove>(AllLinked(*this, "move_ids")).ActionConfirm();
		JoinAlike(*this);
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

bool FStockPicking::ActionAssign_Implementation()
{
	RequireMayChangeTransfers(*this);
	const FRecordset Drafts = FRecordset::Filtered([](const FRecordset& Transfer)
	{ return StateOf(Transfer) == "draft"; });
	if (!Drafts.IsEmpty())
	{
		Cast<FStockPicking>(Drafts).ActionConfirm();
	}
	// As Odoo: the urgent first, then what is promised first, then what is planned first.
	const FRecordset Moves = AllLinked(*this, "move_ids").Sorted([](const FRecordset& Move)
	{
		const FValue Promised = Move.Get("date_deadline");
		return std::tuple(Move.Get("priority").AsStr() != "1", Promised.IsNull(), Promised.IsNull() ? int64_t{0} : Promised.AsDatetime().Micros, Move.Get("date").AsDatetime().Micros, Move.Id());
	});
	Cast<FStockMove>(Moves).ActionConfirm();
	Cast<FStockMove>(Moves).ActionAssign();
	return true; // untested (return false): the screens read the record again whatever a button answers
}

bool FStockPicking::ActionCancel_Implementation()
{
	RequireMayChangeTransfers(*this);
	Cast<FStockMove>(AllLinked(*this, "move_ids")).ActionCancel();
	return true; // untested (return false): the screens read the record again whatever a button answers
}

bool FStockPicking::DoUnreserve_Implementation()
{
	RequireMayChangeTransfers(*this);
	Cast<FStockMove>(AllLinked(*this, "move_ids")).DoUnreserve();
	return true; // untested (return false): the screens read the record again whatever a button answers
}

// A transfer deleted takes its moves with it, cancelled first, as in Odoo: none is left without a transfer, holding stock.
bool FStockPicking::CancelMovesOnUnlink_Implementation(FSuper Super)
{
	CheckAccess(EPerm::Unlink);
	bool bDone = false;
	Env().Atomic([&]
	{
		// Every move, whoever may see it: cancelling asks the user's right to each, before they are deleted as the system.
		const FRecordset Moves = AllLinked(*this, "move_ids");
		Cast<FStockMove>(Moves).ActionCancel();
		Base::Unlink(Moves.Sudo()); // cancelled, they hold nothing; a user who may delete the transfer may delete them with it
		bDone = Super();
	});
	return bDone;
}

#undef LOCTEXT_NAMESPACE
