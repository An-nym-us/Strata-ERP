// The stock engine: what its parts share, the lines that hold back what they take, and the steps of a move that do not
// move stock (confirming, reserving, cancelling, unreserving). Reserving is in StockReserve.cpp, doing in StockDone.cpp.
//
// The order rows are kept in: the names of the transfers' groups a confirmation joins, in name order; then transfers,
// then moves, each by id, with every move the step will change or read (those before and after them: WithWhatTheyRead,
// WithThoseAfter, ValidationReach in StockDone.cpp); then the packages stock moves in, whole trees of them, by id
// (LockPackageTrees); then quants, by id; then the keys of quants still to be made, in key order (AddByKey); then the
// names of shelves with a limit that goods are put away on (StockPutaway.cpp); then the names of batches, then batches, by
// id (StockBatch.cpp). A line's hooks keep its transfer and move
// before the line is written. What does not keep this order is marked `review:` where it is: reserving several moves in
// one step takes quants after quants, and the holds let go of when stock is gone take others' moves after their own
// quants. PostgreSQL ends such a circle by refusing one of the two, whose request is then run again from the start
// (ServerReply.cpp); nothing of it is kept. The order holds within one step: two steps in one transaction (a validation,
// then the confirmation of the moves after it) take group names after quant keys, and are marked where they meet.
#include "StockChain.h"
#include "StockEngineParts.h"
#include "StockLots.h"
#include "StockPackageParts.h"
#include "StockTransferNumber.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockMoves.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Stock"

namespace StockEngine
{
	bool IsAboutZero(double Amount) noexcept
	{
		return std::abs(Amount) < QuantityStep / 2; // untested (< as <=): no quantity kept is exactly half a step
	}
	std::string StateOf(const FRecordset& One)
	{
		return std::string(One.Get("state").AsStr());
	}
	bool IsFinished(const FRecordset& One)
	{
		const std::string State = StateOf(One);
		return State == "done" || State == "cancel";
	}
	FRecordset Unfinished(const FRecordset& Records)
	{
		return Records.Filtered([](const FRecordset& One)
		{ return !IsFinished(One); });
	}
	FValue ValueIn(const FRecordset& One, std::string_view Field)
	{
		return One.IsEmpty() ? FValue() : One.Get(Field);
	}
	st_id IdIn(const FRecordset& One, const std::string_view& Field)
	{
		const FValue Value = ValueIn(One, Field);
		return Value.IsNull() ? 0 : Value.AsInt();
	}
	FValue LinkOrNone(st_id Id) noexcept
	{
		return (Id != 0) ? FValue::Ref(Id) : FValue();
	}

	bool KeepsStock(const FRecordset& Location)
	{
		// Odoo's should_bypass_reservation: these give and take without end. Any other place keeps quants, a view too,
		// where a quant is refused (QuantRows).
		const std::string Usage(Location.Get("usage").AsStr());
		return Usage != "supplier" && Usage != "customer" && Usage != "inventory" && Usage != "production";
	}

	std::string NameForUser(const FEnv& UserEnv, const FRecordset& Record)
	{
		const FRecordset Seen = UserEnv[Record.Model()].Browse({Record.Id()}).Seen();
		// The same words for every record the user may not read: they tell nothing of it.
		return Seen.IsEmpty() ? LOCTEXT("UnreadRecord", "a record you may not read").ToString() : std::string(Base::DisplayName(Seen));
	}

	std::string NamesOf(const FRecordset& Records)
	{
		std::string Names;
		for (const FRecordset&& One : Records)
		{
			Names += (Names.empty() ? "" : ", ") + std::string(Base::DisplayName(One));
		}
		return Names;
	}

	namespace
	{
		// Odoo's parent-of check for products and places: a company's own, or of a company above it, or of none.
		std::vector<st_id> CompanyAndAbove(const FRecordset& Company)
		{
			std::vector<st_id> Ids;
			for (FRecordset At = Company; !At.IsEmpty() && std::ranges::find(Ids, At.Id()) == Ids.end(); At = At.Related("parent_id"))
			{
				Ids.push_back(At.Id());
			}
			return Ids;
		}
		// The companies a linked record is of: a contact may be shared by several (company_ids), the rest are of one or none.
		std::vector<st_id> CompaniesOf(const FRecordset& Linked, bool bContact)
		{
			if (bContact)
			{
				return Linked.Mapped("company_ids").Ids();
			}
			const st_id Company = IdIn(Linked, "company_id");
			return (Company != 0) ? std::vector<st_id>{Company} : std::vector<st_id>{};
		}
	} // namespace

	void RequireOneCompany(const FRecordset& Records, std::initializer_list<std::string_view> Fields)
	{
		const FEnv UserEnv = Records.Env();
		std::string Crossed;
		int Count = 0;
		for (const FRecordset&& Record : Records.Sudo()) // what other records' companies are is read as the system, as in Odoo
		{
			const st_id Own = IdIn(Record, "company_id");
			const std::vector<st_id> OwnAndAbove = CompanyAndAbove(Record.Related("company_id"));
			for (const std::string_view Field : Fields)
			{
				// As Odoo's _check_company_domain: a product, a place or a contact may be of a company above; the rest are of the
				// record's own. A record of no company is everyone's.
				const bool bContact = Field == "owner_id" || Field.ends_with("partner_id");
				const bool bAboveToo = bContact || Field == "product_id" || Field.starts_with("location");
				const auto bFits = [&](st_id Company)
				{ return Company == Own || (bAboveToo && std::ranges::find(OwnAndAbove, Company) != OwnAndAbove.end()); };
				for (const FRecordset&& Linked : Record.Related(Field))
				{
					const std::vector<st_id> Theirs = CompaniesOf(Linked, bContact);
					if (Theirs.empty() || std::ranges::any_of(Theirs, bFits))
					{
						continue;
					}
					// untested: no test crosses more than five; the message names the first five, as Odoo's
					if (++Count <= 5)
					{
						Crossed += FLocText::Format(LOCTEXT("CompanyCrossed", "\n- \"{0}\" belongs to company \"{1}\" while \"{2}\" ({3}) belongs to another company."), NameForUser(UserEnv, Record), NameForUser(UserEnv, Record.Related("company_id")), std::string(Field), NameForUser(UserEnv, Linked));
					}
				}
			}
		}
		if (Count > 0)
		{
			throw FError(FLocText::Format(LOCTEXT("CompanyCrossover", "Uh-oh! You've got some company inconsistencies here:{0}\nTo avoid a mess, no company crossover is allowed!"), Crossed));
		}
	}
	namespace
	{
		thread_local int GRelabelling = 0;
	} // namespace
	// review: guards let writes pass on the whole thread while this is on: that nothing else is written meanwhile, by another app's hook
	FRelabellingUnits::FRelabellingUnits() noexcept
	{
		++GRelabelling;
	}
	FRelabellingUnits::~FRelabellingUnits()
	{
		--GRelabelling;
	}
	bool FRelabellingUnits::IsOn() noexcept
	{
		return GRelabelling > 0;
	}

