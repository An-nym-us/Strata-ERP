// What the parts of the counts share (StockCount.cpp, StockCountLine.cpp, StockCountPost.cpp, StockCountCorrected.cpp,
// StockCountCycle.cpp) and what a correction asks of them (StockCorrect.cpp): what stock says of a line, writing down what
// was counted, and the count's own steps. Each works as the system on what its caller asked the user's right to; other
// apps use StockCount.h.
//
// Rows are kept in one order: the counts, their lines by id, then the engine's own (StockEngine.cpp).
#pragma once

#include "StockCount.h"
#include "StockEngineParts.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace StockCounting
{
	inline constexpr const char* Administrator = "stock.group_stock_manager";

	// The lot of a product with this number that a count of `Company` takes: one of that company or of none, as the user may see
	// it; empty when there is none yet. Another company may have the same number for goods of its own.
	Strata::FRecordset LotNumbered(const Strata::FEnv& UserEnv, const Strata::FValue& Number, const Strata::FValue& Product, const Strata::FValue& Company);

	// What stock says is on hand, by product, place, lot, package and owner.
	using FOnHand = std::map<StockEngine::FQuantKey, double>;
	// While packages are off their goods are counted with the loose ones, under no package (StockLoose.h).
	// Of the quants meeting the conditions, with the rights of the environment: asked of the database each time.
	FOnHand OnHand(const Strata::FEnv& Env, const Strata::FDomain& Quants);

	// The products and places of lines, or of stock, for a question that finds every stock among them.
	class FAmong
	{
	public:
		explicit FAmong(const Strata::FRecordset& Lines);
		explicit FAmong(const FOnHand& Stock);
		// Conditions on a record that names a place in `PlaceField`.
		[[nodiscard]] Strata::FDomain At(std::string_view PlaceField) const;

	private:
		std::vector<st_id> Products{}, Places{};
	};

	// The lines of a count that meet the conditions as well, as the system.
	Strata::FRecordset LinesOf(const Strata::FRecordset& Count, const Strata::FDomain& Which = Strata::FDomain());
	Strata::FDomain Counted(bool bCounted);
	// The goods of a line as people are shown them now (AsShown), so that a line made with packages on is found without them.
	StockEngine::FQuantKey KeyOfCountLine(const Strata::FRecordset& Line);

	// The places a count covers: conditions on a place, or, with `Link`, on a record that links to it ("location_id").
	Strata::FDomain PlacesOf(const Strata::FRecordset& Count, const std::string& Link = "");
	// Makes a count's lines of this stock, all in one step.
	void MakeLines(const Strata::FRecordset& Count, const FOnHand& Stock);
	// Starts a count of this stock: its lines are made, and may be counted from now on.
	void Begin(const Strata::FRecordset& Count, const FOnHand& Stock);

	// How much was counted on a line, given what stock says of it.
	using FQuantityOf = std::function<double(const Strata::FRecordset& Line, double StockSays)>;
	// Writes down what was counted, by whom and when, with what stock said then. The lines are kept, and may be counted.
	// `bGoesOn`: the number goes on from the one written before, so a line is marked when stock changed in between.
	void WriteCounted(const Strata::FRecordset& Lines, const FQuantityOf& QuantityOf, bool bGoesOn = false);
	// How far what was counted is from what stock said, as finely as the product's unit is counted; less than half its
	// step is no difference.
	double DifferenceOf(const Strata::FRecordset& Line, double CountedAmount, double Said);
	// Takes back what was counted.
	void WriteUncounted(const Strata::FRecordset& Lines);

	// Whether the user may know what stock says of a count or a line: not in a blind count before it is posted, unless
	// they are an Inventory administrator.
	bool MayKnowStock(const Strata::FRecordset& CountOrLine);
	// Keeps what a count hides on it and its lines, once "blind" or its state changed.
	void HideOrShowStock(const Strata::FRecordset& Count);
	void RequireAdministrator(const Strata::FEnv& Env);
	// Refuses unless the counts (or lines) are being counted.
	void RequireCounting(const Strata::FRecordset& Records);
	// Gives a count and its lines another state; on the lines it is written with one statement, which waits for whoever
	// is still writing one of them down.
	void SetState(const Strata::FRecordset& Count, std::string_view State);

	struct FDifferences
	{
		int64_t Lines = 0;
		double Missing = 0, Found = 0; // what they are worth, both above zero
		bool bVouchedFor = true;       // whether an administrator set what every product among them is worth
	};
	// By count, of the lines that meet the conditions as well; a count without a difference is not in it. A product the
	// environment's user may not read is worth nothing here, and nobody vouches for it.
	std::map<st_id, FDifferences> DifferencesOf(const Strata::FRecordset& Counts, const Strata::FDomain& Which = Strata::FDomain());
	// Whether the counter may post it without an administrator: its company has approvals switched off, nothing differs, or by no more than the company lets them,
	// and stock stood still under every line counted piece by piece.
	bool MayPostAlone(const Strata::FRecordset& Count);
	// Makes stock what was counted. The count and its lines are kept and no longer counted; the user may post it. Gives what
	// there is to say of orders whose goods are missing.
	std::string Post(const Strata::FRecordset& Count, bool bApproved);

	// ---- what a correction of a done transfer has to do with counts (StockCountCorrected.cpp) ----

	// Keeps the counts that are not closed and their lines of this stock, before a correction changes it: whoever writes a
	// number down, finishes or approves at that moment is waited for, or waits.
	void KeepOpenCounts(const Strata::FEnv& Env, const FOnHand& Stock);
	// The lines of posted counts by the stock they counted, the first counted first.
	using FCountedSince = std::map<StockEngine::FQuantKey, std::vector<Strata::FRecordset>>;
	// Of the stock a correction changes (by how much, by goods as people are shown them: `Changes`), what was counted since its transfer was done, by a count
	// that is posted. With the rights of the environment.
	FCountedSince PostedSince(const Strata::FEnv& Env, const Strata::FValue& TransferDone, const FOnHand& Changes);
	// The names of the counts.
	std::string CountsNamed(const Strata::FEnv& UserEnv, const FCountedSince& Counted);
	// What the user is told of them: which goods, which counts, how much was there, what stock says and what it would say.
	std::string SayCounted(const Strata::FEnv& UserEnv, const FCountedSince& Counted, const FOnHand& Changes);
	// Takes what a correction changed into what stock said when the lines of open counts were counted after the transfer was
	// done: it puts right goods that were there, or were not, when somebody counted. Whoever approves is told in a note.
	void TakeCorrectionIn(const Strata::FEnv& Env, const Strata::FValue& TransferDone, const FOnHand& Changes, std::string_view CorrectionName);
} // namespace StockCounting
