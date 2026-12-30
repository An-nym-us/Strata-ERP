// Chains of moves, inside the engine: which rule answers a need and what confirming a move makes of it (StockRules.cpp),
// the transfers moves are grouped into, the moves of a chain made, changed and cancelled (StockChain.cpp).
// What other parts and apps call is in StockSteps.h.
#pragma once

#include "StockEngineParts.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace StockEngine
{
	// A move a rule asks for, before it is made: before the one it brings to (pulled), or after the one it goes on from
	// (pushed).
	struct FPlannedMove
	{
		st_id Draft = 0;     // the draft the chain begins with
		int Beside = -1;     // the planned move it is linked to, by its place in the plan; -1: the draft
		int Level = 0;       // how many planned moves lie between it and the draft
		bool bAfter = false; // pushed on, after the one beside it
		bool bShort = false; // beside the draft's short part, when the draft is split (FChainPlan::Shorts)
		bool bPropagate = false;
		st_id Rule = 0, Operation = 0, Warehouse = 0, From = 0, To = 0, Partner = 0;
		st_id Final = 0;     // where the goods are meant to go in the end; 0: where the move ends
		double Quantity = 0; // in the product's unit
		std::string Procure{};
		int64_t Date = 0; // microseconds, as FDatetimeValue keeps them
		std::optional<int64_t> Deadline{};
	};
	// What a transparent push rule makes of the draft itself: another end, reached later.
	struct FRedirect
	{
		st_id To = 0;
		int64_t Date = 0;
	};
	struct FChainPlan
	{
		std::vector<FPlannedMove> Moves{}; // each after the one it is linked to
		// Drafts that take from stock and order the rest: how much of each is short, in the product's unit.
		std::map<st_id, double> Shorts{};
		std::map<st_id, FRedirect> Redirects{};
	};
	// What confirming these drafts makes, by the rules of their routes, their products', their categories' and their
	// warehouses': nothing is written. Refuses a need no rule answers, and a chain in which one rule comes round twice.
	FChainPlan PlanChains(const Strata::FRecordset& Drafts);
	// The step after done moves, by the push rules there are now: one step, as the one after it is made when that one is done
	// (as Odoo since 18). `LeftOf` says how much of each is to be taken on, by where and in which package it lies, asked only where a
	// rule takes goods on.
	using FLeftOf = std::function<std::map<FQuantKey, double>(const Strata::FRecordset&)>;
	FChainPlan PlanOnward(const Strata::FRecordset& DoneMoves, const FLeftOf& LeftOf);
	// Gives each need (a draft move into the place that needs the goods) the source, operation, supply method and date of
	// the rule that answers it. Refuses naming product and place when there is none.
	void AnswerNeeds(const Strata::FRecordset& Needs);

	// Draft moves joined to their transfers and their chains made: gives the drafts still drafts once kept, with the parts
	// split off them, and the moves the rules made, as the system. The names and rows are kept in the order at the top of
	// StockEngine.cpp, with those of `Reach`.
	std::pair<Strata::FRecordset, Strata::FRecordset> JoinAndChain(const Strata::FRecordset& Asked, const Strata::FRecordset& Reach);

	// Splits off `Quantity` (in the product's unit) of a move into a new draft in the same transfer, with the same moves
	// before it, and those after it when `bSameAfter`; the move asks for so much less. `Extra` may give the part another
	// supply method (procure_method) and another end (location_dest_id).
	Strata::FRecordset SplitOff(const Strata::FRecordset& Move, double Quantity, const Strata::FVals& Extra, bool bSameAfter);

	// Splits the lines off their move into one of their own, no draft any more: the move asks for so much less (StockSteps.cpp).
	Strata::FRecordset SplitLinesOff(const Strata::FRecordset& Move, const Strata::FRecordset& Lines, const Strata::FVals& Extra, bool bSameAfter);

	// The moves that take on what these bring, not those that take it back to where it came from.
	Strata::FRecordset OnwardFrom(const Strata::FRecordset& Moves);
	// What a cancel of the moves may reach: those after them as far as the chain goes, and those before them that only
	// bring goods for them to a place where goods wait for their order.
	Strata::FRecordset CancelReach(const Strata::FRecordset& Moves);
	// Refused when a cancel of the moves would go on, as the user, to a move after them the user may not see.
	void RefuseHiddenAfter(const Strata::FRecordset& Moves, const Strata::FRecordset& Cancelling);
	// Cancels the moves and, level by level, those of their chains that have nothing left to do; the moves pushed on after
	// `Changed`, or after what those correct, ask for what is there and still to come. Kept first by the caller (CancelReach,
	// WithThoseAfter). Proposes goods left at a place where goods wait for their order back to stock, and tells
	// _stock_after_cancel of all that were cancelled.
	void SettleChain(const Strata::FRecordset& Cancelling, const Strata::FRecordset& Changed);

	// Moves just done, and the done moves that had brought the goods which corrections among them gave back: what lies there
	// is again for somebody to take on.
	Strata::FRecordset WithThoseGivenBack(const Strata::FRecordset& Finished);
	// What these brought to a place goods go on from, and no move there takes, as the step after was cancelled, closed with
	// less or corrected down: that step is made again for it, as Odoo's push at the end of a move.
	void TakeOnWhatIsLeft(const Strata::FRecordset& Finished);
	// What lies where goods wait for their order once the last move that would take it is done, brought by these or for
	// them: proposed back to stock, as after a cancel.
	void ProposeWhatNobodyTakes(const Strata::FRecordset& Finished);
	// The same for moves that go on, and ask for less than was brought for them.
	void ProposeSurplusOf(const Strata::FRecordset& Moves);
	// Before a correction takes back `Quantity` of what a done move brought to the quant of `Key`: the open moves after it
	// let go of what they hold of it, and stay linked; once the correction is done they are asked for what is left
	// (SettleChain). Refused when a step after it, done already, took on what is missing. Kept first by the caller
	// (ValidationReach).
	void GiveWay(const Strata::FRecordset& Brought, const FQuantKey& Key, double Quantity);

	// Shifts the deadlines of the open moves before and after these by as much as these moves' changed (`Before`: what
	// each had), as Odoo's: as far as the chain goes.
	Strata::FRecordset WholeChain(const Strata::FRecordset& Moves);
	void ShiftDeadlines(const Strata::FRecordset& Moves, const std::map<st_id, Strata::FValue>& Before);

	// A draft transfer of goods back from where a done move brought them, for a person to confirm or cancel.
	struct FProposedReturn
	{
		Strata::FRecordset Brought;  // the done move that brought them there
		Strata::FRecordset Returned; // the move it takes back
		double Quantity = 0;         // in the product's unit
	};
	Strata::FRecordset ProposeReturn(const Strata::FRecordset& Operation, st_id From, st_id To, const std::vector<FProposedReturn>& Goods, const Strata::FVals& TransferValues);

	// What each step may do (StockSteps.cpp), asked of the lines about to be done: refuses in words the user may read.
	void RequireStepRules(const Strata::FRecordset& Lines);
	// Of the inspections among the moves, what their lines reject is split off into moves of its own to where the
	// operation type puts rejected goods. Gives those moves.
	Strata::FRecordset SplitRejected(const Strata::FRecordset& Moves, const Strata::FRecordset& Lines);
} // namespace StockEngine
