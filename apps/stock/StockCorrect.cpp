// Correcting a done transfer: what it moved in all, what it should have moved, and the done moves both ways that make up
// the difference.
#include "StockCorrect.h"
#include "StockBrought.h"
#include "StockChain.h"
#include "StockCompany.h"
#include "StockCountParts.h"
#include "StockDocumentParts.h"
#include "StockLoose.h"
#include "StockPackageParts.h"
#include "StockReturn.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockEngineParts.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;
using namespace StockCounting;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	constexpr auto CorrectionLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"picking_id", "stock.picking"}, {"line_ids", "stock.correction.line"}});
	constexpr auto CorrectionLineLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"correction_id", "stock.correction"}, {"move_id", "stock.move"}, {"product_id", "product.product"}, {"lot_id", "stock.lot"}, {"package_id", "stock.package"}, {"result_package_id", "stock.package"}, {"owner_id", "res.partner"}, {"location_id", "stock.location"}, {"location_dest_id", "stock.location"}});

	// Goods a transfer moved: by which of its moves (none: goods it did not name, added by a correction), what they are and
	// where they came from, and where they went.
	struct FMovedKey
	{
		st_id Move = 0;
		FQuantKey From;
		st_id To = 0, ToPackage = 0;
		auto operator<=>(const FMovedKey&) const = default;
	};
	// The transfer's own move a done move's goods count as: itself, or the one it corrects.
	st_id CountsAs(const FRecordset& Move, const FRecordset& Transfer)
	{
		return IdIn(Move, "picking_id") == Transfer.Id() ? Move.Id() : IdIn(Move, "corrected_move_id");
	}
	FMovedKey KeyOfDone(const FRecordset& Line, st_id CountedAs)
	{
		return {.Move = CountedAs, .From = KeyOfLine(Line, false), .To = IdIn(Line, "location_dest_id"), .ToPackage = IdIn(Line, "result_package_id")};
	}
	// A line of goods taken back, as the line that brought them.
	FMovedKey KeyOfTakenBack(const FRecordset& Line, st_id CountedAs)
	{
		return {.Move = CountedAs, .From = {.Product = IdIn(Line, "product_id"), .Location = IdIn(Line, "location_dest_id"), .Lot = IdIn(Line, "lot_id"), .Package = IdIn(Line, "result_package_id"), .Owner = IdIn(Line, "owner_id")}, .To = IdIn(Line, "location_id"), .ToPackage = IdIn(Line, "package_id")};
	}
	FMovedKey KeyOfCorrected(const FRecordset& Line)
	{
		return {.Move = IdIn(Line, "move_id"), .From = KeyOfQuant(Line), .To = IdIn(Line, "location_dest_id"), .ToPackage = IdIn(Line, "result_package_id")};
	}

	// What a transfer moved in all, with the corrections made of it, in the products' units. Its returns are not counted:
	// they are transfers of their own.
	std::map<FMovedKey, double> MovedInAll(const FRecordset& Transfer)
	{
		// access: the caller asked the user for the transfer and each of its moves (RequirePlacesSeen)
		const FRecordset Own = DoneMovesOf(Transfer).Sudo();
		const FRecordset TakenBack = Base::Search(Own, FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}, {.Field = "correction_id.picking_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Transfer.Id())}, {.Field = "origin_returned_move_id", .OperatorCode = ST_NE, .Value = FValue()}});
		std::map<FMovedKey, double> Moved;
		for (const FRecordset&& Move : Own)
		{
			for (const FRecordset&& Line : Move.Related("move_line_ids"))
			{
				Moved[KeyOfDone(Line, CountsAs(Move, Transfer))] += Line.Get("quantity_product_uom").AsFloat();
			}
		}
		for (const FRecordset&& Move : TakenBack)
		{
			for (const FRecordset&& Line : Move.Related("move_line_ids"))
			{
				Moved[KeyOfTakenBack(Line, CountsAs(Move, Transfer))] -= Line.Get("quantity_product_uom").AsFloat();
			}
		}
		return Moved;
	}

	// A line for everything the transfer moved, saying so.
	std::vector<FVals> LinesOf(const FRecordset& Correction, const FRecordset& Transfer)
	{
		std::vector<FVals> Lines;
		for (const auto& [Key, Amount] : MovedInAll(Transfer))
		{
			const double Quantity = RoundTo(Amount, QuantityStep);
			if (!IsAboutZero(Quantity))
			{
				Lines.push_back(Correction.Env().Vals({{"correction_id", FValue::Ref(Correction.Id())}, {"move_id", LinkOrNone(Key.Move)}, {"product_id", FValue::Ref(Key.From.Product)}, {"lot_id", LinkOrNone(Key.From.Lot)}, {"package_id", LinkOrNone(Key.From.Package)}, {"result_package_id", LinkOrNone(Key.ToPackage)}, {"owner_id", LinkOrNone(Key.From.Owner)}, {"location_id", FValue::Ref(Key.From.Location)}, {"location_dest_id", FValue::Ref(Key.To)}, {"quantity_done", FValue(Quantity)}, {"quantity", FValue(Quantity)}}));
			}
		}
		return Lines;
	}

	void RefuseWhatCorrectingSets(const FEnv& Env, const FVals& Vals, std::initializer_list<std::string_view> Fields)
	{
		for (const std::string_view Field : Fields)
		{
			if (Vals.Has(Field) && !Env.IsSudo())
			{
				throw FError(LOCTEXT("SetByCorrection", "What a transfer did, and the number, status and moves of its corrections, are not typed in: the correction sets them."));
			}
		}
	}
	// Keeps the corrections and refuses when one is done: a correction is corrected by another.
	void RequireOpenCorrections(const FRecordset& Corrections)
	{
		RequireSeen(Corrections);
		Corrections.Sudo().LockForChange();
		if (!Corrections.Sudo().Filtered([](const FRecordset& One)
		{ return StateOf(One) == "done"; })
		         .IsEmpty())
		{
			throw FError(LOCTEXT("CorrectionIsDone", "A correction that is done is not changed or deleted: make another one."));
		}
	}

	// The goods of a line as a move: the way the transfer went, or back.
	FGoodsMoved GoodsOf(const FRecordset& Line, double Quantity, st_id SendsBack)
	{
		const FRecordset Correction = Line.Related("correction_id");
		const FMovedKey Key = KeyOfCorrected(Line);
		FGoodsMoved Goods;
		Goods.From = Key.From;
		Goods.To = Key.To;
		Goods.ToPackage = Key.ToPackage;
		if (SendsBack != 0)
		{
			std::swap(Goods.From.Location, Goods.To);
			std::swap(Goods.From.Package, Goods.ToPackage);
		}
		Goods.Unit = Line.Related("product_id").Related("uom_id").Id();
		Goods.Company = IdIn(Correction, "company_id");
		Goods.Quantity = Quantity;
		Goods.Reference = Correction.Get("name").AsStr();
		Goods.Origin = Correction.Related("picking_id").Get("name").AsStr();
		Goods.OriginModel = "stock.correction";
		Goods.OriginId = Correction.Id();
		Goods.Correction = Correction.Id();
		Goods.Corrects = Key.Move;
		Goods.SendsBack = SendsBack;
		return Goods;
	}
	// Takes back what a line says too much was moved, from the done moves that brought it, each up to what was not returned.
	void AddTakenBack(const FRecordset& Line, double TooMuch, const FRecordset& Transfer, const FRecordset& DoneMoves, FStillReturnable& Still, std::vector<FGoodsMoved>& Goods)
	{
		double Missing = TooMuch;
		for (const FRecordset&& Move : DoneMoves.Sudo())
		{
			const FBroughtKey Key{.Move = Move.Id(), .Lot = IdIn(Line, "lot_id"), .Package = IdIn(Line, "result_package_id"), .Owner = IdIn(Line, "owner_id")};
			const double Part = std::min(Missing, Still.Of(Key));
			if (CountsAs(Move, Transfer) == IdIn(Line, "move_id") && IdIn(Move, "product_id") == IdIn(Line, "product_id") && !IsAboutZero(Part))
			{
				Still.Take(Key, Part);
				Goods.push_back(GoodsOf(Line, Part, Move.Id()));
				Missing -= Part;
			}
		}
		if (!IsAboutZero(Missing))
		{
			throw FError(FLocText::Format(LOCTEXT("CorrectReturned", "{0} cannot be corrected to so little: a part of it was returned, and stays returned."), NameForUser(Line.Env(), Line.Related("product_id"))));
		}
	}
	// A line is of the transfer: of one of its own moves, for that move's product, or of none.
	void RequireOfTransfer(const FRecordset& Line, const FRecordset& Transfer)
	{
		const FRecordset Move = Line.Sudo().Related("move_id");
		if (!Move.IsEmpty() && (IdIn(Move, "picking_id") != Transfer.Id() || IdIn(Move, "product_id") != IdIn(Line, "product_id")))
		{
			throw FError(LOCTEXT("CorrectOthers", "Only what this transfer moved can be corrected here."));
		}
		RequireLotOfProduct(Line);
	}
	// The moves a correction needs, once the transfer is kept: of each line, the difference between what was moved, read
	// anew, and what should have been.
	std::vector<FGoodsMoved> DifferencesOf(const FRecordset& Correction, const FRecordset& Transfer)
	{
		const FRecordset DoneMoves = DoneMovesOf(Transfer);
		const std::map<FMovedKey, double> Moved = MovedInAll(Transfer);
		FStillReturnable Still(DoneMoves);
		std::set<FMovedKey> Listed;
		std::vector<FGoodsMoved> Goods;
		for (const FRecordset&& Line : Correction.Related("line_ids"))
		{
			RequireOfTransfer(Line, Transfer);
			const FMovedKey Key = KeyOfCorrected(Line);
			const auto Found = Moved.find(Key);
			const double Was = Found == Moved.end() ? 0 : RoundTo(Found->second, QuantityStep);
			if (!Listed.insert(Key).second)
			{
				throw FError(FLocText::Format(LOCTEXT("CorrectTwice", "{0} is listed twice, from and to the same place: write one quantity for it."), NameForUser(Line.Env(), Line.Related("product_id"))));
			}
			if (Line.Get("quantity_done").AsFloat() > 0 && !IsAboutZero(Was - Line.Get("quantity_done").AsFloat()))
			{
				throw FError(LOCTEXT("CorrectedMeanwhile", "This transfer was corrected since this correction was begun: delete it and begin again."));
			}
			const double Difference = RoundTo(Line.Get("quantity").AsFloat() - Was, QuantityStep);
			if (IsAboutZero(Difference))
			{
				continue;
			}
			if (Difference < 0)
			{
				AddTakenBack(Line, -Difference, Transfer, DoneMoves, Still, Goods);
				continue;
			}
			Goods.push_back(GoodsOf(Line, Difference, 0));
		}
		if (Goods.empty())
		{
			throw FError(LOCTEXT("NothingToCorrect", "Nothing is different from what was done: change a quantity, or add what was moved besides."));
		}
		return Goods;
	}
	// The correction's moves, made one by one: the moves after the one corrected give way for each before it takes hold of
	// its goods, or it is refused, so that it never takes what another order's moves hold. Goods added where they wait for
	// their order go to the open moves after the one corrected; elsewhere a rule takes them on, as it does what arrives.
	// What the others are to take on then is settled once the moves are done (ActionDone).
	// The quants of all of them are kept already.
	// access: the moves after are the company's own chain, changed as the system once the user was asked for what they correct
	FRecordset MakeCorrectingMoves(const FEnv& Env, const std::vector<FGoodsMoved>& Goods)
	{
		const FRecordset Moves = Env.Sudo()["stock.move"];
		FRecordset All = Env["stock.move"];
		for (const FGoodsMoved& One : Goods)
		{
			if (One.SendsBack != 0)
			{
				GiveWay(Moves.Browse({One.SendsBack}), One.From, One.Quantity);
			}
			const FRecordset Made = MakeMovesOfGoods(Env, {One});
			if ((One.SendsBack == 0) && (One.Corrects != 0) && Env.Sudo()["stock.location"].Browse({One.To}).Get("chain_only").AsBool())
			{
				Base::Write(Made.Sudo(), Env.Vals({{"move_dest_ids", FValue::Ids(Unfinished(OnwardFrom(Moves.Browse({One.Corrects}))))}}));
			}
			All = All | Made;
		}
		return All;
	}
	// What the goods change in stock where they are taken from and where they go, by goods as people are shown them.
	void AddChange(FOnHand& Changes, bool bPackages, const FQuantKey& From, st_id To, st_id ToPackage, double Quantity)
	{
		Changes[AsShown(From, bPackages)] -= Quantity;
		Changes[AsShown(KeyWhereItGoes(From, To, ToPackage), bPackages)] += Quantity;
	}
	// The same of a correction's lines, as far as they are filled in: by what they said was done when it was begun.
	FOnHand ChangesAsked(const FRecordset& Lines)
	{
		const bool bPackages = UsesPackages(Lines.Env());
		FOnHand Changes;
		for (const FRecordset&& Line : Lines)
		{
			const FMovedKey Key = KeyOfCorrected(Line);
			AddChange(Changes, bPackages, Key.From, Key.To, Key.ToPackage, Line.Get("quantity").AsFloat() - Line.Get("quantity_done").AsFloat());
		}
		return Changes;
	}
	FOnHand ChangesOf(const FEnv& Env, const std::vector<FGoodsMoved>& Goods)
	{
		const bool bPackages = UsesPackages(Env);
		FOnHand Changes;
		for (const FGoodsMoved& One : Goods)
		{
			AddChange(Changes, bPackages, One.From, One.To, One.ToPackage, One.Quantity);
		}
		return Changes;
	}

	// What a person said of goods that were counted since the transfer was done.
	enum class EIfCounted : uint8_t
	{
		Ask,
		StockStays,
		StockToo
	};
	// Thrown when nobody was asked yet, and caught in this file (ActionValidate) once the step is taken back.
	struct FCountedSinceQuestion : std::exception
	{
	};
	void RequireAnswer(EIfCounted Answer, const FCountedSince& Counted)
	{
		if (!Counted.empty() && Answer == EIfCounted::Ask)
		{
			throw FCountedSinceQuestion();
		}
		if (Counted.empty() && Answer == EIfCounted::StockStays)
		{
			throw FError(LOCTEXT("NotCountedSince", "No posted count has these goods since the transfer was done, so stock does not stay as it is: press \"Correct\"."));
		}
	}
	// What keeps stock as it was counted while the transfer is corrected: as much the other way, from or to where the
	// company's counts put what is lost, which takes back what the count did for the transfer's mistake. Of the first count
	// that saw it, and of the correction.
	std::vector<FGoodsMoved> AsCounted(const FRecordset& Correction, const FCountedSince& Counted, const FOnHand& Changes, bool bIntoStock)
	{
		const FEnv System = Correction.Env().Sudo();
		const st_id Losses = Stock::LossPlaceOf(Correction.Sudo().Related("company_id")).Id();
		std::vector<FGoodsMoved> Goods;
		for (const auto& [Key, Lines] : Counted)
		{
			const double Change = Changes.at(Key);
			if ((Change < 0) != bIntoStock)
			{
				continue;
			}
			const FRecordset Count = Lines.front().Sudo().Related("count_id");
			FGoodsMoved One;
			One.From = Key;
			One.To = Losses;
			if (bIntoStock)
			{
				One.From.Location = Losses;
				One.From.Package = 0;
				One.To = Key.Location;
				One.ToPackage = Key.Package;
			}
			One.Unit = System["product.product"].Browse({Key.Product}).Related("uom_id").Id();
			One.Company = IdIn(Correction, "company_id");
			One.Quantity = std::abs(Change);
			One.Reference = Correction.Get("name").AsStr();
			One.Origin = Count.Get("name").AsStr();
			One.OriginModel = "stock.count";
			One.OriginId = Count.Id();
			One.Correction = Correction.Id();
			Goods.push_back(One);
		}
		return Goods;
	}
	// Makes the moves and does them. What stays as counted is there before the correction takes it, and leaves in one step
	// with what the correction brings: stock is never below zero, nor a serial number there twice, in between.
	void MoveCorrected(const FRecordset& Correction, const std::vector<FGoodsMoved>& Goods, const FCountedSince& Staying, const FOnHand& Changes)
	{
		const FEnv Env = Correction.Env();
		const std::vector<FGoodsMoved> First = AsCounted(Correction, Staying, Changes, true);
		const std::vector<FGoodsMoved> Last = AsCounted(Correction, Staying, Changes, false);
		if (!First.empty())
		{
			Cast<FStockMove>(MakeMovesOfGoods(Env, First)).ActionDone(false);
		}
		const FRecordset Moves = MakeCorrectingMoves(Env, Goods);
		Cast<FStockMove>(Last.empty() ? Moves : Moves | MakeMovesOfGoods(Env, Last)).ActionDone(false);
	}

	// The number of the transfer's next correction: WH/OUT/00001/C1. Read while the transfer is kept, so none comes twice.
	std::string NextCorrectionName(const FRecordset& Transfer)
	{
		const int64_t Before = Base::SearchCount(Transfer.Env().Sudo()["stock.correction"], FDomain{{.Field = "picking_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Transfer.Id())}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}});
		return std::string(Transfer.Get("name").AsStr()) + "/C" + std::to_string(Before + 1);
	}
	std::string NoteOf(const FRecordset& Correction, EIfCounted Answer, const FCountedSince& Counted)
	{
		std::string Note = FLocText::Format(LOCTEXT("CorrectionNote", "Corrected by {0}: {1}"), std::string(Correction.Get("name").AsStr()), std::string(Correction.Get("reason").AsStr()));
		if (!Counted.empty())
		{
			const std::string Counts = CountsNamed(Correction.Env(), Counted);
			Note += "\n" + (Answer == EIfCounted::StockStays ? FLocText::Format(LOCTEXT("CorrectedAsCounted", "Counted since in {0}: stock stayed as it was counted."), Counts) : FLocText::Format(LOCTEXT("CorrectedWithStock", "Counted since in {0}: stock was put right too."), Counts));
		}
		return Note;
	}

	// The correction first, then the counts its goods may be in, then the transfer and its moves, as a return keeps them,
	// then the engine's own order. Goods that moved on since are corrected where they are now first: refused for those of a
	// step after it (GiveWay), and by the engine where stock would go below zero.
	// review: that every right is asked before the system writes, rows are kept in the engine's order, and no goods are taken back twice
	void Validate(const FRecordset& Correction, EIfCounted Answer)
	{
		Correction.EnsureOne();
		RequireSeen(Correction);
		Correction.CheckAccess(EPerm::Write);
		const FEnv Env = Correction.Env();
		Env.Atomic([&]
		{
			RequireOpenCorrections(Correction);
			const FRecordset Transfer = AllLinked(Correction, "picking_id");
			const FRecordset Lines = AllLinked(Correction, "line_ids");
			RequireMayChangeTransfers(Transfer);
			RequireSeen(Lines);
			RequireDoneTransfer(Transfer);
			const FRecordset DoneMoves = DoneMovesOf(Transfer);
			RequirePlacesSeen(DoneMoves);
			KeepOpenCounts(Env, ChangesAsked(Lines));
			// The moves after them give way, and what is given back is offered to those after what had brought it, as far as
			// the chain goes.
			LockTransfersThenMoves(ValidationReach(WithAdded(DoneMoves | DoneMoves.Sudo().Mapped("move_orig_ids"))));
			KeepForReturn(Transfer, DoneMoves);
			// access: the number, state, person and date are the correction's own to set; the user's right to write it was asked above
			Base::Write(Correction.Sudo(), Env.Vals({{"name", NextCorrectionName(Transfer)}}));
			const std::vector<FGoodsMoved> Goods = DifferencesOf(Correction, Transfer);
			FOnHand Changes = ChangesOf(Env, Goods);
			KeepStockOfGoods(Env, Goods); // of all of them, before the first is let go of
			// access: counts of any company that saw these goods; named only as far as the user reads them
			const FCountedSince Counted = PostedSince(Env.Sudo(), Transfer.Get("date_done"), Changes);
			RequireAnswer(Answer, Counted);
			const FCountedSince Staying = Answer == EIfCounted::StockStays ? Counted : FCountedSince();
			MoveCorrected(Correction, Goods, Staying, Changes);
			for (const auto& [Key, Counts] : Staying)
			{
				Changes.erase(Key);
			}
			TakeCorrectionIn(Env, Transfer.Get("date_done"), Changes, Correction.Get("name").AsStr());
			Base::Write(Correction.Sudo(), Env.Vals({{"state", "done"}, {"date_done", FValue(Now())}, {"user_id", FValue::Ref(Env.Uid())}}));
			PostNote(Transfer, NoteOf(Correction, Answer, Counted));
		});
	}
} // namespace

FRecordset FStockCorrection::FillOnCreate_Implementation(FSuper Super, FVals Vals)
{
	RefuseWhatCorrectingSets(Env(), Vals, {"name", "state", "user_id", "date_done", "move_ids"});
	TakeStartingLinks(*this, Vals, CorrectionLinks);
	const FRecordset Transfer = DoneTransferGiven(Env(), Vals);
	FRecordset Made;
	if (Transfer.IsEmpty())
	{
		Made = Super(Vals);
		return Made;
	}
	RequirePlacesSeen(DoneMovesOf(Transfer));
	Env().Atomic([&]
	{
		Made = Super(Vals);
		// access: the user may make the correction (Super asked) and sees what the transfer moved; what it did is not theirs to type
		Env().Sudo()["stock.correction.line"].CreateMany(LinesOf(Made, Transfer));
	});
	return Made;
}

bool FStockCorrection::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RefuseWhatCorrectingSets(Env(), Vals, {"name", "state", "user_id", "date_done", "move_ids", "picking_id"});
	RequireGivenSeen(Env(), Vals, CorrectionLinks);
	bool bDone = false;
	Env().Atomic([&]
	{
		if (!Env().IsSudo() && (Vals.Has("reason") || Vals.Has("line_ids")))
		{
			RequireOpenCorrections(*this);
		}
		bDone = Super(Vals);
	});
	return bDone;
}

bool FStockCorrection::RefuseUnlink_Implementation(FSuper Super)
{
	bool bDone = false;
	Env().Atomic([&]
	{
		RequireOpenCorrections(*this);
		bDone = Super();
	});
	return bDone;
}

FVals FStockCorrection::ActionValidate_Implementation()
{
	try
	{
		Validate(*this, EIfCounted::Ask);
		return Env().Vals();
	}
	catch (const FCountedSinceQuestion&)
	{ // the correction itself in another form, which tells what was counted and has a button for each answer
		// access: which form asks is the same for everybody
		return Env().Vals({{"type", "ir.actions.act_window"}, {"name", Env().Hold(LOCTEXT("AskCounted", "Was stock counted right?").ToString())}, {"res_model", "stock.correction"}, {"view_mode", "form"}, {"view_id", Env().Sudo().Ref("stock.view_stock_correction_counted_form").Id()}, {"target", "new"}, {"res_id", Id()}});
	}
}
bool FStockCorrection::ActionValidateAsCounted_Implementation()
{
	Validate(*this, EIfCounted::StockStays);
	return true; // untested (return false): the screens read the record again whatever a button answers
}
bool FStockCorrection::ActionValidateWithStock_Implementation()
{
	Validate(*this, EIfCounted::StockToo);
	return true; // untested (return false): as above
}

// A form may be answered for a line with any place and product put into it: what was counted and what is on hand are
// therefore asked with the user's rights.
void FStockCorrection::ComputeCountNotice_Implementation()
{
	for (const FRecordset& Correction : *this)
	{
		std::string Notice;
		if (StateOf(Correction) != "done")
		{
			const FOnHand Changes = ChangesAsked(Correction.Related("line_ids"));
			Notice = SayCounted(Env(), PostedSince(Env(), ValueIn(Correction.Related("picking_id"), "date_done"), Changes), Changes);
		}
		Correction.Set("count_notice", Notice.empty() ? FValue() : FValue(Env().Hold(Notice)));
	}
}

FRecordset FStockCorrectionLine::FillOnCreate_Implementation(FSuper Super, FVals Vals)
{
	FRecordset Made;
	if (Env().IsSudo()) // the lines a correction starts with
	{
		Made = Super(Vals);
		return Made;
	}
	RefuseWhatCorrectingSets(Env(), Vals, {"quantity_done", "move_id"});
	TakeStartingLinks(*this, Vals, CorrectionLineLinks);
	Env().Atomic([&]
	{
		if (Vals.Has("correction_id") && !Vals.Get("correction_id").IsNull())
		{
			const FRecordset Correction = Env()["stock.correction"].Browse({Vals.Get("correction_id").AsInt()});
			RequireOpenCorrections(Correction);
			// The transfer's own move of the product, if it has one: its order's line is told of the correction through it.
			const FRecordset Transfer = AllLinked(Correction, "picking_id");
			const FRecordset Moves = DoneMovesOf(Transfer).Filtered([&](const FRecordset& Move)
			{ return IdIn(Move, "picking_id") == Transfer.Id() && Vals.Has("product_id") && IdIn(Move, "product_id") == Vals.Get("product_id").AsInt(); });
			const FRecordset From = Moves.IsEmpty() ? Transfer : Moves[0];
			Vals.Set("move_id", Moves.IsEmpty() ? FValue() : FValue::Ref(From.Id()));
			for (const std::string_view Place : {"location_id", "location_dest_id"})
			{
				if (!Vals.Has(Place))
				{
					Vals.Set(Place, From.Get(Place));
				}
			}
		}
		Made = Super(Vals);
	});
	return Made;
}

bool FStockCorrectionLine::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RefuseWhatCorrectingSets(Env(), Vals, {"quantity_done", "move_id", "correction_id"});
	RequireGivenSeen(Env(), Vals, CorrectionLineLinks);
	bool bDone = false;
	Env().Atomic([&]
	{
		RequireSeen(*this);
		RequireOpenCorrections(AllLinked(*this, "correction_id"));
		const bool bOnlyQuantity = Vals.Num() == (Vals.Has("quantity") ? 1U : 0U);
		if (!bOnlyQuantity && !Filtered([](const FRecordset& Line)
		{ return Line.Get("quantity_done").AsFloat() > 0; })
		                           .IsEmpty())
		{
			throw FError(LOCTEXT("CorrectOnlyQuantity", "Of what was done only the quantity is changed: write 0, and add a line for what was moved instead."));
		}
		bDone = Super(Vals);
	});
	return bDone;
}

bool FStockCorrectionLine::RefuseUnlink_Implementation(FSuper Super)
{
	bool bDone = false;
	Env().Atomic([&]
	{
		RequireSeen(*this);
		RequireOpenCorrections(AllLinked(*this, "correction_id"));
		bDone = Super();
	});
	return bDone;
}

namespace
{
	// What says that a move is part of a correction, which only the correction itself says (as the system): a user who could
	// would have goods counted that the transfer never moved, or hide some that were taken back.
	constexpr auto CorrectionFields = std::to_array<std::string_view>({"correction_id", "corrected_move_id"});
	constexpr FLocText CorrectionSaysIt = LOCTEXT("CorrectionLinks", "Only a correction says which move it corrects.");
} // namespace

FRecordset FStockMoveCorrected::GuardCorrectionOnCreate_Implementation(FSuper Super, FVals Vals)
{
	if (!Env().IsSudo() && std::ranges::any_of(CorrectionFields, [&](std::string_view Field)
	{ return Vals.Has(Field) && !Vals.Get(Field).IsNull(); }))
	{
		throw FError(CorrectionSaysIt);
	}
	return Super(Vals);
}

bool FStockMoveCorrected::GuardCorrectionOnWrite_Implementation(FSuper Super, FVals Vals)
{
	if (!Env().IsSudo() && std::ranges::any_of(CorrectionFields, [&](std::string_view Field)
	{ return Vals.Has(Field); }))
	{
		throw FError(CorrectionSaysIt);
	}
	return Super(Vals);
}

#undef LOCTEXT_NAMESPACE