	void RequireMovesOfOneCompany(const FRecordset& Moves)
	{
		RequireOneCompany(Moves, {"product_id", "location_id", "picking_id", "picking_type_id", "restrict_partner_id"});
		RequireOneCompany(Moves.Mapped("picking_id"), {"location_id", "location_dest_id", "picking_type_id", "partner_id", "owner_id", "backorder_id"});
	}
	namespace
	{
		[[noreturn]] void RefuseOutOfReach()
		{
			throw FAccessError(LOCTEXT("OutOfReach", "This step works on records that do not exist, or that you may not read."));
		}
	} // namespace
	void RequireSeen(const FRecordset& Records)
	{
		if (!(Records - Records.Seen()).IsEmpty())
		{
			RefuseOutOfReach();
		}
	}
	namespace
	{
		// The records a value written to a link names: one, a list, or those Odoo's commands link, take out, set, change
		// or delete (a record a command makes is asked by its own model's create).
		std::vector<st_id> IdsNamedBy(const FValue& Value)
		{
			std::vector<st_id> Given;
			if (Value.Raw.type == ST_COMMANDS)
			{
				for (const st_command& Command : Detail::CommandsIn(Value.Raw))
				{
					if (Command.op == ST_CMD_SET)
					{
						const auto Listed = Detail::ListOf(Command.ids, Command.n);
						Given.insert(Given.end(), Listed.begin(), Listed.end());
					}
					else if (Command.op != ST_CMD_CREATE && Command.op != ST_CMD_CLEAR)
					{
						Given.push_back(Command.id);
					}
				}
				return Given;
			}
			for (uint32_t Index = 0; Index < Value.Count(); ++Index)
			{
				Given.push_back(Value.IdAt(Index));
			}
			if (!Value.IsIds() && !Value.IsNull())
			{
				Given.push_back(Value.AsInt());
			}
			return Given;
		}
	} // namespace

	// review: the links to ask about are lists kept by hand: each against all the links its model has, other apps' included
	void RequireGivenSeen(const FEnv& UserEnv, const FVals& Vals, TListView<const std::pair<std::string_view, std::string_view>> Links)
	{
		for (const auto& Link : Links)
		{
			const std::string_view Field = Link.first;
			const std::string_view Model = Link.second;
			const std::vector<st_id> Given = IdsNamedBy(Vals.Has(Field) ? Vals.Get(Field) : FValue());
			if (Given.empty())
			{
				continue;
			}
			if (UserEnv.Sudo()[Model].Browse(Given).Exists().Ids().size() < Given.size())
			{
				RefuseOutOfReach();
			}
			const FRecordset Seen = UserEnv[Model].Browse(Given);
			Model == "stock.move" ? RequirePlacesSeen(Seen) : RequireSeen(Seen);
		}
	}
	void TakeStartingLinks(const FRecordset& Model, FVals& Vals, TListView<const std::pair<std::string_view, std::string_view>> Links)
	{
		for (const auto& Link : Links)
		{
			const std::string_view Field = Link.first;
			if (Vals.Has(Field) || Model.Env().Context("default_" + std::string(Field)).IsNull())
			{
				continue;
			}
			const FVals Start = Base::DefaultGet(Model); // which leaves out what the person may not fill in
			if (Start.Has(Field))
			{
				Vals.Set(Field, Start.Get(Field));
			}
		}
		RequireGivenSeen(Model.Env(), Vals, Links);
	}
	void RequirePlacesSeen(const FRecordset& Records)
	{
		RequireSeen(Records);
		for (const std::string_view Link : {"picking_id", "location_id", "location_dest_id"})
		{
			RequireSeen(AllLinked(Records, Link));
		}
	}
	void RequireMayChange(const FRecordset& Records)
	{
		RequireSeen(Records);
		if (!Records.IsEmpty())
		{
			Records.CheckAccess(EPerm::Write);
		}
	}
	void RequireMayChangeMoves(const FRecordset& Moves)
	{
		RequireMayChange(Moves); // untested (without it): the engine writes moves as the user, who is refused there too, only later
		Moves.Env()["stock.move.line"].CheckAccess(EPerm::Write);
	}
	void RequireMayChangeTransfers(const FRecordset& Transfers)
	{
		RequireMayChange(Transfers);
		RequireMayChangeMoves(AllLinked(Transfers, "move_ids"));
	}
	FRecordset AllLinked(const FRecordset& Records, std::string_view Link)
	{
		const FRecordset All = Records.Sudo().Mapped(Link);
		return Records.Env()[All.Model()].Browse(All.Ids());
	}

	double InProductUnit(const FRecordset& One, double Quantity, bool bOutOf)
	{
		// A line that is being filled in may have no product yet.
		const FRecordset Unit = One.Related("uom_id");
		const FRecordset ProductUnit = One.Mapped("product_id.uom_id");
		// untested: the same unit converts to the same amount, by a longer way
		if (Unit.IsEmpty() || ProductUnit.IsEmpty() || Unit.Id() == ProductUnit.Id())
		{
			return Quantity;
		}
		return bOutOf ? Cast<FUnitOfMeasure>(ProductUnit).ComputeQuantity(Quantity, Unit, false) : Cast<FUnitOfMeasure>(Unit).ComputeQuantity(Quantity, ProductUnit, false);
	}
	std::pair<st_id, double> InMoveUnitIfExact(const FRecordset& Move, double ProductQuantity)
	{
		const FRecordset Unit = Move.Related("uom_id");
		const FRecordset ProductUnit = Move.Related("product_id").Related("uom_id");
		if (Unit.Id() == ProductUnit.Id())
		{
			return {Unit.Id(), ProductQuantity};
		}
		const double InUnit = Cast<FUnitOfMeasure>(ProductUnit).ComputeQuantity(ProductQuantity, Unit, true);
		const double Back = Cast<FUnitOfMeasure>(Unit).ComputeQuantity(InUnit, ProductUnit, false);
		return IsAboutZero(Back - ProductQuantity) ? std::make_pair(Unit.Id(), InUnit) : std::make_pair(ProductUnit.Id(), ProductQuantity);
	}

