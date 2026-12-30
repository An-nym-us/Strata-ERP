// What a correction of a done transfer has to do with counts. Whoever counted the goods after the transfer was done saw what
// was really there, whatever the transfer says. A count that is still open takes the correction into what stock said, at
// once, so that whoever approves it sees what will be posted. One that is posted has put stock right already: the
// correction says so and asks (StockCorrect.cpp).
//
// No clock says which of the two came first: a correction keeps the open counts and their lines to its end, as whoever
// writes a number down, finishes or approves does, so the one always finds what the other did.
#include "StockCountParts.h"
#include "StockDocumentParts.h"
#include "Strata/Base.h"
#include "stock/StockEngineParts.h"

#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;
using namespace StockCounting;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	// Of counts, or of lines, that may still be counted, finished or posted.
	FDomain NotClosed()
	{
		return FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "posted"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}};
	}
	// The lines among them that count stock which changes, each with by how much.
	std::vector<std::pair<FRecordset, double>> OfChanged(const FRecordset& Lines, const FOnHand& Changes)
	{
		std::vector<std::pair<FRecordset, double>> Found;
		for (const FRecordset&& Line : Lines)
		{
			const auto Change = Changes.find(KeyOfCountLine(Line));
			if (Change != Changes.end() && !IsAboutZero(Change->second))
			{
				Found.emplace_back(Line, Change->second);
			}
		}
		return Found;
	}
	FDomain CountedAfter(const FValue& TransferDone, const FOnHand& Changes)
	{
		return FAmong(Changes).At("location_id") && FDomain{{.Field = "counted_at", .OperatorCode = ST_GE, .Value = TransferDone}};
	}
} // namespace

namespace StockCounting
{
	// speed: each count not closed is kept with a question of its own, drafts too, as one may be started meanwhile
	// review: a count made, started and counted while the correction is at work is not kept: it then counts against stock as
	// it was before the correction
	void KeepOpenCounts(const FEnv& Env, const FOnHand& Stock)
	{
		// access: nothing of them is told; the user may make the correction, asked by its step
		const FEnv System = Env.Sudo();
		Base::Search(System["stock.count"], NotClosed()).LockForChange();
		Base::Search(System["stock.count.line"], FAmong(Stock).At("location_id") && NotClosed()).Filtered([&](const FRecordset& Line)
		{ return Stock.contains(KeyOfCountLine(Line)); })
			.LockForChange();
	}

	// review: goods in a package that were counted while packages were off, and corrected once they are on again, are not
	// found: the count's line says no package
	FCountedSince PostedSince(const FEnv& Env, const FValue& TransferDone, const FOnHand& Changes)
	{
		FCountedSince Counted;
		if (TransferDone.IsNull())
		{
			return Counted;
		}
		const FRecordset Lines = Base::Search(Env["stock.count.line"], (CountedAfter(TransferDone, Changes) && FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "posted"}}).OrderBy("counted_at, id"));
		for (const auto& [Line, Change] : OfChanged(Lines, Changes))
		{
			Counted[KeyOfCountLine(Line)].push_back(Line);
		}
		return Counted;
	}

	std::string CountsNamed(const FEnv& UserEnv, const FCountedSince& Counted)
	{
		FRecordset Counts = UserEnv.Sudo()["stock.count"].Browse(std::vector<st_id>{});
		for (const auto& [Key, Lines] : Counted)
		{
			for (const FRecordset& Line : Lines)
			{
				Counts = Counts | Line.Sudo().Related("count_id");
			}
		}
		std::string Names;
		for (const FRecordset&& Count : Counts)
		{
			Names += (Names.empty() ? "" : ", ") + NameForUser(UserEnv, Count);
		}
		return Names;
	}

	std::string SayCounted(const FEnv& UserEnv, const FCountedSince& Counted, const FOnHand& Changes)
	{
		std::string All;
		if (Counted.empty())
		{
			return All;
		}
		const FOnHand Stock = OnHand(UserEnv, FAmong(Changes).At("location_id"));
		for (const auto& [Key, Lines] : Counted)
		{
			const FRecordset& Last = Lines.back();
			const auto Lies = Stock.find(Key);
			const double Says = RoundTo(Lies == Stock.end() ? 0.0 : Lies->second, QuantityStep);
			const double WouldSay = RoundTo(Says + Changes.at(Key), QuantityStep);
			All += (All.empty() ? "" : "\n") + FLocText::Format(LOCTEXT("CountedSince", "{0} at {1} was counted after this transfer was done, in {2}: {3} were there. Stock says {4} now, and would say {5}."), NamedWithLot(UserEnv, Last), NameForUser(UserEnv, Last.Related("location_id")), CountsNamed(UserEnv, {{Key, Lines}}), Last.Get("qty_counted").AsFloat(), Says, WouldSay);
		}
		return All;
	}

	void TakeCorrectionIn(const FEnv& Env, const FValue& TransferDone, const FOnHand& Changes, std::string_view CorrectionName)
	{
		// access: what stock said is the count's own, and changes with the stock the user may correct
		const FEnv System = Env.Sudo();
		FRecordset Waiting = System["stock.count"].Browse(std::vector<st_id>{});
		for (const auto& [Line, Change] : OfChanged(Base::Search(System["stock.count.line"], CountedAfter(TransferDone, Changes) && NotClosed()), Changes))
		{
			const double Said = RoundTo(Line.Get("stock_when_counted").AsFloat() + Change, QuantityStep);
			Base::Write(Line, System.Vals({{"stock_when_counted", FValue(Said)}, {"stock_difference", FValue(DifferenceOf(Line, Line.Get("qty_counted").AsFloat(), Said))}}));
			if (StateOf(Line) == "to_approve")
			{
				Waiting = Waiting | Line.Related("count_id");
			}
		}
		for (const FRecordset&& Count : Waiting)
		{
			PostNote(Count, FLocText::Format(LOCTEXT("CountCorrected", "A transfer of goods counted here was corrected since ({0}). What differs is worked out again."), std::string(CorrectionName)));
		}
	}
} // namespace StockCounting

#undef LOCTEXT_NAMESPACE
