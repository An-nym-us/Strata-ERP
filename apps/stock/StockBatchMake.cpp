// Which transfers go together on one pick round: by the limits and the grouping of their operation type, for transfers
// that batch by themselves as they become ready, and for the buttons.
#include "StockBatch.h"
#include "StockEngineParts.h"
#include "StockPackageParts.h"
#include "Strata/Base.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <map>
#include <optional>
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
		if (Batch.Get("is_wave").AsBool())
		{
			return std::nullopt;
		}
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

	// The batches of these operation types that have not started, kept by id together with those of `Follow`; the oldest first,
	// which is filled first.
	FRecordset KeepOpenBatches(const FRecordset& Types, const FRecordset& Follow)
	{
		const FRecordset Found = Base::Search(Types.Env()["stock.picking.batch"], FDomain{{.Field = "picking_type_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Types)}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}});
		(Found | Follow).LockForChange();
		// As they are once kept: one started or called off meanwhile takes nobody.
		const std::set<st_id> Open = IdSet(Found.Exists().Filtered([](const FRecordset& Batch)
		{ return StateOf(Batch) == "draft"; }));
		return Found.Browse(std::vector<st_id>(Open.begin(), Open.end()));
	}
	// The transfers join the batch, each in a slot of its own.
	void PutIn(const FRecordset& Transfers, st_id Batch, FBatching& Out)
	{
		if (!Transfers.IsEmpty())
		{
			const FEnv Env = Transfers.Env();
			WriteForBatches(Transfers, Env.Vals({{"batch_id", FValue::Ref(Batch)}, {"batch_slot", FValue()}}));
			GiveSlots(Env["stock.picking.batch"].Browse({Batch}));
			Out.Batches.insert(Batch);
		}
	}
	st_id NewBatchFor(const FRecordset& Transfer)
	{
		return Base::Create(Transfer.Env()["stock.picking.batch"], Transfer.Env().Vals({{"picking_type_id", Transfer.Get("picking_type_id")}})).Id();
	}
	// Puts the transfers, by their importance and day, whole in the batches that fit, or in new ones.
	void FillBatches(const FRecordset& Transfers, const FRecordset& NotStarted, FBatching& Out)
	{
		std::vector<FOpenBatch> Open;
		for (const FRecordset&& Batch : NotStarted)
		{
			if (const std::optional<FOpenBatch> One = AsOpenBatch(Batch); One)
			{
				Open.push_back(*One);
			}
		}
		for (const FRecordset&& Transfer : Transfers)
		{
			const FRecordset Type = Transfer.Related("picking_type_id");
			const FLoad Load = LoadOf(Transfer);
			if (!IsWithinLimits(Load, Type))
			{
				Out.TooLarge.push_back(Transfer.Id());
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
			PutIn(Transfers.Browse(Batch.Joining), Batch.Id, Out);
		}
	}

	// ---- waves made by themselves ----

	bool MakesWaves(const FRecordset& Type)
	{
		return std::ranges::any_of(std::to_array<std::string_view>({"wave_group_by_product", "wave_group_by_category", "wave_group_by_location", "wave_group_by_date"}), [&](std::string_view Switch)
		{ return Type.Get(Switch).AsBool(); });
	}
	// The place the line's goods are picked with: the nearest one chosen for waves, at or above where they lie; none when there
	// is no such place.
	FRecordset WavePlaceOf(const FRecordset& Line, const FRecordset& Type)
	{
		const FRecordset Chosen = Type.Related("wave_location_ids");
		FRecordset Place = Line.Related("location_id");
		while (!Place.IsEmpty() && !Chosen.Contains(Place.Id()))
		{
			Place = Place.Related("location_id");
		}
		return Place;
	}
	// What lines of one operation type must share to be on one wave, and how it is called; none for a line that is on none.
	struct FWaveGroup
	{
		std::string Key{}, Words{};
	};
	std::optional<FWaveGroup> WaveGroupOf(const FRecordset& Line, const FRecordset& Type)
	{
		const FRecordset Transfer = Line.Related("picking_id");
		const FRecordset Product = Line.Related("product_id");
		FWaveGroup Group{.Key = GroupOf(Transfer, Type)};
		const auto Add = [&](std::string_view Shared, std::string_view Words)
		{
			Group.Key.append(" / ").append(Shared);
			Group.Words.append(Group.Words.empty() ? "" : ", ").append(Words);
		};
		if (Type.Get("wave_group_by_product").AsBool())
		{
			Add(std::to_string(Product.Id()), Product.Get("name").AsStr());
		}
		if (Type.Get("wave_group_by_category").AsBool())
		{
			const FRecordset Category = Product.Related("categ_id");
			if (!Type.Related("wave_category_ids").Contains(Category.Id()))
			{
				return std::nullopt;
			}
			Add(std::to_string(Category.Id()), Category.Get("complete_name").AsStr());
		}
		if (Type.Get("wave_group_by_location").AsBool())
		{
			const FRecordset Place = WavePlaceOf(Line, Type);
			if (Place.IsEmpty())
			{
				return std::nullopt;
			}
			Add(std::to_string(Place.Id()), Place.Get("complete_name").AsStr());
		}
		if (Type.Get("wave_group_by_date").AsBool())
		{
			const FDateValue Day = Transfer.Get("scheduled_date").AsDatetime().Date();
			const int64_t SinceMonday = (((Day - FDateValue::Of(1970, 1, 5)) % 7) + 7) % 7;
			const bool bWeek = Type.Get("wave_date_granularity").AsStr() == "week";
			const std::string Said = (bWeek ? Day + -SinceMonday : Day).ToString();
			Add(Said, bWeek ? FLocText::Format(LOCTEXT("WaveWeek", "week of {0}"), Said) : Said);
		}
		return Group;
	}

	// A wave lines may still join. A move or transfer on it already is not counted again when another line of it comes.
	struct FOpenWave
	{
		st_id Id = 0;
		std::string Group{};
		std::set<st_id> Moves{}, Transfers{};
		double Weight = 0;
		std::map<st_id, std::vector<st_id>> Joining{}; // lines, by their transfer

		explicit FOpenWave(st_id InId, std::string InGroup = {})
			: Id(InId), Group(std::move(InGroup))
		{
		}
		FOpenWave(const FOpenWave&) = default;
		FOpenWave& operator=(const FOpenWave&) = delete;
		FOpenWave(FOpenWave&&) noexcept(false) = default; // as FBatching
		FOpenWave& operator=(FOpenWave&&) = delete;
		~FOpenWave() = default;

		void Take(const FRecordset& Line)
		{
			Moves.insert(IdIn(Line, "move_id"));
			Transfers.insert(IdIn(Line, "picking_id"));
			Weight += WeightOf(Line);
		}
		[[nodiscard]] bool HasRoomFor(const FRecordset& Line, const FRecordset& Type) const
		{
			const FLoad Together{.Lines = NumberAs<int64_t>(Moves.size()) + (Moves.contains(IdIn(Line, "move_id")) ? 0 : 1), .Transfers = NumberAs<int64_t>(Transfers.size()) + (Transfers.contains(IdIn(Line, "picking_id")) ? 0 : 1), .Weight = Weight + WeightOf(Line)};
			return IsWithinLimits(Together, Type);
		}
		static double WeightOf(const FRecordset& Line)
		{
			return Line.Get("quantity_product_uom").AsFloat() * Line.Related("product_id").Get("weight").AsFloat();
		}
	};
	// The wave as one that others may join; none when it is empty or its lines, chosen by hand, do not share what the
	// operation type groups by.
	std::optional<FOpenWave> AsOpenWave(const FRecordset& Wave)
	{
		if (!Wave.Get("is_wave").AsBool())
		{
			return std::nullopt;
		}
		FOpenWave Open(Wave.Id());
		const FRecordset Type = Wave.Related("picking_type_id");
		for (const FRecordset&& Line : WithGoods(Unfinished(TransfersOf(Wave)).Mapped("move_line_ids")))
		{
			const std::optional<FWaveGroup> Group = WaveGroupOf(Line, Type);
			if (!Group || (!Open.Group.empty() && Open.Group != Group->Key))
			{
				return std::nullopt;
			}
			Open.Group = Group->Key;
			Open.Take(Line);
		}
		return Open.Group.empty() ? std::nullopt : std::make_optional(Open);
	}
	// Puts the lines of the transfers on the waves that fit, or on new ones. A transfer whose lines go apart is parted.
	// review: moves of a ready transfer that this step did not touch are kept only here, after the names and rows of batches:
	// against the order at the top of StockBatch.cpp; PostgreSQL ends a circle by refusing one of the two, who is run again
	void FillWaves(const FRecordset& Transfers, const FRecordset& NotStarted, FBatching& Out)
	{
		if (Transfers.IsEmpty())
		{
			return;
		}
		std::vector<FOpenWave> Open;
		for (const FRecordset&& Wave : NotStarted)
		{
			if (const std::optional<FOpenWave> One = AsOpenWave(Wave); One)
			{
				Open.push_back(*One);
			}
		}
		const FEnv Env = Transfers.Env();
		for (const FRecordset&& Transfer : Transfers)
		{
			const FRecordset Type = Transfer.Related("picking_type_id");
			for (const FRecordset&& Line : WithGoods(Transfer.Related("move_line_ids")))
			{
				const std::optional<FWaveGroup> Group = WaveGroupOf(Line, Type);
				if (!Group)
				{
					continue;
				}
				if (!FOpenWave(0).HasRoomFor(Line, Type))
				{
					Out.TooLarge.push_back(Transfer.Id());
					continue;
				}
				auto Found = std::ranges::find_if(Open, [&](const FOpenWave& Wave)
				{ return Wave.Group == Group->Key && Wave.HasRoomFor(Line, Type); });
				if (Found == Open.end())
				{
					const FRecordset Made = Base::Create(Env["stock.picking.batch"], Env.Vals({{"picking_type_id", FValue::Ref(Type.Id())}, {"is_wave", true}, {"note", Env.Hold(std::string_view(Group->Words))}}));
					Open.emplace_back(Made.Id(), Group->Key);
					Found = std::prev(Open.end());
				}
				Found->Take(Line);
				Found->Joining[Transfer.Id()].push_back(Line.Id());
			}
		}
		for (const FOpenWave& Wave : Open)
		{
			FRecordset Going = Transfers.Browse(std::vector<st_id>{});
			for (const auto& [Transfer, Lines] : Wave.Joining)
			{
				Going = Going | GoingFor(Transfers.Browse({Transfer}), Env["stock.move.line"].Browse(Lines));
			}
			PutIn(Going, Wave.Id, Out);
		}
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
		return OperationType.Get("batch_max_lines").AsInt() > 0 || OperationType.Get("batch_max_pickings").AsInt() > 0 || OperationType.Get("batch_max_weight").AsFloat() > 0 || MakesWaves(OperationType) || OperationType.Get("batch_group_by_partner").AsBool() || OperationType.Get("batch_group_by_destination").AsBool() || OperationType.Get("batch_group_by_src_loc").AsBool() || OperationType.Get("batch_group_by_dest_loc").AsBool();
	}

	FBatching PutInBatches(const FRecordset& Transfers, const FRecordset& Follow)
	{
		// access: the engine's own, for transfers a user's step made ready or a button asked for (RequireSeen, CheckAccess)
		const FRecordset System = Transfers.Sudo();
		FBatching Out;
		const FRecordset Types = System.Mapped("picking_type_id").Filtered(&SaysHowToBatch);
		KeepTypeNames(Types);
		const FRecordset NotStarted = KeepOpenBatches(Types, Follow.Sudo());
		const FRecordset InOrder = Base::Search(System, FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(System)}, {.Field = "picking_type_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Types)}}.OrderBy("priority desc, scheduled_date, id"));
		const FRecordset InWaves = InOrder.Filtered([](const FRecordset& Transfer)
		{ return MakesWaves(Transfer.Related("picking_type_id")); });
		FillBatches(InOrder - InWaves, NotStarted, Out);
		FillWaves(InWaves, NotStarted, Out);
		return Out;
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
		if (Type.Get("wave_group_by_category").AsBool() && Type.Related("wave_category_ids").IsEmpty())
		{
			throw FError(LOCTEXT("WaveCategories", "Choose the product categories that are picked in waves."));
		}
		if (Type.Get("wave_group_by_location").AsBool() && Type.Related("wave_location_ids").IsEmpty())
		{
			throw FError(LOCTEXT("WavePlaces", "Choose the locations that are picked in waves."));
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
		LockTransfersThenMoves(WithWhatTheyRead(Found.Sudo().Mapped("move_ids"))); // a wave parts them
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