	FQuantKey KeyOfLine(const FRecordset& Line, bool bDestination)
	{
		return {.Product = IdIn(Line, "product_id"), .Location = IdIn(Line, bDestination ? "location_dest_id" : "location_id"), .Lot = IdIn(Line, "lot_id"), .Package = IdIn(Line, bDestination ? "result_package_id" : "package_id"), .Owner = IdIn(Line, "owner_id")};
	}
	FQuantKey KeyOfQuant(const FRecordset& Quant)
	{
		return {.Product = IdIn(Quant, "product_id"), .Location = IdIn(Quant, "location_id"), .Lot = IdIn(Quant, "lot_id"), .Package = IdIn(Quant, "package_id"), .Owner = IdIn(Quant, "owner_id")};
	}
	FQuantChanges HeldBy(const FRecordset& Lines, double Sign)
	{
		FQuantChanges Changes;
		for (const FRecordset&& Line : Lines.Sudo())
		{
			if (CountsStock(Line, "location_id"))
			{
				Changes[KeyOfLine(Line, false)].Reserved += Sign * Line.Get("quantity_held").AsFloat();
			}
		}
		return Changes;
	}
	double FreeIn(const FRecordset& Quant)
	{
		return Quant.Get("quantity").AsFloat() - Quant.Get("reserved_quantity").AsFloat();
	}
	FDomain KeyDomain(const FQuantKey& Key)
	{
		return FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Key.Product)}, {.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Key.Location)}, {.Field = "lot_id", .OperatorCode = ST_EQ, .Value = LinkOrNone(Key.Lot)}, {.Field = "package_id", .OperatorCode = ST_EQ, .Value = LinkOrNone(Key.Package)}, {.Field = "owner_id", .OperatorCode = ST_EQ, .Value = LinkOrNone(Key.Owner)}};
	}
	// speed: one search for each quant the lines take from
	FQuantChanges HoldWhatIsFree(const FRecordset& Lines, const FQuantChanges& Released)
	{
		FQuantChanges Holds;
		FQuantChanges Keys = Released;
		for (const FRecordset&& Line : Lines.Sudo())
		{
			if (CountsStock(Line, "location_id"))
			{
				Keys[KeyOfLine(Line, false)];
			}
		}
		TakeQuantsInIdOrder(Lines.Env(), Keys);
		std::map<FQuantKey, double> Free;
		for (const auto& [Key, Change] : Keys)
		{
			const FRecordset Quant = Base::Search(Lines.Env().Sudo()["stock.quant"], KeyDomain(Key).Limit(1));
			Free[Key] = (Quant.IsEmpty() ? 0.0 : FreeIn(Quant)) - Change.Reserved; // what is let go of is free again
		}
		for (const FRecordset&& Line : Lines.Sudo())
		{
			double Held = 0;
			if (CountsStock(Line, "location_id"))
			{
				const FQuantKey Key = KeyOfLine(Line, false);
				Held = std::clamp(Line.Get("quantity_product_uom").AsFloat(), 0.0, std::max(Free[Key], 0.0));
				Free[Key] -= Held;
				Holds[Key].Reserved += Held;
			}
			if (!IsAboutZero(Held - Line.Get("quantity_held").AsFloat()))
			{
				Base::Write(Line, Line.Env().Vals({{"quantity_held", FValue(Held)}}));
			}
		}
		return Holds;
	}
	void AddChanges(FQuantChanges& Into, const FQuantChanges& More)
	{
		for (const auto& [Key, Change] : More)
		{
			FQuantChange& Sum = Into[Key];
			Sum.Quantity += Change.Quantity;
			Sum.Reserved += Change.Reserved;
			Sum.CameIn = (Sum.CameIn != 0) && (Change.CameIn != 0) ? std::min(Sum.CameIn, Change.CameIn) : Sum.CameIn + Change.CameIn;
		}
	}

	namespace
	{
		// The rows that add `Changes` to the quants, in key order, leaving out the keys that change nothing.
		std::vector<FVals> QuantRows(const FEnv& Env, const FQuantChanges& Changes)
		{
			std::vector<FVals> Rows;
			const FRecordset Places = Env.Sudo()["stock.location"];
			for (const auto& [Key, Change] : Changes)
			{
				if (IsAboutZero(Change.Quantity) && IsAboutZero(Change.Reserved))
				{
					continue;
				}
				const FRecordset Place = Places.Browse({Key.Location});
				if (Place.Get("usage").AsStr() == "view") // Odoo's check on quants: a view only groups other places
				{
					throw FError(FLocText::Format(LOCTEXT("ViewLocation", "You cannot take products from or deliver products to a location of type \"view\" ({0})."), NameForUser(Env, Place)));
				}
				// A quant is of the company of its place, as in Odoo: none for a place every company shares.
				const FValue Company = Place.Get("company_id");
				Rows.push_back(Env.Vals({{"product_id", FValue::Ref(Key.Product)}, {"location_id", FValue::Ref(Key.Location)}, {"lot_id", LinkOrNone(Key.Lot)}, {"package_id", LinkOrNone(Key.Package)}, {"owner_id", LinkOrNone(Key.Owner)}, {"company_id", Company}, {"quantity", FValue(Change.Quantity)}, {"reserved_quantity", FValue(Change.Reserved)}, {"in_date", FValue((Change.CameIn != 0) ? FDatetimeValue{Change.CameIn} : Now())}}));
			}
			return Rows;
		}
		// As Odoo's incoming date: a quant given stock is as old as the oldest of it, one that was empty as what it was
		// given.
		void KeepOldestDate(const FRecordset& Quants, const FQuantChanges& Changes)
		{
			for (const FRecordset&& Quant : Quants)
			{
				const FQuantChange& Change = Changes.at(KeyOfQuant(Quant));
				if (Change.Quantity < QuantityStep / 2) // untested (< as <=): no stock is given by exactly half a step
				{
					continue;
				}
				const FValue Had = Quant.Get("in_date");
				const FDatetimeValue Came = (Change.CameIn != 0) ? FDatetimeValue{Change.CameIn} : Now();
				const bool bWasEmpty = Had.IsNull() || Quant.Get("quantity").AsFloat() - Change.Quantity < QuantityStep / 2;
				if (bWasEmpty ? Had.IsNull() || Had.AsDatetime().Micros != Came.Micros : Came.Micros < Had.AsDatetime().Micros)
				{
					Base::Write(Quant, Quant.Env().Vals({{"in_date", FValue(Came)}}));
				}
			}
		}
	} // namespace

	// speed: every quant of the products at the places is read to find those of the keys
	void TakeQuantsInIdOrder(const FEnv& Env, const FQuantChanges& Changes)
	{
		std::vector<st_id> Products;
		std::vector<st_id> Places;
		for (const auto& [Key, Change] : Changes)
		{
			Products.push_back(Key.Product);
			Places.push_back(Key.Location);
		}
		const FRecordset Quants = Base::Search(Env.Sudo()["stock.quant"], FDomain{{.Field = "product_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Products)}, {.Field = "location_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Places)}});
		Quants.Filtered([&](const FRecordset& Quant)
		{ return Changes.contains(KeyOfQuant(Quant)); })
			.LockForChange();
	}
	// review: each quant key changed keeps a name (an advisory lock of PostgreSQL) to the commit, as each transfer group
	// does (PutInTransfers): a step keeps one for each place, product, lot, package and owner its lines take from or
	// put into, all in the lock table PostgreSQL shares between connections (ROADMAP 628)
	FRecordset ApplyToQuants(const FEnv& Env, const FQuantChanges& Changes)
	{
		// Quants are the engine's alone (users only read them). Who may move this stock was asked of the moves and lines:
		// the user may change them (their rights and rules) and see the places they start and end at (RequirePlacesSeen).
		TakeQuantsInIdOrder(Env, Changes);
		const FRecordset Quants = Env.Sudo()["stock.quant"].AddByKey({"product_id", "location_id", "lot_id", "package_id", "owner_id"}, {"quantity", "reserved_quantity"}, QuantRows(Env, Changes));
		KeepOldestDate(Quants, Changes);
		return Quants;
	}

	void LockTransfersThenMoves(const FRecordset& Moves)
	{
		// Kept as the system: who may change them is asked by each step, as the user.
		Moves.Sudo().Mapped("picking_id").LockForChange();
		Moves.Sudo().LockForChange();
	}
	FRecordset WithWhatTheyRead(const FRecordset& Moves)
	{
		const FRecordset Together = Moves.Sudo().Mapped("move_orig_ids").Mapped("move_dest_ids");
		return Moves.Sudo() | Together | Together.Mapped("move_orig_ids");
	}
	FRecordset WithThoseAfter(const FRecordset& Moves)
	{
		FRecordset All = Moves.Sudo();
		for (FRecordset Step = All; !Step.IsEmpty();)
		{
			Step = Step.Mapped("move_dest_ids") - All;
			All = All | Step;
		}
		return All;
	}
	// The engine's own reckoning, read as the system: what a move waits for and holds, and the state of a transfer, are
	// of all its records, whoever may see them.
	// review: the moves before are read, not kept: one finished or cancelled by another request in between is seen
	// as it was, and the state given here may be one step behind until that move's own step follows its moves after
	bool HasOpenOrigins(const FRecordset& Move)
	{
		return !Unfinished(Move.Sudo().Related("move_orig_ids")).IsEmpty();
	}
	bool LacksItsSupply(const FRecordset& Move)
	{
		const FRecordset Read = Move.Sudo();
		return Read.Get("procure_method").AsStr() == "make_to_order" && Read.Related("move_orig_ids").IsEmpty() && KeepsStock(Read.Related("location_id"));
	}
	double HeldForMove(const FRecordset& Move)
	{
		double Held = 0;
		for (const FRecordset&& Line : Move.Sudo().Related("move_line_ids"))
		{
			Held += Line.Get("quantity_product_uom").AsFloat();
		}
		return Held;
	}

	// speed: one write for each move; a write for all of them at once, by state, if a large transfer shows it
	void FollowLines(const FRecordset& Moves)
	{
		for (const FRecordset&& Move : Moves)
		{
			// A done move after a cancelled one, its chain link let go of, stays done (and its lines may not change).
			if (IsFinished(Move) || StateOf(Move) == "draft")
			{
				continue;
			}
			const double Held = HeldForMove(Move);
			const double Demand = Move.Get("product_qty").AsFloat();
			const char* State = "confirmed";
			if (Held > Demand - (QuantityStep / 2))
			{
				State = "assigned";
			}
			else if (!IsAboutZero(Held))
			{
				State = "partially_available";
			}
			else if (HasOpenOrigins(Move) || LacksItsSupply(Move))
			{
				State = "waiting";
			}
			Base::Write(Move, Move.Env().Vals({{"quantity", FValue(InProductUnit(Move, Held, true))}, {"state", State}}));
		}
	}

	namespace
	{
		// A transfer's state from its moves, as Odoo's: draft while one is, done or cancelled when all are; else ready when
		// one move is (all, when it ships everything at once), waiting when every move waits for another, and waiting for
		// stock otherwise.
		std::string StateFromMoves(const FRecordset& Transfer)
		{
			const FRecordset Moves = Transfer.Sudo().Related("move_ids");
			const FRecordset Open = Unfinished(Moves);
			if (!Moves.Filtered([](const FRecordset& Move)
			{ return StateOf(Move) == "draft"; })
			         .IsEmpty())
			{
				return "draft";
			}
			if (Open.IsEmpty())
			{
				return Moves.Filtered([](const FRecordset& Move)
				{ return StateOf(Move) == "done"; })
				               .IsEmpty()
				           ? "cancel"
				           : "done";
			}
			const auto Count = [&](std::initializer_list<std::string_view> States)
			{
				return Open.Filtered([&](const FRecordset& Move)
				{ return std::ranges::find(States, StateOf(Move)) != States.end(); })
				    .Ids()
				    .size();
			};
			const size_t Ready = Count({"assigned"});
			const size_t Some = Count({"assigned", "partially_available"});
			const bool bAllAtOnce = std::string(Transfer.Get("move_type").AsStr()) == "one";
			if (bAllAtOnce ? Ready == Open.Ids().size() : Some > 0)
			{
				return "assigned";
			}
			return Count({"waiting"}) == Open.Ids().size() ? "waiting" : "confirmed";
		}
	} // namespace

	void FollowMoves(const FRecordset& Transfers)
	{
		for (const FRecordset&& Transfer : Transfers)
		{
			const std::string State = StateFromMoves(Transfer);
			if (State != StateOf(Transfer)) // untested (always so): the same state written again only costs a write
			{
				FVals Values = Transfer.Env().Vals({{"state", FValue(std::string_view(State))}});
				if (State == "done")
				{
					Values.Set("date_done", FValue(Now()));
				}
				Base::Write(Transfer, Values);
			}
		}
	}
	namespace
	{
		thread_local int GFollowingLater = 0;
	} // namespace
	FFollowingLater::FFollowingLater() noexcept
	{
		++GFollowingLater;
	}
	FFollowingLater::~FFollowingLater()
	{
		--GFollowingLater;
	}
	bool FFollowingLater::IsOn() noexcept
	{
		return GFollowingLater > 0;
	}
	void FollowChangedLines(const FRecordset& Moves)
	{
		if (FFollowingLater::IsOn())
		{
			return;
		}
		FollowLines(Moves);
		FollowMoves(Moves.Mapped("picking_id"));
	}
	void BreakChainLink(const FRecordset& After, st_id Before)
	{
		FVals Values = After.Env().Vals({{"move_orig_ids", FValue::Ids(&Before, 1, ST_IDS_REMOVE)}});
		if (!IsFinished(After)) // a done one keeps how it was supplied
		{
			Values.Set("procure_method", "make_to_stock");
		}
		Base::Write(After, Values);
		FollowChangedLines(After);
	}
} // namespace StockEngine

