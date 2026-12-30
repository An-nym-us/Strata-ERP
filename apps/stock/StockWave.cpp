// Putting chosen lines on a wave (StockWave.h): the transfers they are of go whole or are parted, then join the round as
// any transfer joins a batch (StockBatch.cpp).
#include "StockWave.h"
#include "StockBatch.h"
#include "StockChain.h"
#include "StockEngineParts.h"
#include "StockPackageParts.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <array>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	constexpr auto WaveLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"line_ids", "stock.move.line"}, {"wave_id", "stock.picking.batch"}, {"user_id", "res.users"}});

	// Goods held back for open transfers of one operation type, and so of one company: anything else is on no round together.
	void RequireOneWave(const FRecordset& Lines)
	{
		const FRecordset Read = Lines.Sudo();
		const FRecordset Ready = WithGoods(Unfinished(Read)).Filtered([](const FRecordset& Line)
		{ return StateOf(Line) != "draft" && !Line.Get("picking_id").IsNull(); });
		if (Ready.IsEmpty() || Ready.Num() != Read.Num())
		{
			throw FError(LOCTEXT("WaveOfHeld", "Only goods held back for a transfer that is confirmed and not done yet go on a wave."));
		}
		if (Read.Mapped("picking_id.picking_type_id").Num() != 1)
		{
			throw FError(LOCTEXT("WaveOfOneType", "The goods of a wave are all of one operation type."));
		}
	}

} // namespace

FRecordset StockEngine::GoingFor(const FRecordset& Transfer, const FRecordset& Lines)
{
	const FRecordset Open = Unfinished(AllLinked(Transfer, "move_ids"));
	std::vector<std::pair<FRecordset, FRecordset>> Taken; // the moves something goes of, with those lines
	bool bAll = true;
	for (const FRecordset&& Move : Open)
	{
		const FRecordset Held = WithGoods(AllLinked(Move, "move_line_ids"));
		const FRecordset Going = Held & Lines;
		bAll = bAll && !Going.IsEmpty() && Going.Num() == Held.Num();
		if (!Going.IsEmpty())
		{
			Taken.emplace_back(Move, Going);
		}
	}
	if (bAll)
	{
		return Transfer;
	}
	const FEnv Env = Transfer.Env();
	const FRecordset Part = AnotherLike(Transfer, Env.Vals({}));
	FRecordset Parted = Env["stock.move"];
	for (const auto& [Move, Going] : Taken)
	{
		// A move all of whose goods go, goes with what is missing of it.
		const bool bWhole = Going.Num() == WithGoods(AllLinked(Move, "move_line_ids")).Num();
		Parted = Parted | (bWhole ? Move : SplitLinesOff(Move, Going, Env.Vals({}), true));
	}
	Base::Write(Parted, Env.Vals({{"picking_id", FValue::Ref(Part.Id())}}));
	FollowLines(Open | Parted);
	FollowMoves(Transfer | Part);
	return Part;
}

namespace
{

	// Puts the lines on the wave, or on a new one for this person when there is none yet. Gives the wave.
	FRecordset PutOnWave(const FRecordset& Lines, const FRecordset& Chosen, const FValue& Person)
	{
		const FEnv Env = Lines.Env();
		RequirePlacesSeen(Lines);
		const FRecordset Transfers = AllLinked(Lines, "picking_id");
		RequireMayChangeTransfers(Transfers);
		RequireSeen(Chosen);
		Env["stock.picking.batch"].CheckAccess(Chosen.IsEmpty() ? EPerm::Create : EPerm::Write);
		FRecordset Wave = Chosen;
		InBatchedStep(Env, [&]
		{
			LockTransfersThenMoves(WithWhatTheyRead(AllLinked(Transfers, "move_ids")));
			Lines.Sudo().LockForChange(); // read again as they are now
			RequireOneWave(Lines.Exists());
			const FRecordset Coming = Transfers.Filtered([&](const FRecordset& Transfer)
			{ return Chosen.IsEmpty() || IdIn(Transfer, "batch_id") != Chosen.Id(); });
			if (Coming.IsEmpty())
			{
				throw FError(LOCTEXT("OnThisWave", "These goods are on this wave already."));
			}
			if (Chosen.IsEmpty())
			{
				Wave = Base::Create(Chosen, Env.Vals({{"picking_type_id", FValue::Ref(IdIn(Coming[0], "picking_type_id"))}, {"user_id", Person}, {"is_wave", true}}));
			}
			FRecordset Going = Coming.Browse(std::vector<st_id>{});
			for (const FRecordset&& Transfer : Coming)
			{
				Going = Going | GoingFor(Transfer, Lines);
			}
			Base::Write(Going, Env.Vals({{"batch_id", FValue::Ref(Wave.Id())}}));
		});
		return Wave;
	}
} // namespace

FVals FWaveLine::ActionOpenWave_Implementation()
{
	RequirePlacesSeen(*this);
	RequireMayChangeTransfers(AllLinked(*this, "picking_id"));
	RequireOneWave(*this);
	const FRecordset Question = Base::Create(Env()["stock.add.to.wave"], Env().Vals({{"line_ids", FValue::Ids(*this)}}));
	return Env().Vals({{"type", "ir.actions.act_window"}, {"name", LOCTEXT("WaveWindow", "Add to Wave").ToString()}, {"res_model", "stock.add.to.wave"}, {"view_mode", "form"}, {"target", "new"}, {"res_id", FValue::Ref(Question.Id())}});
}

void FStockAddToWave::ComputeChosen_Implementation()
{
	for (const FStockAddToWave& Question : *this)
	{
		const FRecordset Lines = Question.Related("line_ids").Seen();
		const FRecordset Types = Lines.Mapped("picking_id").Seen().Mapped("picking_type_id").Seen();
		Question.Set("chosen_ids", FValue::Ids(Lines));
		Question.Set("picking_type_id", Types.IsEmpty() ? FValue() : FValue::Ref(Types.Ids().front()));
	}
}

FRecordset FStockAddToWave::CheckOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, WaveLinks);
	return Super(Vals);
}

bool FStockAddToWave::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RequireGivenSeen(Env(), Vals, WaveLinks);
	return Super(Vals);
}

FVals FStockAddToWave::ActionAdd_Implementation()
{
	EnsureOne();
	RequireSeen(*this);
	const FRecordset Wave = PutOnWave(AllLinked(*this, "line_ids"), AllLinked(*this, "wave_id"), Get("user_id"));
	return Env().Vals({{"type", "ir.actions.act_window"}, {"res_model", "stock.picking.batch"}, {"view_mode", "form"}, {"res_id", FValue::Ref(Wave.Id())}});
}

#undef LOCTEXT_NAMESPACE
