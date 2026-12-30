// What the parts of the stock engine share (StockEngine.cpp, StockReserve.cpp, StockDone.cpp): quantities, the keys of
// quants and how they change, and the steps that make moves and transfers follow their lines.
#pragma once

#include "StockMoves.h"

#include <cstddef>
#include <functional>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace StockEngine
{
	// The smallest quantity kept: amounts closer to each other than half of it are the same.
	inline constexpr double QuantityStep = 0.0001;

	bool IsAboutZero(double Amount) noexcept;
	// Whether the values give one of these fields.
	bool GivesAny(const Strata::FVals& Vals, Strata::TListView<const std::string_view> Fields);
	std::string StateOf(const Strata::FRecordset& One);
	bool IsFinished(const Strata::FRecordset& One);
	// Those of the records neither done nor cancelled.
	Strata::FRecordset Unfinished(const Strata::FRecordset& Records);
	// A field of a record, and nothing where a link that may be empty leads to none.
	Strata::FValue ValueIn(const Strata::FRecordset& One, std::string_view Field);
	st_id IdIn(const Strata::FRecordset& One, const std::string_view& Field);
	Strata::FValue LinkOrNone(st_id Id) noexcept;

	// Whether stock at this place is counted: quants are kept for the company's own places, not for vendors, customers,
	// the losses of counts or production, whose stock comes and goes without end. A view keeps none, and a quant there
	// is refused when it would change, as in Odoo; a move from a view takes from the places under it.
	bool KeepsStock(const Strata::FRecordset& Location);
	// A record's name as the user may read it, else words saying only that they may not read it (another company's): for
	// messages built from what the engine reads as the system.
	std::string NameForUser(const Strata::FEnv& UserEnv, const Strata::FRecordset& Record);
	// The names of records the environment's user may read: "A, B".
	std::string NamesOf(const Strata::FRecordset& Records);
	// Odoo's _check_company, called at confirmation and validation (not on every save, as in Odoo): the records in
	// `Fields` that each record links to are of its company, of one above it, or of none. Refuses naming up to five.
	void RequireOneCompany(const Strata::FRecordset& Records, std::initializer_list<std::string_view> Fields);
	// The same for moves and their transfers.
	void RequireMovesOfOneCompany(const Strata::FRecordset& Moves);
	// While it lives, lines written change their unit with their numbers as they are (a product's unit relabelled,
	// Stock.cpp): what they hold stays, done ones too. Only C++ sets it; no request can.
	class FRelabellingUnits
	{
	public:
		FRelabellingUnits() noexcept;
		~FRelabellingUnits();
		FRelabellingUnits(const FRelabellingUnits&) = delete;
		FRelabellingUnits& operator=(const FRelabellingUnits&) = delete;
		FRelabellingUnits(FRelabellingUnits&&) = delete;
		FRelabellingUnits& operator=(FRelabellingUnits&&) = delete;
		static bool IsOn() noexcept;
	};
	// Refuses unless the environment's user may read every one of the records, in words that name none of them: a refusal
	// shows no record the user may not see.
	void RequireSeen(const Strata::FRecordset& Records);
	// While it lives, a record its user was asked for is not asked for again at each part of the step, but once more at the end,
	// after every wait: the step then calls AskAgain inside its transaction, which refuses, and so undoes it, if a record is out
	// of their sight by then. One inside another of the same person leaves both to that one.
	class FAskingOnce
	{
	public:
		explicit FAskingOnce(const Strata::FEnv& UserEnv);
		~FAskingOnce();
		FAskingOnce(const FAskingOnce&) = delete;
		FAskingOnce& operator=(const FAskingOnce&) = delete;
		FAskingOnce(FAskingOnce&&) = delete;
		FAskingOnce& operator=(FAskingOnce&&) = delete;
		void AskAgain(const Strata::FEnv& UserEnv);

		// The one that remembers for the person these records are read as; none for the system, which is asked nothing.
		static FAskingOnce* Of(const Strata::FRecordset& Records);
		// Whether the records, given to the system, are there: asked once in a step.
		static bool AreThere(const Strata::FRecordset& Records);
		// Those of the records not asked for yet.
		[[nodiscard]] Strata::FRecordset NotAsked(const Strata::FRecordset& Records) const;
		void Note(const Strata::FRecordset& Records);

	private:
		st_id User;
		FAskingOnce* Before;
		std::map<std::string, std::set<st_id>, std::less<>> Seen{}, There{}; // by model
	};
	// Quants are taken and changed under the system's rights, so the user is asked first whether they may see the records,
	// their transfers and where they start and end: another company's places are not theirs to
	// move (RequireSeen).
	void RequirePlacesSeen(const Strata::FRecordset& Records);
	// What every step a person can call asks before it changes anything: that they may change these records, not only read
	// them, as other apps let people read transfers. One out of sight is refused as one that is not there; none asks nothing.
	void RequireMayChange(const Strata::FRecordset& Records);
	// The same of moves and of the lines they hold their goods with, which a step makes and changes as the system.
	void RequireMayChangeMoves(const Strata::FRecordset& Moves);
	// The same of transfers and all of their moves: asked by the transfer's own buttons and by every window that acts on one.
	void RequireMayChangeTransfers(const Strata::FRecordset& Transfers);
	// The records the values link to in these fields (field, model), asked of the user before anything is kept or
	// written: one that is not there and one they may not read are refused alike; a move given, with its places.
	void RequireGivenSeen(const Strata::FEnv& UserEnv, const Strata::FVals& Vals, Strata::TListView<const std::pair<std::string_view, std::string_view>> Links);
	void RequireGivenSeen(const Strata::FEnv& UserEnv, const std::vector<Strata::FVals>& Rows, Strata::TListView<const std::pair<std::string_view, std::string_view>> Links);
	// For a new record: a link the context starts it with (`default_...`, how a list's own form opens) is put among its values,
	// so that whatever looks at what was given sees it too; then all are asked of the user (RequireGivenSeen).
	void TakeStartingLinks(const Strata::FRecordset& Model, Strata::FVals& Vals, Strata::TListView<const std::pair<std::string_view, std::string_view>> Links);
	// The records the link leads to, every one of them whoever may read them, in the records' own environment: the engine
	// works on all of them and asks the user's right to each (RequirePlacesSeen), rather than leave out those not seen.
	Strata::FRecordset AllLinked(const Strata::FRecordset& Records, std::string_view Link);
	// A quantity of a move's or line's product, between the record's unit and the product's own: into the product's
	// unit, or out of it when `bOutOf`. Without a unit or a product yet (a form being filled in), as it is.
	double InProductUnit(const Strata::FRecordset& One, double Quantity, bool bOutOf = false);
	// A quantity in the product's own unit, written in the move's unit when it goes there and back to the same amount (two
	// dozens), else in the product's unit (13 units, which no number of whole dozens makes), as Odoo splits a move: the
	// unit and the amount in it.
	std::pair<st_id, double> InMoveUnitIfExact(const Strata::FRecordset& Move, double ProductQuantity);

	struct FQuantKey
	{
		st_id Product = 0, Location = 0, Lot = 0, Package = 0, Owner = 0;
		auto operator<=>(const FQuantKey&) const = default;
	};
	struct FQuantChange
	{
		double Quantity = 0, Reserved = 0;
		int64_t CameIn = 0; // when the oldest of what is added came into the company, in microseconds; 0: now
	};
	// What changes in the quants, by key: one order of keys for every step that changes them.
	using FQuantChanges = std::map<FQuantKey, FQuantChange>;

	// The quant a line takes from (its source) or puts into (its destination).
	FQuantKey KeyOfLine(const Strata::FRecordset& Line, bool bDestination);
	FQuantKey KeyOfQuant(const Strata::FRecordset& Quant);
	// What the lines hold back from the quants at their source, by key, times `Sign`: read as the system, once the user
	// was asked for the lines and their places (RequirePlacesSeen).
	FQuantChanges HeldBy(const Strata::FRecordset& Lines, double Sign);
	// What each line holds back once `Released` is let go of in the same change: what it says, or what is free at its
	// source when that is less (the owner's rule that no quant holds back more than it has; Odoo 17 reserves so too),
	// nothing where no stock is kept. Writes it on the lines and gives the changes to add to `Released`; the quants of
	// the keys are kept first.
	FQuantChanges HoldWhatIsFree(const Strata::FRecordset& Lines, const FQuantChanges& Released);
	// What stock is free in a quant: what it has less what it holds back (below nothing when it has less than that).
	double FreeIn(const Strata::FRecordset& Quant);
	// The records of one quant's key: the quant itself, or the lines that take from it.
	Strata::FDomain KeyDomain(const FQuantKey& Key);
	void AddChanges(FQuantChanges& Into, const FQuantChanges& More);
	// Adds the changes to the quants, one record for each key, made when there is none, of the company of its place.
	// Gives the quants changed. Those there are kept first (TakeQuantsInIdOrder).
	Strata::FRecordset ApplyToQuants(const Strata::FEnv& Env, const FQuantChanges& Changes);
	// Keeps the quants there are of these keys to this work, in id order, before any of them is changed (the order at the
	// top of StockEngine.cpp). Gives them by key.
	std::map<FQuantKey, Strata::FRecordset> TakeQuantsInIdOrder(const Strata::FEnv& Env, const FQuantChanges& Changes);

	// A new transfer of the same operation, places, contact, document and day as this one, without moves; nobody's yet, as
	// Odoo's: whoever takes it. `Values`: what else it is made with (StockDone.cpp).
	Strata::FRecordset AnotherLike(const Strata::FRecordset& Transfer, Strata::FVals Values);
	// Transfers first, then the moves, each in id order (the order at the top of StockEngine.cpp).
	void LockTransfersThenMoves(const Strata::FRecordset& Moves);
	// The moves, and those a reservation of them reads (Odoo's _get_available_move_lines): the others after the moves
	// before them, whose holds it counts, and every move before those, whose lines it counts. Kept, they are read again
	// as they are now, not as read before the wait. As the system.
	Strata::FRecordset WithWhatTheyRead(const Strata::FRecordset& Moves);
	// The moves and every one after them, as far as the chain goes: what a cancel may reach. As the system.
	Strata::FRecordset WithThoseAfter(const Strata::FRecordset& Moves);
	// The open moves short of stock that take from where these bring their goods and whose turn to reserve has come, as Odoo's
	// _trigger_assign: the urgent first, then the earliest, as many as what comes may serve. As the system (StockReserveByDate.cpp).
	Strata::FRecordset ShortOfWhatComes(const Strata::FRecordset& Moves, const Strata::FRecordset& Tried);
	// Whether a move holds goods back by itself: its operation type reserves at confirmation, or it has none, or its day to
	// reserve has come already, as in Odoo.
	bool ReservesByItself(const Strata::FRecordset& Move);
	// What a validation of the moves keeps first (the order at the top of StockEngine.cpp): what they, what is left of
	// them and the moves after them read when they reserve at its end, the chain after them, which what is left, cancelled, may
	// reach, and those short of what they bring (StockDone.cpp).
	Strata::FRecordset ValidationReach(const Strata::FRecordset& Moves);
	// Each move without a transfer joins an open one of the same document, operation type, places and contact, or a new one
	// is made: Odoo's procurement groups, without the groups. The rows of `Reach` (the moves and what the step will read)
	// are kept with those transfers (StockEngine.cpp); so are the groups of `RestsOf`, whose rests the step may group
	// later, after the quants, and the open transfers found for them.
	void PutInTransfers(const Strata::FRecordset& Moves, const Strata::FRecordset& Reach, const Strata::FRecordset& RestsOf);
	// Odoo's _break_mto_link: the move no longer waits for the one before (`Before`), takes from stock as any move does, and
	// its state and its transfer's follow.
	void BreakChainLink(const Strata::FRecordset& After, st_id Before);
	bool HasOpenOrigins(const Strata::FRecordset& Move);
	double HeldForMove(const Strata::FRecordset& Move);
	// Whether a move is made to order and nothing brings its goods yet, as while what it needs is only asked for: it waits, and
	// takes nothing from stock, which is for others.
	bool LacksItsSupply(const Strata::FRecordset& Move);
	// Each open move's quantity is what its lines hold, in its own unit; its state says how much of the demand that is.
	void FollowLines(const Strata::FRecordset& Moves);
	// A transfer's state from its moves (StateFromMoves).
	void FollowMoves(const Strata::FRecordset& Transfers);
	// Makes one move of those of each transfer that are alike, once they are confirmed (StockJoin.cpp).
	void JoinAlike(const Strata::FRecordset& Transfers);
	void FollowChangedLines(const Strata::FRecordset& Moves);
	// How much of what the transfer asks for would go if it were validated now, as the reader sees it: "none", "partial"
	// (a part would be left for a backorder) or "full" (StockDone.cpp).
	std::string_view AvailabilityOf(const Strata::FRecordset& Transfer);
	// The open moves of the transfer that would not go in full, and how much of each would, in the product's own unit; none
	// when nothing at all would go, which no validation lets through (StockDone.cpp).
	std::vector<std::pair<st_id, double>> MovesNotAllReady(const Strata::FRecordset& Transfer);
	// The lines with goods past their expiration date that would go if the transfer were validated now: not of what goes
	// back to a vendor or is written off, which is where such goods belong (StockDone.cpp).
	Strata::FRecordset ExpiredLinesOf(const Strata::FRecordset& Transfer);
	// The first part of a validation, inside the caller's transaction: refuses what the user may not see before anyone's rows
	// are waited for, keeps every transfer, its moves and those after them to this work in the order at the top of
	// StockEngine.cpp, confirms the drafts and refuses a transfer of which nothing would go (StockDone.cpp).
	void PrepareToValidate(const Strata::FRecordset& Transfers);

	// Where a line of the move starts by putting what it moves: the move's destination, or, when that is a view, the first
	// place under it that keeps stock and that the user sees (StockPutaway.cpp).
	Strata::FValue PlaceToPutInto(const Strata::FRecordset& Move);
	// Chooses the shelf of each open line of the moves that is still where it started, by the putaway rules of the place
	// the move ends at, and keeps what the shelf may hold: whoever chooses one with a limit waits for the one before,
	// whose lines are counted. The lines of one package go to one shelf. A line no rule has room for stays. For steps that
	// keep the transfers and moves already (LockTransfersThenMoves).
	void PutLinesAway(const Strata::FRecordset& Moves);

	// Odoo's _get_linkable_moves and _prepare_stock_move_vals: the transfer's unfinished move of the product, one holding less
	// than it asks for first, or one made for it, in `Unit` (none: the product's). The transfer is kept by the caller.
	// review: a move made so asks nothing of the transfer's demand, as in Odoo; the lines' quantities are their own
	Strata::FRecordset MoveForProduct(const Strata::FRecordset& Transfer, st_id Product, st_id Unit);

	// How many pieces of a serial product a move gets a line for each of in one step. More stay together on one line, which
	// no validation lets through (GiveLinesTheirLots), rather than fill the server's memory over a slip of the hand.
	inline constexpr double MostPieceLines = 1000;
	// A line of the move holding `Quantity` of its product, in the product's own unit, taken from the quant (none: from
	// where the move starts, a place that keeps no stock).
	Strata::FVals LineFor(const Strata::FRecordset& Move, const Strata::FRecordset& Quant, double Quantity);
	// Whose stock the move takes or brings: the owner it asks for, else its transfer's; none is the company's own.
	Strata::FValue OwnerFor(const Strata::FRecordset& Move);
	// Which stock a move may take, of one that is there (AskedBy) or only planned (StockRules.cpp): one filter for what is
	// reserved and for what is ordered because stock is short.
	struct FStockAsked
	{
		st_id Product = 0, Place = 0, Company = 0;
		st_id Owner = 0;         // 0: the company's own, and that of consignment vendors
		std::vector<st_id> Lots; // those it asks for; none: any
		int64_t Date = 0;        // when it is planned, in microseconds
		bool bAnyAge = false;    // also stock to be gone by then: it goes back to a vendor or is written off
	};
	FStockAsked AskedBy(const Strata::FRecordset& Move);
	// The places under the one a move starts at that it may take from, of those the environment's user sees.
	Strata::FRecordset PlacesToTakeFrom(const Strata::FEnv& Env, st_id Source);
	// The quants of it, whatever they hold, in these places (PlacesToTakeFrom); or those of several products asked for alike.
	Strata::FDomain MayTake(const Strata::FRecordset& Places, const FStockAsked& Asked);
	Strata::FDomain MayTake(const Strata::FRecordset& Places, const FStockAsked& Asked, const std::vector<st_id>& Products);
	// Makes the lines of moves the step keeps already, all with their move, and holds back what each says, in one go.
	Strata::FRecordset MakeHeldLines(const Strata::FEnv& Env, const std::vector<Strata::FVals>& Rows);
	// Makes transfers, none with a number yet, in one go: what the create of each asks and looks for is asked and looked for once.
	Strata::FRecordset MakeTransfers(const Strata::FEnv& Env, const std::vector<Strata::FVals>& Rows);
	// What one step reserves for many moves. The lines wait until a move of a product comes that one of them is of, since what
	// they take is only then written on the quants; so most of a step's lines are made at once.
	class FReservation
	{
	public:
		explicit FReservation(const Strata::FEnv& InEnv);
		void Add(const std::vector<Strata::FVals>& Lines);
		void MakeLines();
		// Before a move of the product reserves: makes the lines that wait if one is of it, or if they are many.
		void MakeLinesOf(st_id Product);
		const Strata::FRecordset& PlacesUnder(st_id Source);
		// Before these moves reserve, each what it wants: looks for what all of them may take in a few questions, and keeps for
		// each the first it will draw on, when that has enough and nobody else keeps it.
		void LookAhead(const std::vector<std::pair<Strata::FRecordset, double>>& Wanting);
		// What was found for the move, in the order of the database; none when it was not looked for.
		[[nodiscard]] const std::vector<Strata::FRecordset>* FoundFor(st_id Move) const;
		[[nodiscard]] bool IsKept(st_id Quant) const
		{
			return Kept.contains(Quant);
		}

		static constexpr size_t MostWaiting = 1000;

	private:
		Strata::FEnv Env;
		std::vector<Strata::FVals> Waiting{};
		std::set<st_id> Products{};                               // of the lines that wait
		std::map<st_id, Strata::FRecordset> Places{};             // by where a move starts
		std::map<st_id, std::vector<Strata::FRecordset>> Ahead{}; // by move
		std::set<st_id> Kept{};                                   // quants
	};
	// Holds back up to `Wanted` (in the product's unit) of the stock under the move's source: gives what it held
	// (StockReserve.cpp).
	double TakeFromStock(FReservation& Reservation, const Strata::FRecordset& Move, double Wanted);
	// Makes the lines of what comes from where no stock is kept, and of a product that is not counted: it is all there
	// (StockReserve.cpp).
	void TakeFromOutside(FReservation& Reservation, const Strata::FRecordset& Move, double Wanted);
	void TakeUncounted(FReservation& Reservation, const Strata::FRecordset& Move, double Wanted);
	// Each of the moves, kept already, holds back what it misses, one after the other in their order (StockReserve.cpp).
	void ReserveEach(const Strata::FRecordset& Moves);
	// While it lives, a move does not follow each line made or changed: the step that makes many has it follow once, at
	// its end (FollowChangedLines).
	class FFollowingLater
	{
	public:
		FFollowingLater() noexcept;
		~FFollowingLater();
		FFollowingLater(const FFollowingLater&) = delete;
		FFollowingLater& operator=(const FFollowingLater&) = delete;
		FFollowingLater(FFollowingLater&&) = delete;
		FFollowingLater& operator=(FFollowingLater&&) = delete;
		static bool IsOn() noexcept;
	};
	// While it lives, the state and quantities written to these records, moves or lines, are the engine's own reckoning: the step
	// has asked the user's right and keeps the records already, and nothing else follows from them, so the write asks nothing again.
	class FWritingOwnFigures
	{
	public:
		explicit FWritingOwnFigures(const Strata::FRecordset& Records) noexcept;
		~FWritingOwnFigures();
		FWritingOwnFigures(const FWritingOwnFigures&) = delete;
		FWritingOwnFigures& operator=(const FWritingOwnFigures&) = delete;
		FWritingOwnFigures(FWritingOwnFigures&&) = delete;
		FWritingOwnFigures& operator=(FWritingOwnFigures&&) = delete;
		// Whether this is that write, and not another one that follows from it or says more.
		static bool IsOf(const Strata::FRecordset& Records, const Strata::FVals& Vals);

	private:
		Strata::FRecordset Written;
		const FWritingOwnFigures* Before; // the write this one is in, if any
	};
	// While it lives, lines made for these moves are only written down: MakeHeldLines checks and holds them back together.
	class FHoldingTogether
	{
	public:
		explicit FHoldingTogether(const Strata::FRecordset& InMoves) noexcept;
		~FHoldingTogether();
		FHoldingTogether(const FHoldingTogether&) = delete;
		FHoldingTogether& operator=(const FHoldingTogether&) = delete;
		FHoldingTogether(FHoldingTogether&&) = delete;
		FHoldingTogether& operator=(FHoldingTogether&&) = delete;
		// The one a line with these values is made in, if any.
		static FHoldingTogether* Of(const Strata::FVals& Vals);
		void Add(const Strata::FRecordset& Line);
		[[nodiscard]] const std::vector<st_id>& Lines() const noexcept
		{
			return Made;
		}

	private:
		Strata::FRecordset Moves;
		FHoldingTogether* Before;
		std::vector<st_id> Made{};
	};
	// Holds back up to `Wanted` of what the moves before this one brought and its siblings did not take (StockReserve.cpp).
	double TakeFromOrigins(FReservation& Reservation, const Strata::FRecordset& Move, double Wanted);
	// Lets go of what an open line holds, up to `Over`: the whole line, or part of it. Gives how much.
	double LetGoOfPart(const Strata::FRecordset& Line, double Over);
	// Lets go of what open lines not picked hold on quants that hold back more than they have, in Odoo's order, and has their
	// moves reserve again. Gives the moves that had brought what is gone for steps pushed on after them, which are to ask for
	// less (StockReserve.cpp).
	Strata::FRecordset FreeOverReserved(const Strata::FEnv& Env, const Strata::FRecordset& Quants, const Strata::FRecordset& Leave);
} // namespace StockEngine