using namespace StockEngine;

// ---- the lines hold back what they take ----

void FStockMoveLine::ComputeProductQty_Implementation()
{
	for (const FStockMoveLine& Line : *this)
	{
		Line.QuantityProductUom = InProductUnit(Line, Line.Quantity.Get());
	}
}

namespace
{
	// A done move's stock was moved: what its lines say is not changed, a move back corrects it (the owner, 2026-12-19).
	// Nor is a line given to such a move, or taken from one.
	void RefuseFinishedMoves(const FRecordset& Moves)
	{
		if (!Moves.Filtered(&IsFinished).IsEmpty())
		{
			throw FError(LOCTEXT("FinishedLine", "The lines of a done or cancelled move are not changed: what was moved is corrected by a move back."));
		}
	}
	// A line is of its move's product: the move, its transfer and what follows from them say what left, the line what the
	// stock lost.
	void RefuseLinesOfOtherProduct(const FRecordset& Lines)
	{
		const FRecordset Other = Lines.Sudo().Filtered([](const FRecordset& Line)
		{ return !Line.Get("move_id").IsNull() && IdIn(Line.Related("move_id"), "product_id") != IdIn(Line, "product_id"); });
		if (!Other.IsEmpty())
		{
			throw FError(LOCTEXT("LineOfOtherProduct", "This line is of another product than its move: add a line to the transfer for the other product instead."));
		}
	}
	// A record given in the values, if it is there, whoever may see it.
	FRecordset LinkedIn(const FRecordset& Lines, const FVals& Vals, std::string_view Field, std::string_view Model)
	{
		const bool bGiven = Vals.Has(Field) && !Vals.Get(Field).IsNull();
		return Lines.Env().Sudo()[Model].Browse(bGiven ? std::vector<st_id>{Vals.Get(Field).AsInt()} : std::vector<st_id>{}).Exists();
	}
	// What a move or line is given to be in, from and to, of, by and after: a link to what the user may not read is
	// refused as one to what is not there, so that nothing out of their sight is tied to their records.
	constexpr auto MoveLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"move_id", "stock.move"}, {"picking_id", "stock.picking"}, {"location_id", "stock.location"}, {"location_dest_id", "stock.location"}, {"location_final_id", "stock.location"}, {"picking_type_id", "stock.picking.type"}, {"package_id", "stock.package"}, {"result_package_id", "stock.package"}, {"rule_id", "stock.rule"}, {"warehouse_id", "stock.warehouse"}, {"route_ids", "stock.route"}, {"origin_returned_move_id", "stock.move"}, {"move_orig_ids", "stock.move"}, {"move_dest_ids", "stock.move"}, {"company_id", "res.company"}, {"product_id", "product.product"}, {"lot_id", "stock.lot"}, {"restrict_lot_ids", "stock.lot"}, {"owner_id", "res.partner"}, {"partner_id", "res.partner"}, {"restrict_partner_id", "res.partner"}});
	// The moves the lines are of and those the values give them, and their transfers, kept before the lines are written:
	// writing a line reads the rows it links to, and quants come after both (the order at the top). Read as the system to
	// be kept, then asked of the user: a move they may not see is not theirs to give lines to or take them from. Gives the
	// moves, as the system.
	FRecordset KeepLinesMoves(const FRecordset& Lines, const FVals& Vals)
	{
		const FRecordset Moves = Lines.Sudo().Mapped("move_id") | LinkedIn(Lines, Vals, "move_id", "stock.move");
		RequireSeen(Lines.Env()["stock.move"].Browse(Moves.Ids())); // asked before anyone's rows are waited for
		(Moves.Mapped("picking_id") | Lines.Sudo().Mapped("picking_id") | LinkedIn(Lines, Vals, "picking_id", "stock.picking")).LockForChange();
		Moves.LockForChange();
		return Moves;
	}
} // namespace

