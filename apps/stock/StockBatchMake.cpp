// Which transfers go together on one pick round: by the limits and the grouping of their operation type, for transfers
// that batch by themselves as they become ready, and for the buttons.
#include "StockBatch.h"
#include "StockEngineParts.h"
#include "Strata/Base.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	// What transfers of one operation type must share to go together, as its grouping says.
	// Odoo's "group by destination" is the country of the contact; the places are the transfers' own.
	std::string GroupOf(const FRecordset& Transfer, const FRecordset& Type)
	{
		std::string Group = "type " + std::to_string(Type.Id());
		const auto Add = [&](std::string_view Switch, st_id Shared)
		{
			if (Type.Get(Switch).AsBool())
			{
				Group += " " + std::string(Switch) + " " + std::to_string(Shared);
			}
		};
		Add("batch_group_by_partner", IdIn(Transfer, "partner_id"));
		Add("batch_group_by_destination", IdIn(Transfer.Related("partner_id"), "country_id"));
		Add("batch_group_by_src_loc", IdIn(Transfer, "location_id"));
		Add("batch_group_by_dest_loc", IdIn(Transfer, "location_dest_id"));
		return Group;
	}

	// How much a transfer, or a whole batch, puts on the cart. The lines are its moves, as Odoo counts them.
	struct FLoad
	{
		int64_t Lines = 0, Transfers = 0;
		double Weight = 0;
		void Add(const FLoad& More) noexcept
		{
			Lines += More.Lines;
			Transfers += More.Transfers;
			Weight += More.Weight;
		}
	};
	// speed: every open move and its product is read; a sum kept on the transfer, if batching thousands shows it
	FLoad LoadOf(const FRecordset& Transfer)
	{
		FLoad Load{.Transfers = 1};
		for (const FRecordset&& Move : Unfinished(Transfer.Related("move_ids")))
		{
			++Load.Lines;
			Load.Weight += Move.Get("product_qty").AsFloat() * Move.Related("product_id").Get("weight").AsFloat();
		}
		return Load;
	}
	// Whether the load keeps to the operation type's limits; a limit of none, or zero, is no limit.
	bool IsWithinLimits(const FLoad& Load, const FRecordset& Type)
	{
		const int64_t MostLines = Type.Get("batch_max_lines").AsInt();
		const int64_t MostTransfers = Type.Get("batch_max_pickings").AsInt();
		const double MostWeight = Type.Get("batch_max_weight").AsFloat();
		return (MostLines <= 0 || Load.Lines <= MostLines) && (MostTransfers <= 0 || Load.Transfers <= MostTransfers) && (MostWeight <= 0 || Load.Weight <= MostWeight + (QuantityStep / 2));
	}

	// A batch transfers may still join: what its transfers share, and how much they are.
	struct FOpenBatch
	{
		st_id Id = 0;
		std::string Group{};
		FLoad Load{};
		std::vector<st_id> Joining{};
	};
	// The batch as one that others may join; none when it is empty (somebody is putting it together) or its transfers,
	// chosen by hand, do not share what the operation type groups by.
	std::optional<FOpenBatch> AsOpenBatch(const FRecordset& Batch)
	{
		FOpenBatch Open{.Id = Batch.Id()};
		const FRecordset Type = Batch.Related("picking_type_id");
		for (const FRecordset&& Transfer : Unfinished(TransfersOf(Batch)))
		{
			const std::string Group = GroupOf(Transfer, Type);
			if (!Open.Group.empty() && Open.Group != Group)
			{
				return std::nullopt;
			}
			Open.Group = Group;
			Open.Load.Add(LoadOf(Transfer));
		}
		return Open.Group.empty() ? std::nullopt : std::make_optional(Open);
	}

	// The names of the operation types, kept in name order: of two who batch transfers of one type at once, the second sees
	// the batch the first made, so that neither makes a second one or fills one twice.
	void KeepTypeNames(const FRecordset& Types)
	{
		std::set<std::string> Names;
		for (const FRecordset&& Type : Types)
		{
			Names.insert("stock.picking.batch of " + std::to_string(Type.Id()));
		}
		for (const std::string& Name : Names)
		{
			Types.Env().LockKey(Name);
		}
	}

	// The batches of these operation types that have not started, kept by id together with those of `Follow`.
	std::vector<FOpenBatch> KeepOpenBatches(const FRecordset& Types, const FRecordset& Follow)
	{
		const FRecordset Found = Base::Search(Types.Env()["stock.picking.batch"], FDomain{{.Field = "picking_type_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Types)}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}});
		(Found | Follow).LockForChange();
		std::map<st_id, FOpenBatch> ById; // the oldest is filled first
		for (const FRecordset&& Batch : Found.Exists())
		{
			// As it is once kept: one started or called off meanwhile takes nobody.
			const std::optional<FOpenBatch> One = StateOf(Batch) == "draft" ? AsOpenBatch(Batch) : std::nullopt;
			if (One)
			{
				ById.emplace(One->Id, *One);
			}
		}
		std::vector<FOpenBatch> Open;
		std::ranges::copy(ById | std::views::values, std::back_inserter(Open));
		return Open;
	}
	st_id NewBatchFor(const FRecordset& Transfer)
	{
		return Base::Create(Transfer.Env()["stock.picking.batch"], Transfer.Env().Vals({{"picking_type_id", Transfer.Get("picking_type_id")}})).Id();
	}
	// Refuses transfers that cannot be one batch together.
	void RequireOneRound(const FRecordset& Transfers)
	{
		const std::vector<st_id> Types = Transfers.Mapped("picking_type_id").Ids();
		const std::vector<st_id> Companies = Transfers.Mapped("company_id").Ids();
		if (Types.size() != 1 || Companies.size() != 1 || Unfinished(Transfers).Ids().size() != Transfers.Ids().size() || !Transfers.Mapped("batch_id").IsEmpty())
		{
			throw FError(LOCTEXT("NotOneBatch", "Choose open transfers of one operation type that are in no batch yet."));
		}
	}
} // namespace

namespace StockEngine
{
	bool SaysHowToBatch(const FRecordset& OperationType)
	{
		return OperationType.Get("batch_max_lines").AsInt() > 0 || OperationType.Get("batch_max_pickings").AsInt() > 0 || OperationType.Get("batch_max_weight").AsFloat() > 0 || OperationType.Get("batch_group_by_partner").AsBool() || OperationType.Get("batch_group_by_destination").AsBool() || OperationType.Get("batch_group_by_src_loc").AsBool() || OperationType.Get("batch_group_by_dest_loc").AsBool();
	}

	FBatching PutInBatches(const FRecordset& Transfers, const FRecordset& Follow)
	{
		// access: the engine's own, for transfers a user's step made ready or a button asked for (RequireSeen, CheckAccess)
		const FRecordset System = Transfers.Sudo();
		std::set<st_id> Batches;
		std::vector<st_id> TooLarge;
		const FRecordset Types = System.Mapped("picking_type_id").Filtered(&SaysHowToBatch);
		KeepTypeNames(Types);
		std::vector<FOpenBatch> Open = KeepOpenBatches(Types, Follow.Sudo());
		for (const FRecordset&& Transfer : Base::Search(System, FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(System)}, {.Field = "picking_type_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Types)}}.OrderBy("priority desc, scheduled_date, id")))
		{
			const FRecordset Type = Transfer.Related("picking_type_id");
			const FLoad Load = LoadOf(Transfer);
			if (!IsWithinLimits(Load, Type))
			{
				TooLarge.push_back(Transfer.Id());
				continue;
			}
			const std::string Group = GroupOf(Transfer, Type);
			auto Found = std::ranges::find_if(Open, [&](const FOpenBatch& Batch)
			{
				FLoad Together = Batch.Load;
				Together.Add(Load);
				return Batch.Group == Group && IsWithinLimits(Together, Type);
			});
			if (Found == Open.end())
			{
				Open.push_back({.Id = NewBatchFor(Transfer), .Group = Group});
				Found = std::prev(Open.end());
			}
			Found->Load.Add(Load);
			Found->Joining.push_back(Transfer.Id());
		}
		for (const FOpenBatch& Batch : Open)
		{
			if (!Batch.Joining.empty())
			{
				WriteForBatches(System.Browse(Batch.Joining), System.Env().Vals({{"batch_id", FValue::Ref(Batch.Id)}, {"batch_slot", FValue()}}));
				GiveSlots(System.Env()["stock.picking.batch"].Browse({Batch.Id}));
				Batches.insert(Batch.Id);
			}
		}
		return {.Batches = std::move(Batches), .TooLarge = std::move(TooLarge)};
	}
} // namespace StockEngine

void FStockPickingTypeOfBatches::ComputeSaysHowToBatch_Implementation()
{
	for (const FStockPickingTypeOfBatches& Type : *this)
	{
		Type.Set("says_how_to_batch", StockEngine::SaysHowToBatch(Type));
	}
}

void FStockPickingTypeOfBatches::CheckAutoBatch_Implementation()
{
	for (const FRecordset& Type : *this)
	{
		if (Type.Get("auto_batch").AsBool() && !StockEngine::SaysHowToBatch(Type))
		{
			throw FError(LOCTEXT("AutoBatchHow", "Automatic batches need a limit or a grouping: without either, every transfer would go in one batch."));
		}
	}
}

// The button of an operation type: its ready transfers that are in no batch are batched now, as automatic batches would.
std::string FStockPickingTypeOfBatches::ActionMakeBatches_Implementation()
{
	RequireSeen(*this);
	Env()["stock.picking.batch"].CheckAccess(EPerm::Create);
	for (const FRecordset& Type : *this)
	{
		if (!StockEngine::SaysHowToBatch(Type))
		{
			throw FError(LOCTEXT("BatchHow", "Say on the operation type how transfers are put together: give it a limit or a grouping."));
		}
	}
	std::string Words;
	InBatchedStep(Env(), [&]
	{
		const FDomain Waiting = FDomain{{.Field = "picking_type_id", .OperatorCode = ST_IN, .Value = FValue::Ids(*this)}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "assigned"}, {.Field = "batch_id", .OperatorCode = ST_EQ, .Value = FValue()}};
		const FRecordset Found = Base::Search(Env()["stock.picking"], Waiting); // as the user: those they see
		Found.CheckAccess(EPerm::Write);
		Found.Sudo().LockForChange();
		// Of two who press at once, the second leaves alone what the first batched.
		const FRecordset Ready = Base::Search(Env().Sudo()["stock.picking"], FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Found)}} && Waiting);
		if (Ready.IsEmpty())
		{
			throw FError(LOCTEXT("NothingToBatch", "No transfer of this operation type is ready and in no batch."));
		}
		const FBatching Made = PutInBatches(Ready, Env()["stock.picking.batch"].Browse(std::vector<st_id>{}));
		NoteForBatches(Env(), {.Batches = Made.Batches});
		Words = FLocText::Format(LOCTEXT("BatchesMade", "Transfers put in batches: {0}. Batches: {1}."), std::to_string(Ready.Ids().size() - Made.TooLarge.size()), std::to_string(Made.Batches.size()));
		if (!Made.TooLarge.empty())
		{
			Words += " " + FLocText::Format(LOCTEXT("BatchTooLarge", "Beyond the limits even alone, and left out: {0}."), std::to_string(Made.TooLarge.size()));
		}
	});
	return Words;
}

// The person's own choice: the operation type's limits and grouping are for batches made by themselves.
std::string FStockPickingInBatch::ActionPutInBatch_Implementation()
{
	RequireSeen(*this);
	CheckAccess(EPerm::Write);
	std::string Words;
	InBatchedStep(Env(), [&]
	{
		Sudo().LockForChange();
		RequireOneRound(Sudo());
		const FRecordset Batch = Base::Create(Env()["stock.picking.batch"], Env().Vals({{"picking_type_id", FValue::Ref(Sudo().Mapped("picking_type_id").Id())}}));
		WriteForBatches(*this, Env().Vals({{"batch_id", FValue::Ref(Batch.Id())}, {"batch_slot", FValue()}}));
		GiveSlots(Batch);
		NoteForBatches(Env(), {.Batches = IdSet(Batch)});
		Words = FLocText::Format(LOCTEXT("BatchMade", "{0} is made, with {1} transfers."), std::string(Base::DisplayName(Batch)), std::to_string(Ids().size()));
	});
	return Words;
}

#undef LOCTEXT_NAMESPACE