namespace StockEngine
{
	FRecordset MoveForProduct(const FRecordset& Transfer, st_id Product, st_id Unit)
	{
		const FRecordset Moves = Unfinished(AllLinked(Transfer, "move_ids")).Filtered([&](const FRecordset& Move)
		{ return IdIn(Move, "product_id") == Product; });
		const FRecordset Short = Moves.Filtered([](const FRecordset& Move)
		{ return HeldForMove(Move) < Move.Get("product_qty").AsFloat() - (QuantityStep / 2); });
		const FRecordset Chosen = !Short.IsEmpty() ? Short : Moves;
		FRecordset Made;
		if (!Chosen.IsEmpty())
		{
			Made = Chosen.Browse({Chosen.Ids().front()});
			return Made;
		}
		const FEnv Env = Transfer.Env();
		Made = Base::Create(Env["stock.move"], Env.Vals({{"product_id", FValue::Ref(Product)}, {"product_uom_qty", FValue(0.0)}, {"uom_id", FValue::Ref((Unit != 0) ? Unit : IdIn(Env.Sudo()["product.product"].Browse({Product}), "uom_id"))}, {"location_id", Transfer.Get("location_id")}, {"location_dest_id", Transfer.Get("location_dest_id")}, {"picking_id", FValue::Ref(Transfer.Id())}, {"picking_type_id", Transfer.Get("picking_type_id")}, {"company_id", Transfer.Get("company_id")}, {"partner_id", Transfer.Get("partner_id")}, {"date", FValue(Now())}}));
		if (StateOf(Transfer) != "draft")
		{
			Cast<FStockMove>(Made).ActionConfirm();
		}
		return Made;
	}
} // namespace StockEngine

namespace
{
	// A done or cancelled transfer given to a move or a line is refused: what was moved would open again. The transfer is
	// kept before its state is read (the caller keeps it first where it keeps others).
	void RefuseFinishedTransferGiven(const FEnv& UserEnv, const FVals& Vals)
	{
		if (!Vals.Has("picking_id") || Vals.Get("picking_id").IsNull())
		{
			return;
		}
		const FRecordset Transfer = UserEnv.Sudo()["stock.picking"].Browse({Vals.Get("picking_id").AsInt()});
		Transfer.LockForChange();
		if (IsFinished(Transfer))
		{
			throw FError(LOCTEXT("FinishedTransferGiven", "A done or cancelled transfer is not given moves or lines: what was moved is corrected by a move back."));
		}
	}

	// A line given a transfer but no move joins a move of its product there (MoveForProduct).
	// A line with neither is refused: nothing would ever let go of what it holds back. One for a done or cancelled
	// transfer is refused too, as its move would open it again (RefuseFinishedTransferGiven).
	void GiveLineAMove(const FRecordset& Lines, FVals& Vals)
	{
		if (Vals.Has("move_id") && !Vals.Get("move_id").IsNull())
		{
			return;
		}
		if (!Vals.Has("picking_id") || Vals.Get("picking_id").IsNull())
		{
			throw FError(LOCTEXT("LineWithoutMove", "A stock line belongs to a move: give it a move, or a transfer to find or make one in."));
		}
		RefuseFinishedTransferGiven(Lines.Env(), Vals);
		const FRecordset Transfer = Lines.Env()["stock.picking"].Browse({Vals.Get("picking_id").AsInt()});
		const FRecordset Move = MoveForProduct(Transfer, Vals.Get("product_id").AsInt(), Vals.Has("uom_id") ? Vals.Get("uom_id").AsInt() : 0);
		Vals.Set("move_id", FValue::Ref(Move.Id()));
	}
} // namespace

FRecordset FStockMoveLine::HoldOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, MoveLinks);
	FRecordset Made;
	Env().Atomic([&]
	{
		GiveLineAMove(*this, Vals);
		KeepLinesMoves(*this, Vals);
		RefuseFinishedTransferGiven(Env(), Vals);
		Made = Super(Vals);
		RefuseFinishedMoves(Made.Mapped("move_id"));
		RequirePlacesSeen(Made);
		RefuseLinesOfOtherProduct(Made);
		ApplyToQuants(Env(), HoldWhatIsFree(Made, {}));
		FollowChangedLines(Made.Mapped("move_id"));
	});
	return Made;
}

// What the lines held before and what they hold after go to the quants together, in one step, after their moves and
// transfers are kept (the order at the top). Where a line goes holds nothing, but is checked as where it comes from; the
// transfer it is given is kept and checked as well.
namespace
{
	bool GivesAny(const FVals& Vals, TListView<const std::string_view> Fields)
	{
		return std::ranges::any_of(Fields, [&](std::string_view Field)
		{ return Vals.Has(Field); });
	}
	// What says what a line moved or holds back: not changed once its move is done or cancelled (RefuseFinishedMoves).
	constexpr auto LineFrozenOnceDone = std::to_array<std::string_view>({"quantity", "uom_id", "product_id", "location_id", "lot_id", "package_id", "owner_id", "move_id", "location_dest_id", "picking_id", "result_package_id", "lot_name", "picked", "date", "company_id", "quantity_held", "expiration_date", "consigned_quantity", "inspection_result"});
	// Of those, what decides what it holds back.
	constexpr auto LineHolding = std::to_array<std::string_view>({"quantity", "uom_id", "product_id", "location_id", "lot_id", "package_id", "owner_id", "move_id", "location_dest_id", "picking_id"});
} // namespace

bool FStockMoveLine::HoldOnWrite_Implementation(FSuper Super, FVals Vals)
{
	if (FRelabellingUnits::IsOn())
	{
		return Super(Vals);
	}
	// What the lines are and are given is asked of the user before anyone's rows are waited for, and again after.
	RequirePlacesSeen(*this);
	RequireGivenSeen(Env(), Vals, MoveLinks);
	if (!GivesAny(Vals, LineFrozenOnceDone))
	{
		return Super(Vals);
	}
	if (Vals.Has("move_id") && Vals.Get("move_id").IsNull())
	{
		throw FError(LOCTEXT("LineWithoutMove", "A stock line belongs to a move: give it a move, or a transfer to find or make one in."));
	}
	bool bDone = false;
	Env().Atomic([&]
	{
		RefuseFinishedMoves(KeepLinesMoves(*this, Vals)); // the moves the lines leave, and the one they go to, as kept
		RefuseFinishedTransferGiven(Env(), Vals);
		if (!GivesAny(Vals, LineHolding))
		{
			bDone = Super(Vals);
			return;
		}
		const FQuantChanges Released = HeldBy(*this, -1);
		const FRecordset Before = Mapped("move_id");
		bDone = Super(Vals);
		RequirePlacesSeen(*this);
		RefuseLinesOfOtherProduct(*this);
		FQuantChanges Changes = Released;
		AddChanges(Changes, HoldWhatIsFree(*this, Released));
		ApplyToQuants(Env(), Changes);
		FollowChangedLines(Before | Mapped("move_id"));
	});
	return bDone;
}

bool FStockMoveLine::HoldOnUnlink_Implementation(FSuper Super)
{
	RequirePlacesSeen(*this);
	bool bDone = false;
	Env().Atomic([&]
	{
		RefuseFinishedMoves(KeepLinesMoves(*this, Env().Vals({})));
		const FQuantChanges Changes = HeldBy(*this, -1);
		const FRecordset Moves = Mapped("move_id");
		bDone = Super();
		ApplyToQuants(Env(), Changes);
		FollowChangedLines(Moves.Exists());
	});
	return bDone;
}

// ---- the moves ----

namespace
{
	bool IsReservable(const FRecordset& Move)
	{
		const std::string State = StateOf(Move);
		return State == "confirmed" || State == "partially_available" || State == "waiting";
	}
} // namespace

bool StockEngine::ReservesByItself(const FRecordset& Move)
{
	const FRecordset Type = Move.Related("picking_type_id");
	const FValue Day = Move.Get("reservation_date");
	return Type.IsEmpty() || std::string(Type.Get("reservation_method").AsStr()) == "at_confirm" || (!Day.IsNull() && Day.AsDate() <= FDateValue::Today());
}

void FStockMove::ComputeProductQty_Implementation()
{
	for (const FStockMove& Move : *this)
	{
		Move.ProductQty = InProductUnit(Move, Move.ProductUomQty.Get());
	}
}

void FStockMove::ActionConfirm_Implementation()
{
	RequirePlacesSeen(*this);
	const FRecordset Asked = FRecordset::Filtered([](const FRecordset& Move)
	{ return StateOf(Move) == "draft"; });
	RequireMovesOfOneCompany(Asked);
	Env().Atomic([&]
	{
		// Kept with what those that reserve at once, and a transfer's button, read.
		const auto [Drafts, Chained] = JoinAndChain(Asked, WithWhatTheyRead(*this));
		for (const FRecordset& Moves : {Drafts, Chained})
		{
			// Waiting for another move, for stock, or holding what lines made by hand on the draft hold: its lines say which.
			Base::Write(Moves, Env().Vals({{"state", "confirmed"}}));
			FollowLines(Moves);
			FollowMoves(Moves.Mapped("picking_id"));
		}
		for (const FRecordset& Moves : {Drafts, Chained})
		{
			// One that lines made by hand on the draft fill takes nothing more, but is put away as the others are.
			Cast<FStockMove>(Moves.Filtered([](const FRecordset& Move)
			{ const std::string Now = StateOf(Move); return (Now == "confirmed" || Now == "assigned") && ReservesByItself(Move); }))
				.ActionAssign();
		}
		// Every transfer of the confirmation is made here, those of the chained moves among them, filled, given its state
		// and reserved.
	});
}

void FStockMove::ActionAssign_Implementation()
{
	RequirePlacesSeen(*this);
	Env().Atomic([&]
	{
		// What each move holds is read again as it is now. The moves before them are kept too, with the others they bring
		// to, so that two after the same one read what it brought one after the other, and a validation of it (which keeps
		// the moves after it) waits.
		LockTransfersThenMoves(WithWhatTheyRead(*this));
		const FRecordset Open = FRecordset::Filtered(&IsReservable);
		for (const FRecordset&& Move : Open)
		{
			const double Missing = Move.Get("product_qty").AsFloat() - HeldForMove(Move);
			if (Missing < QuantityStep / 2 || LacksItsSupply(Move)) // untested (< as <=): nothing is missing by exactly half a step
			{
				continue;
			}
			if (!KeepsStock(Move.Related("location_id"))) // a vendor, a customer, a count: what comes from there is all there
			{
				TakeFromOutside(Move, Missing);
			}
			else if (!CountsStock(Move, "location_id"))
			{
				TakeUncounted(Move, Missing);
			}
			else if (!Move.Sudo().Related("move_orig_ids").IsEmpty())
			{
				TakeFromOrigins(Move, Missing);
			}
			else
			{
				TakeFromStock(Move, Missing);
			}
		}
		KeepWholePackages(Open.Mapped("picking_id"));
		// Those filled by hand too: a line picked, or sent to a shelf already, stays where it goes.
		PutLinesAway(Unfinished(*this).Filtered([](const FRecordset& Move)
		{ return StateOf(Move) != "draft"; }));
		FollowLines(Open);
		FollowMoves(Open.Mapped("picking_id"));
	});
}

namespace
{
	// Refuses when one of the moves is done, in these words.
	void RefuseDoneMoves(const FRecordset& Moves, const FLocText& Words)
	{
		if (!Moves.Filtered([](const FRecordset& Move)
		{ return StateOf(Move) == "done"; })
		         .IsEmpty())
		{
			throw FError(Words);
		}
	}
} // namespace

void FStockMove::DoUnreserve_Implementation()
{
	RequirePlacesSeen(*this);
	Env().Atomic([&]
	{
		LockTransfersThenMoves(*this);
		RefuseDoneMoves(*this, LOCTEXT("UnreserveDone", "Stock that was moved is not held back any more: a done move cannot be unreserved."));
		// Lines picked by hand stay; each other line's unlink lets go of what it held, and its move and transfer follow.
		// A cancelled move has none.
		// Every line, whoever may see it: each one's unlink asks the user's right to it (RequirePlacesSeen).
		Base::Unlink(AllLinked(*this, "move_line_ids").Filtered([](const FRecordset& Line)
		{ return !Line.Get("picked").AsBool(); }));
	});
}

void FStockMove::ActionCancel_Implementation()
{
	RequirePlacesSeen(*this);
	RefuseHiddenAfter(*this, *this); // before anyone's rows are waited for
	Env().Atomic([&]
	{
		const FRecordset Reach = CancelReach(*this);
		LockTransfersThenMoves(Reach);
		// The quants all their open lines hold back at, in one step before the first is let go of: a cancel along the chain
		// lets go level by level, and would take them in that order.
		TakeQuantsInIdOrder(Env(), HeldBy(AllLinked(Unfinished(Reach), "move_line_ids"), -1));
		RefuseDoneMoves(*this, LOCTEXT("CancelDone", "You cannot cancel a stock move that has been set to 'Done'. Create a return in order to reverse the moves which took place."));
		SettleChain(*this, Browse({}));
	});
}

namespace
{
	// Whether somebody writes this field, not a step of the engine, which gives the state with what it writes.
	bool IsAsked(const FVals& Vals, std::string_view Field)
	{
		return Vals.Has(Field) && !Vals.Has("state");
	}
	// As Odoo's write: the open moves (not drafts) that hold more than the demand given them now, to let go of all they
	// hold. Not on the engine's own write of a step, which gives the state with the demand (Odoo's do_not_unreserve), nor
	// while units are relabelled.
	FRecordset HoldingMoreThanAsked(const FRecordset& Moves, const FVals& Vals)
	{
		const bool bAsked = IsAsked(Vals, "product_uom_qty") && !FRelabellingUnits::IsOn();
		return Unfinished(Moves).Filtered([&](const FRecordset& Move)
		{ return bAsked && StateOf(Move) != "draft" && Move.Get("quantity").AsFloat() > Vals.Get("product_uom_qty").AsFloat() + (QuantityStep / 2); });
	}
	// After the write, as Odoo's: those let go of hold nothing and wait for stock, a receipt reserves again at once; the
	// other open moves whose demand or moves before changed follow what they hold and wait for (_recompute_state).
	// review: the demand of a delivery and a receipt lowered in one write: the delivery lets go of its quants and the
	// receipt reserves again in the same step, so the order of the quant keys against another request is not the one
	// at the top of this file
	void FollowDemandAndOrigins(const FRecordset& Moves, const FVals& Vals, const FRecordset& TooMuch)
	{
		Cast<FStockMove>(TooMuch).DoUnreserve();
		Cast<FStockMove>(TooMuch.Filtered([](const FRecordset& Move)
		{ return std::string(Move.Sudo().Related("location_id").Get("usage").AsStr()) == "supplier"; }))
			.ActionAssign();
		if (IsAsked(Vals, "product_uom_qty") || Vals.Has("move_orig_ids"))
		{
			FollowChangedLines(Unfinished(Moves.Sudo()) - TooMuch.Sudo());
		}
		if (IsAsked(Vals, "product_uom_qty")) // the moves pushed on after them ask for as much
		{
			SettleChain(Moves.Browse(std::vector<st_id>{}), Moves);
		}
	}
	// What a write of the moves changes beside them, kept with them: the moves after them when more or less is asked for,
	// and their whole chain when a deadline moves.
	FRecordset KeptByWrite(const FRecordset& Moves, const FVals& Vals)
	{
		if (IsAsked(Vals, "date_deadline"))
		{
			return WholeChain(Moves);
		}
		return IsAsked(Vals, "product_uom_qty") ? WithThoseAfter(Moves) : Moves.Sudo();
	}

	// Odoo's _set_quantity: the lines are made to hold what the move is said to, in the product's unit; from the last
	// made back when it is less. When it is more, what is free under its place first, and for the rest a line from its
	// place, as Odoo's _set_quantity_done: what was picked by hand is held back even where the stock says it is not. What
	// comes from where no stock is kept is all there, a serial to a line, as when it was reserved.
	// review: quants kept here after the move, in the order at the top, as a reservation's are
	void LinesToHold(const FRecordset& Move)
	{
		const double Wanted = InProductUnit(Move, Move.Get("quantity").AsFloat());
		const double Held = HeldForMove(Move);
		if (Wanted < 0)
		{
			throw FError(LOCTEXT("QuantityBelowZero", "You can not enter negative quantities."));
		}
		if (Wanted > Held + (QuantityStep / 2))
		{
			if (!KeepsStock(Move.Related("location_id")))
			{
				TakeFromOutside(Move, Wanted - Held);
				PutLinesAway(Move);
				return;
			}
			const double Rest = Wanted - Held - TakeFromStock(Move, Wanted - Held);
			if (Rest > QuantityStep / 2)
			{
				Base::Create(Move.Env()["stock.move.line"], LineFor(Move, Move.Env()["stock.quant"], Rest));
			}
			PutLinesAway(Move);
			return;
		}
		double Excess = Held - Wanted;
		std::vector<st_id> Newest = AllLinked(Move, "move_line_ids").Ids();
		std::ranges::stable_sort(Newest, std::greater<>());
		for (const FRecordset&& Line : Move.Env()["stock.move.line"].Browse(Newest))
		{
			const double Holds = Line.Get("quantity_product_uom").AsFloat();
			if (Excess < QuantityStep / 2)
			{
				break;
			}
			if (Holds < Excess + (QuantityStep / 2))
			{
				Base::Unlink(Line);
				Excess -= Holds;
				continue;
			}
			Base::Write(Line, Line.Env().Vals({{"quantity", FValue(InProductUnit(Line, Holds - Excess, true))}}));
			Excess = 0;
		}
	}
	// Odoo's move_to_check_location: the lines that take from outside the move's new place let go of what they hold,
	// and the move, waiting for no move before it, reserves again. Gives the moves that lost lines.
	FRecordset LetGoOutside(const FRecordset& Moves)
	{
		FRecordset Lost = Moves.Browse(std::vector<st_id>{});
		for (const FRecordset&& Move : Moves)
		{
			const FRecordset Lines = AllLinked(Move, "move_line_ids");
			const FRecordset Within = Base::Search(Move.Env().Sudo()["stock.location"], FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Lines.Sudo().Mapped("location_id"))}, {.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ref(IdIn(Move, "location_id"))}});
			const FRecordset Outside = Lines.Filtered([&](const FRecordset& Line)
			{ return !Within.Contains(IdIn(Line, "location_id")); });
			if (!Outside.IsEmpty())
			{
				Base::Unlink(Outside);
				Base::Write(Move, Move.Env().Vals({{"procure_method", "make_to_stock"}, {"move_orig_ids", FValue::Ids(std::vector<st_id>{})}}));
				Lost = Lost | Move;
			}
		}
		return Lost;
	}
	// As Odoo's write, for what is written outside a step (a step writes the state with these). Moved to another
	// transfer, the lines of the open moves go with them and both transfers follow their moves; taken from another
	// place, see LetGoOutside; given another quantity, see LinesToHold; given another unit, a move holds what its lines
	// hold, in the new one, and its state follows.
	void FollowOutsideWrite(const FRecordset& Moves, const FVals& Vals, const FRecordset& TransfersBefore)
	{
		if (Vals.Has("state"))
		{
			return;
		}
		const FRecordset Open = Unfinished(Moves).Filtered([](const FRecordset& Move)
		{ return StateOf(Move) != "draft"; });
		if (Vals.Has("picking_id"))
		{
			Base::Write(AllLinked(Unfinished(Moves), "move_line_ids"), Moves.Env().Vals({{"picking_id", Vals.Get("picking_id")}}));
			FollowMoves(TransfersBefore | Moves.Sudo().Mapped("picking_id"));
		}
		const FRecordset Lost = Vals.Has("location_id") ? LetGoOutside(Open) : Open.Browse(std::vector<st_id>{});
		for (const FRecordset&& Move : Vals.Has("quantity") ? Open : Open.Browse(std::vector<st_id>{}))
		{
			LinesToHold(Move);
		}
		if (Vals.Has("uom_id") || Vals.Has("location_id") || Vals.Has("quantity"))
		{
			FollowChangedLines(Open);
		}
		for (const FRecordset&& Draft : Vals.Has("uom_id") ? Unfinished(Moves) - Open : Open.Browse(std::vector<st_id>{}))
		{
			// A draft keeps its state; what its lines hold is said in its new unit.
			Base::Write(Draft, Draft.Env().Vals({{"quantity", FValue(InProductUnit(Draft, HeldForMove(Draft), true))}}));
		}
		Cast<FStockMove>(Lost).ActionAssign();
	}
} // namespace

FRecordset FStockMove::CheckOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, MoveLinks);
	FRecordset Made;
	Env().Atomic([&]
	{
		RefuseFinishedTransferGiven(Env(), Vals);
		Made = Super(Vals);
		RequirePlacesSeen(Made);
	});
	return Made;
}

namespace
{
	// What says what a move moved, where and in what, at what cost, and for which document and contact: not changed once it is done or cancelled (the
	// owner, 2026-12-19: a move back corrects it), however it is written (directly, through its transfer, by an import).
	constexpr auto MoveFrozenOnceDone = std::to_array<std::string_view>({"product_id", "product_uom_qty", "product_qty", "uom_id", "quantity", "location_id", "location_dest_id", "picking_id", "picking_type_id", "company_id", "date", "picked", "state", "restrict_partner_id", "restrict_lot_ids", "first_number", "move_line_ids", "price_unit", "lot_ids", "origin_returned_move_id", "origin", "partner_id", "to_refund"});
	void RefuseFrozenWrite(const FRecordset& Moves, const FVals& Vals)
	{
		// How a move was supplied is the engine's alone to write then: a cancel leaves its moves outside every chain.
		const bool bSupply = Vals.Has("procure_method") && !Moves.Env().IsSudo();
		if ((bSupply || GivesAny(Vals, MoveFrozenOnceDone)) && !Moves.Sudo().Filtered(&IsFinished).IsEmpty())
		{
			throw FError(LOCTEXT("FinishedMove", "A done or cancelled move is not changed: what was moved is corrected by a move back."));
		}
	}
	// Nor is a move under way given another product, or a draft with lines: what it holds, the moves around it and the
	// document it came from are of the one it has, and another would leave than the papers say.
	void RefuseOtherProduct(const FRecordset& Moves, const FVals& Vals)
	{
		const st_id Product = Vals.Has("product_id") ? Vals.Get("product_id").AsInt() : 0;
		const FRecordset Changing = Moves.Sudo().Filtered([&](const FRecordset& Move)
		{ return Product && IdIn(Move, "product_id") != Product && (StateOf(Move) != "draft" || !Move.Related("move_line_ids").IsEmpty()); });
		if (!Changing.IsEmpty())
		{
			throw FError(LOCTEXT("ProductOfOpenMove", "The product of a move that is under way or has lines cannot be changed: cancel the move and add one for the other product."));
		}
	}
} // namespace

bool FStockMove::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	if (FRelabellingUnits::IsOn())
	{
		return Super(Vals);
	}
	if (Vals.Has("uom_id"))
	{
		RefuseDoneMoves(*this, LOCTEXT("UnitOfDoneMove", "You cannot change the UoM for a stock move that has been set to 'Done'."));
	}
	// What the moves are and are given is asked of the user before anyone's rows are waited for, and again after.
	RequirePlacesSeen(*this);
	RequireGivenSeen(Env(), Vals, MoveLinks);
	for (const std::string_view Chain : {"move_orig_ids", "move_dest_ids"})
	{
		if (Vals.Has(Chain)) // the links let go of are as much the user's to see as those given
		{
			RequirePlacesSeen(AllLinked(*this, Chain));
		}
	}
	bool bDone = false;
	Env().Atomic([&]
	{
		// In the order at the top: the transfers the moves leave and the one they join, then the moves.
		// speed: kept again on every write; a step that keeps them already waits for nobody here
		const FRecordset Kept = KeptByWrite(*this, Vals);
		(Kept.Mapped("picking_id") | LinkedIn(*this, Vals, "picking_id", "stock.picking")).LockForChange();
		Kept.LockForChange();
		std::map<st_id, FValue> DeadlinesBefore;
		for (const FRecordset& Move : *this)
		{
			DeadlinesBefore[Move.Id()] = Move.Get("date_deadline");
		}
		RefuseFrozenWrite(*this, Vals); // as the moves are once kept
		RefuseOtherProduct(*this, Vals);
		RefuseFinishedTransferGiven(Env(), Vals);
		const FRecordset TooMuch = HoldingMoreThanAsked(*this, Vals);
		const FRecordset TransfersBefore = Sudo().Mapped("picking_id");
		bDone = Super(Vals);
		if (Vals.Has("picking_id") || Vals.Has("location_id") || Vals.Has("location_dest_id"))
		{
			RequirePlacesSeen(*this);
		}
		FollowDemandAndOrigins(*this, Vals, TooMuch);
		FollowOutsideWrite(*this, Vals, TransfersBefore);
		if (IsAsked(Vals, "date_deadline"))
		{
			ShiftDeadlines(*this, DeadlinesBefore);
		}
	});
	return bDone;
}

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

namespace
{
	constexpr auto LotLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"product_id", "product.product"}, {"company_id", "res.company"}});
} // namespace

FRecordset FStockLot::CheckOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, LotLinks);
	return Super(Vals);
}

bool FStockLot::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RequireGivenSeen(Env(), Vals, LotLinks);
	return Super(Vals);
}

// A transfer given another type or places is one the user sees, at places they see, before and after.
namespace
{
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
		const FRecordset Renumbered = WhoseNumberChanges(*this, Vals);
		if (Vals.Has("name") && !Renumbered.IsEmpty())
		{
			KeepNumber(Vals);
		}
		bDone = Super(Vals);
		RequireNumbersFree(Renumbered);
		if (bMoved)
		{
			RequireTransferPlacesSeen(*this);
		}
		Cast<FStockMove>(AllLinked(UnderWay, "move_ids")).ActionConfirm(); // the drafts among them
	});
	return bDone;
}

bool FStockMove::RefuseUnlink_Implementation(FSuper Super)
{
	// The lines go with their moves, each letting go of what it held: theirs too are the user's to see. Asked before
	// anyone's rows are waited for; the state once they are kept.
	RequirePlacesSeen(*this);
	RequirePlacesSeen(AllLinked(*this, "move_line_ids"));
	bool bDone = false;
	Env().Atomic([&]
	{
		LockTransfersThenMoves(*this);
		if (!Filtered([](const FRecordset& Move)
		{ const std::string Now = StateOf(Move); return Now != "draft" && Now != "cancel"; }).IsEmpty())
		{
			throw FError(LOCTEXT("UnlinkMove", "Only moves never confirmed, or cancelled, can be deleted: cancel the others first."));
		}
		bDone = Super();
	});
	return bDone;
}

// ---- the transfers ----

FRecordset FStockPicking::NumberOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, TransferLinks); // a copy too: of what the user sees, at places they see
	const bool bTyped = Vals.Has("name") && Vals.Get("name").AsStr() != "/";
	if (!bTyped)
	{
		const FRecordset Type = Env()["stock.picking.type"].Browse({Vals.Get("picking_type_id").AsInt()});
		// The numbering is the operation type's, whoever makes the transfer: users of Inventory do not read sequences.
		const FRecordset Numbering = Type.Exists().Related("sequence_id").Sudo(); // none of a type gone: none of a numbering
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
	});
	return Made;
}

// A transfer's buttons work on all its moves: one the user may not see refuses the step (RequirePlacesSeen) rather than
// being left out of it.
bool FStockPicking::ActionConfirm_Implementation()
{
	RequireMayChangeTransfers(*this);
	Cast<FStockMove>(AllLinked(*this, "move_ids")).ActionConfirm();
	return true; // untested (return false): the screens read the record again whatever a button answers
}

bool FStockPicking::ActionAssign_Implementation()
{
	RequireMayChangeTransfers(*this);
	const FRecordset Moves = AllLinked(*this, "move_ids");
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
