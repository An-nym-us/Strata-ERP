// The transfers moves are grouped into, and the moves of a chain: made when the first is confirmed, changed and cancelled
// with it. Which moves a chain has is decided in StockRules.cpp.
//
// The chain is walked in a loop, level by level, never by a step calling itself: however long it is, one step has one
// depth. Its moves are kept first, all of them (WithThoseAfter, CancelReach), in the order at the top of StockEngine.cpp.
// access: what the rules made is the company's own work, written as the system once the user was asked for the move it
// began with (RequirePlacesSeen); a move cancelled because of the user's is asked of the user as well.
#include "StockChain.h"
#include "StockBatch.h"
#include "StockBrought.h"
#include "StockLots.h"
#include "StockSteps.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockEngineParts.h"
#include "stock/StockMoves.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Stock"

namespace StockEngine
{
	namespace
	{
		// What moves share a transfer by: Odoo's procurement group, without the groups.
		constexpr std::array<std::string_view, 6> SameTransfer{{"origin_model", "origin_id", "picking_type_id", "location_id", "location_dest_id", "partner_id"}};
		constexpr const char* TransferModel = "stock.picking";

		bool IsDraft(const FRecordset& Move)
		{
			return StateOf(Move) == "draft";
		}
		// How urgent a move is in a transfer: as it is itself, or as the transfer is when that is urgent.
		FValue PriorityIn(const FRecordset& Transfer, const FRecordset& Move)
		{
			return Transfer.Get("priority").AsStr() == "1" ? Transfer.Get("priority") : Move.Get("priority");
		}
		FRecordset NoneOf(const FRecordset& Records)
		{
			return Records.Browse(std::vector<st_id>{});
		}

		// The transfers the moves of one step join, each the open one of its document, operation type, places and contact, or
		// a new one. The names of the groups are kept first, in name order whatever order the moves came in, so that two who
		// group the same moves at once wait for each other and the second finds the transfer the first made.
		class FTransferGroups
		{
		public:
			explicit FTransferGroups(const FEnv& InUserEnv)
				: UserEnv(InUserEnv)
			{
			}
			FTransferGroups(const FTransferGroups&) = delete;
			FTransferGroups& operator=(const FTransferGroups&) = delete;
			FTransferGroups(FTransferGroups&&) = delete;
			FTransferGroups& operator=(FTransferGroups&&) = delete;
			~FTransferGroups() = default;
			// Keeps the names of the groups of these moves that have no transfer yet, and of the chains planned after them;
			// then the transfers found with those of `Reach`, and the moves of `Reach` and these, each by id.
			void Keep(const FRecordset& Moves, const FRecordset& RestsOf, const FChainPlan& Plan, const FRecordset& Reach);
			// Puts each move without a transfer into its group's.
			void Join(const FRecordset& Moves);
			// The transfer of each planned move, as the system.
			std::vector<FRecordset> For(const std::vector<FPlannedMove>& Planned);

		private:
			struct FGroup
			{
				FVals Values;
				FEnv Env;
				FRecordset Transfer;
				bool bKept = false;

				FGroup(const FVals& InValues, const FEnv& InEnv)
					: Values(InValues), Env(InEnv), Transfer(InEnv[TransferModel])
				{
				}
			};
			const FEnv UserEnv;
			std::map<std::string, FGroup> Groups{}; // by name

			static std::string GroupNameOf(const FVals& Values);
			[[nodiscard]] FVals ValuesOf(const FRecordset& Move) const;
			FVals ValuesOf(const FPlannedMove& Planned);
			std::string Ask(const FVals& Values, const FEnv& Env);
			void KeepNames(bool bWithoutDocument);
			void FindOpen(const FEnv& Env, const std::vector<std::string>& Names);
			// Whether the group has no transfer that still takes its moves.
			static bool IsWithoutTransfer(const FGroup& Group);
			// Makes the transfers of those of the groups that have none, in one go: groups of the user's, or chains, which are the system's.
			void MakeMissing(const FEnv& Env, const std::vector<std::string>& Names);
			FRecordset TransferOf(const std::string& Name);
		};

		std::string WordOf(const FValue& Value)
		{
			if (Value.IsNull())
			{
				return "-";
			}
			return Value.IsText() ? std::string(Value.AsStr()) : std::to_string(Value.AsInt());
		}
		std::string FTransferGroups::GroupNameOf(const FVals& Values)
		{
			std::string Name = "stock.picking open:";
			for (const std::string_view Field : SameTransfer)
			{
				const FValue Value = Values.Get(Field);
				// untested: a name made of fewer fields only keeps more of the others waiting
				Name += " " + WordOf(Value);
			}
			return Name;
		}
		FVals FTransferGroups::ValuesOf(const FRecordset& Move) const
		{
			FVals Values = UserEnv.Vals({{"company_id", Move.Get("company_id")}, {"origin", Move.Get("origin")}, {"scheduled_date", Move.Get("date")}, {"priority", Move.Get("priority")}});
			for (const std::string_view Field : SameTransfer)
			{
				Values.Set(Field, Move.Get(Field));
			}
			return Values;
		}
		// The transfer whose rest, or rest of a rest, this one is: itself when it is no backorder.
		FRecordset FirstOf(FRecordset Transfer)
		{
			for (FRecordset Before = Transfer.Related("backorder_id"); !Before.IsEmpty(); Before = Before.Related("backorder_id"))
			{
				Transfer = Before;
			}
			return Transfer;
		}
		// A chained move is of the document of the draft it began with; without one, of the transfer that draft is in, or of
		// the one that is the rest of, so that what follows from two transfers is not mixed and what comes later joins the rest.
		FVals FTransferGroups::ValuesOf(const FPlannedMove& Planned)
		{
			const FRecordset Draft = UserEnv.Sudo()["stock.move"].Browse({Planned.Draft});
			FVals Values = ValuesOf(Draft);
			if (Draft.Get("origin_model").IsNull())
			{
				FRecordset Transfer = Draft.Related("picking_id");
				if (const auto Found = Groups.find(GroupNameOf(Values)); Transfer.IsEmpty() && Found != Groups.end())
				{
					Transfer = Found->second.Transfer;
				}
				if (!Transfer.IsEmpty())
				{
					Transfer = FirstOf(Transfer.Sudo());
					Values.Set("origin_model", TransferModel);
					Values.Set("origin_id", FValue(Transfer.Id()));
					Values.Set("origin", Values.Get("origin").IsNull() ? Transfer.Get("name") : Values.Get("origin"));
				}
			}
			Values.Set("picking_type_id", FValue::Ref(Planned.Operation));
			Values.Set("location_id", FValue::Ref(Planned.From));
			Values.Set("location_dest_id", FValue::Ref(Planned.To));
			Values.Set("partner_id", LinkOrNone(Planned.Partner));
			Values.Set("scheduled_date", FValue(FDatetimeValue{Planned.Date}));
			Values.Set("date_deadline", Planned.Deadline ? FValue(FDatetimeValue{*Planned.Deadline}) : FValue());
			Values.Set("user_id", FValue()); // nobody's yet: whoever takes it
			return Values;
		}
		std::string FTransferGroups::Ask(const FVals& Values, const FEnv& Env)
		{
			std::string Name = GroupNameOf(Values);
			Groups.try_emplace(Name, Values, Env);
			return Name;
		}
		// The groups of no document come first in name order ("-" stands before every letter): kept and looked up first, as
		// the chains of their moves are named after the transfers found for them.
		void FTransferGroups::KeepNames(bool bWithoutDocument)
		{
			std::vector<std::string> OfUser;
			std::vector<std::string> OfSystem; // the chains
			for (auto& [Name, Group] : Groups)
			{
				if (Group.bKept || (bWithoutDocument && !Group.Values.Get("origin_model").IsNull()))
				{
					continue;
				}
				UserEnv.LockKey(Name);
				Group.bKept = true;
				(Group.Env.IsSudo() ? OfSystem : OfUser).push_back(Name);
			}
			FindOpen(UserEnv, OfUser);
			FindOpen(UserEnv.Sudo(), OfSystem);
		}
		// The open transfer of each of these groups that takes moves, the first in the order of transfers: asked of many groups at a time.
		void FTransferGroups::FindOpen(const FEnv& Env, const std::vector<std::string>& Names)
		{
			constexpr size_t MostAtOnce = 100;
			for (size_t From = 0; From < Names.size(); From += MostAtOnce)
			{
				FDomain Any = FDomain::Any({});
				for (size_t Index = From; Index < std::min(Names.size(), From + MostAtOnce); ++Index)
				{
					FDomain One;
					for (const std::string_view Field : SameTransfer)
					{
						One = One && FDomain{{.Field = Field, .OperatorCode = ST_EQ, .Value = Groups.at(Names.at(Index)).Values.Get(Field)}};
					}
					Any = Any || One;
				}
				const FDomain Open = FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}} && Any;
				for (const FRecordset&& Transfer : Base::Search(Env[TransferModel], Stock::MayTakeMoves(UserEnv, Open)))
				{
					FVals Same = Env.Vals({});
					for (const std::string_view Field : SameTransfer)
					{
						Same.Set(Field, Transfer.Get(Field));
					}
					if (const auto Found = Groups.find(GroupNameOf(Same)); Found != Groups.end() && Found->second.Transfer.IsEmpty())
					{
						Found->second.Transfer = Found->second.Env[TransferModel].Browse({Transfer.Id()});
					}
				}
			}
		}
		void FTransferGroups::Keep(const FRecordset& Moves, const FRecordset& RestsOf, const FChainPlan& Plan, const FRecordset& Reach)
		{
			for (const FRecordset&& Move : Moves | RestsOf)
			{
				if (Move.Related("picking_id").IsEmpty() && !Move.Related("picking_type_id").IsEmpty())
				{
					Ask(ValuesOf(Move), UserEnv);
				}
			}
			KeepNames(true);
			for (const FPlannedMove& Planned : Plan.Moves)
			{
				Ask(ValuesOf(Planned), UserEnv.Sudo());
			}
			KeepNames(false);
			FRecordset Transfers = Reach.Sudo().Mapped("picking_id");
			for (const auto& [Name, Group] : Groups)
			{
				Transfers = Transfers | Group.Transfer.Sudo();
			}
			Transfers.LockForChange();
			(Reach.Sudo() | Moves.Sudo()).LockForChange();
		}
		// One found is read again as it was left: validated, cancelled or gone on a pick round meanwhile, a new one is made.
		// review: a group first asked for here (a chain whose first transfer was only now made, or whose plan changed while
		// this step waited) keeps its name after the rows: the name of a transfer just made is nobody else's
		FRecordset FTransferGroups::TransferOf(const std::string& Name)
		{
			FGroup& Group = Groups.at(Name);
			if (!Group.bKept)
			{
				KeepNames(false);
				Group.Transfer.LockForChange();
			}
			if (IsWithoutTransfer(Group))
			{
				Group.Transfer = Base::Create(Group.Env[TransferModel], Group.Values);
			}
			return Group.Transfer;
		}
		bool FTransferGroups::IsWithoutTransfer(const FGroup& Group)
		{
			return Group.Transfer.IsEmpty() || IsFinished(Group.Transfer) || !Stock::TakesNewMoves(Group.Transfer);
		}
		void FTransferGroups::MakeMissing(const FEnv& Env, const std::vector<std::string>& Names)
		{
			std::vector<std::string> Missing;
			std::vector<FVals> Rows;
			for (const std::string& Name : Names)
			{
				const FGroup& Group = Groups.at(Name);
				if (!Group.bKept || Group.Env.IsSudo() != Env.IsSudo() || !IsWithoutTransfer(Group))
				{
					continue; // TransferOf sees to it alone
				}
				FVals Row = Env.Vals({}); // values of its own: the number is this transfer's, not the group's
				for (const std::string_view Field : {"origin_model", "origin_id", "picking_type_id", "location_id", "location_dest_id", "partner_id", "company_id", "origin", "scheduled_date", "priority", "date_deadline", "user_id"})
				{
					if (Group.Values.Has(Field))
					{
						Row.Set(Field, Group.Values.Get(Field));
					}
				}
				Rows.push_back(Row);
				Missing.push_back(Name);
			}
			if (Rows.size() < 2)
			{
				return; // untested: TransferOf makes one as well
			}
			const std::vector<st_id> Made = MakeTransfers(Env, Rows).Ids();
			for (size_t Index = 0; Index < Missing.size(); ++Index)
			{
				Groups.at(Missing.at(Index)).Transfer = Env[TransferModel].Browse({Made.at(Index)});
			}
		}
		// Moves that join one transfer are written together, so that what a move's write asks and keeps is asked and kept once.
		void FTransferGroups::Join(const FRecordset& Moves)
		{
			std::vector<std::pair<st_id, std::string>> GroupOf; // by move, in the order of moves
			std::vector<std::string> Names;                     // each group once, as its first move comes
			std::set<std::string> Met;
			for (const FRecordset&& Move : Moves.Sorted([](const FRecordset& One)
			{ return One.Id(); }))
			{
				// One finished, or put in a transfer, by another request while this one waited stays where it is.
				if (IsFinished(Move) || !Move.Related("picking_id").IsEmpty() || Move.Related("picking_type_id").IsEmpty())
				{
					continue;
				}
				GroupOf.emplace_back(Move.Id(), Ask(ValuesOf(Move), UserEnv));
				if (Met.insert(GroupOf.back().second).second)
				{
					Names.push_back(GroupOf.back().second);
				}
			}
			MakeMissing(UserEnv, Names);
			std::map<std::pair<st_id, std::string>, std::vector<st_id>> Joining; // by transfer and how urgent they are in it
			for (const auto& [Id, Name] : GroupOf)
			{
				const FRecordset Move = Moves.Browse({Id});
				const FRecordset Transfer = TransferOf(Name);
				Joining[{Transfer.Id(), std::string(PriorityIn(Transfer, Move).AsStr())}].push_back(Move.Id());
			}
			for (const auto& [Where, Ids] : Joining)
			{
				Base::Write(Moves.Browse(Ids), UserEnv.Vals({{"picking_id", FValue::Ref(Where.first)}, {"priority", FValue(std::string_view(Where.second))}}));
			}
		}
		std::vector<FRecordset> FTransferGroups::For(const std::vector<FPlannedMove>& Planned)
		{
			std::vector<std::string> GroupOf; // by planned move
			std::vector<std::string> Names;   // each group once
			std::set<std::string> Met;
			for (const FPlannedMove& One : Planned)
			{
				GroupOf.push_back(Ask(ValuesOf(One), UserEnv.Sudo()));
				if (Met.insert(GroupOf.back()).second)
				{
					Names.push_back(GroupOf.back());
				}
			}
			MakeMissing(UserEnv.Sudo(), Names);
			std::vector<FRecordset> Transfers;
			Transfers.reserve(GroupOf.size());
			for (const std::string& Name : GroupOf)
			{
				Transfers.push_back(TransferOf(Name));
			}
			return Transfers;
		}
	} // namespace

	void PutInTransfers(const FRecordset& Moves, const FRecordset& Reach, const FRecordset& RestsOf)
	{
		FTransferGroups Groups(Moves.Env());
		Groups.Keep(Moves, RestsOf, PlanChains(Moves.Filtered(&IsDraft)), Reach);
		Groups.Join(Moves);
	}

	FRecordset SplitOff(const FRecordset& Move, double Quantity, const FVals& Extra, bool bSameAfter)
	{
		const auto [Unit, Amount] = InMoveUnitIfExact(Move, Quantity);
		// What a copy leaves out (StockMoves.h) and the part keeps. The chain is read and linked as the system: a move before
		// or after it the user may not see is still its way on.
		FVals Values = Move.Env().Vals({{"uom_id", FValue::Ref(Unit)}, {"product_uom_qty", FValue(Amount)}, {"procure_method", Move.Get("procure_method")}, {"origin_returned_move_id", Move.Get("origin_returned_move_id")}, {"price_unit", Move.Get("price_unit")}, {"date_deadline", Move.Get("date_deadline")}});
		for (const std::string_view Field : {"procure_method", "location_dest_id"})
		{
			if (Extra.Has(Field))
			{
				Values.Set(Field, Extra.Get(Field));
			}
		}
		const FRecordset Part = Base::Copy(Move, Cast<FStepsMove>(Move).PartValues(Values));
		const FRecordset After = Move.Sudo().Related("move_dest_ids");
		Base::Write(Part.Sudo(), Move.Env().Vals({{"move_orig_ids", FValue::Ids(Move.Sudo().Related("move_orig_ids"))}, {"move_dest_ids", FValue::Ids(bSameAfter ? Unfinished(After) : NoneOf(After))}}));
		const auto [RestUnit, Rest] = InMoveUnitIfExact(Move, std::max(Move.Get("product_qty").AsFloat() - Quantity, 0.0));
		// With its state: what it holds is the step's to settle, not the write's (FollowDemandAndOrigins).
		Base::Write(Move, Move.Env().Vals({{"uom_id", FValue::Ref(RestUnit)}, {"product_uom_qty", FValue(Rest)}, {"state", Move.Get("state")}}));
		return Part;
	}

	namespace
	{
		// The drafts as their plan has them: one that takes from stock and orders the rest becomes two when it is short of a
		// part, and one that is taken on without a step of its own ends further on. Gives the parts that wait for their
		// order, by the draft each is of.
		std::map<st_id, FRecordset> SettleDrafts(const FRecordset& Drafts, const FChainPlan& Plan)
		{
			std::map<st_id, FRecordset> ShortParts;
			const FEnv Env = Drafts.Env();
			for (const FRecordset&& Draft : Drafts)
			{
				if (const auto To = Plan.Redirects.find(Draft.Id()); To != Plan.Redirects.end())
				{
					const FValue Place = FValue::Ref(To->second.To);
					Base::Write(Draft.Sudo().Related("move_line_ids"), Env.Vals({{"location_dest_id", Place}}));
					Base::Write(Draft.Sudo(), Env.Vals({{"location_dest_id", Place}, {"date", FValue(FDatetimeValue{To->second.Date})}}));
				}
				const auto Short = Plan.Shorts.find(Draft.Id());
				if (Short == Plan.Shorts.end())
				{
					continue;
				}
				const bool bAll = IsAboutZero(Draft.Get("product_qty").AsFloat() - Short->second);
				if (!bAll && !IsAboutZero(Short->second))
				{
					ShortParts[Draft.Id()] = SplitOff(Draft, Short->second, Env.Vals({{"procure_method", "make_to_order"}}), true);
				}
				Base::Write(Draft, Env.Vals({{"procure_method", bAll ? "make_to_order" : "make_to_stock"}}));
			}
			return ShortParts;
		}

		// The values of a planned move, in `Transfer`, linked to the move or draft `Beside`.
		FVals ValuesOf(const FPlannedMove& Planned, const FRecordset& Draft, const FRecordset& Transfer, st_id Beside)
		{
			const auto [Unit, Amount] = InMoveUnitIfExact(Draft, Planned.Quantity);
			FVals Row = Draft.Env().Vals({{"rule_id", FValue::Ref(Planned.Rule)}, {"picking_id", FValue::Ref(Transfer.Id())}, {"picking_type_id", FValue::Ref(Planned.Operation)}, {"warehouse_id", LinkOrNone(Planned.Warehouse)}, {"location_id", FValue::Ref(Planned.From)}, {"location_dest_id", FValue::Ref(Planned.To)}, {"partner_id", LinkOrNone(Planned.Partner)}, {"uom_id", FValue::Ref(Unit)}, {"product_uom_qty", FValue(Amount)}, {"procure_method", FValue(std::string_view(Planned.Procure))}, {"propagate_cancel", Planned.bPropagate}, {"follows_origin", Planned.bAfter}, {"date", FValue(FDatetimeValue{Planned.Date})}, {"date_deadline", Planned.Deadline ? FValue(FDatetimeValue{*Planned.Deadline}) : FValue()}, {Planned.bAfter ? "move_orig_ids" : "move_dest_ids", FValue::Ids(&Beside, 1)}, {"origin", Transfer.Get("origin")}, {"origin_model", Transfer.Get("origin_model")}, {"origin_id", Transfer.Get("origin_id")}, {"location_final_id", FValue::Ref(Planned.Final != 0 ? Planned.Final : Planned.To)}, {"route_ids", FValue::Ids(Draft.Related("route_ids"))}});
			for (const std::string_view Field : {"product_id", "company_id", "description_picking", "sequence"})
			{
				Row.Set(Field, Draft.Get(Field));
			}
			Row.Set("priority", PriorityIn(Transfer, Draft));
			Row.Set("restrict_partner_id", OwnerFor(Draft));
			if (!Planned.bAfter) // it brings the lots its need asks for, or the need could not take them
			{
				Row.Set("restrict_lot_ids", FValue::Ids(Draft.Related("restrict_lot_ids")));
			}
			return Row;
		}

		// The planned moves made, level by level, each linked to the one it was planned beside. As the system.
		FRecordset MakeChained(const FRecordset& Drafts, const FChainPlan& Plan, const std::map<st_id, FRecordset>& ShortParts, FTransferGroups& Groups)
		{
			const FEnv System = Drafts.Env().Sudo();
			FRecordset All = System["stock.move"];
			std::vector<st_id> MadeOf(Plan.Moves.size());
			for (int Level = 0, Left = NumberAs<int>(Plan.Moves.size()); Left > 0; ++Level)
			{
				std::vector<FPlannedMove> OfLevel;
				std::vector<size_t> Places;
				for (size_t Index = 0; Index < Plan.Moves.size(); ++Index)
				{
					if (Plan.Moves.at(Index).Level == Level)
					{
						OfLevel.push_back(Plan.Moves.at(Index));
						Places.push_back(Index);
						--Left;
					}
				}
				const std::vector<FRecordset> Transfers = Groups.For(OfLevel);
				std::vector<FVals> Rows;
				for (size_t Nth = 0; Nth < OfLevel.size(); ++Nth)
				{
					const FPlannedMove& Planned = OfLevel.at(Nth);
					const FRecordset& Transfer = Transfers.at(Nth);
					const FRecordset Draft = System["stock.move"].Browse({Planned.Draft});
					st_id Beside = Planned.Draft;
					if (Planned.Beside >= 0)
					{
						Beside = MadeOf.at(NumberAs<size_t>(Planned.Beside));
					}
					else if (Planned.bShort)
					{
						Beside = ShortParts.at(Planned.Draft).Id();
					}
					const FVals Values = ValuesOf(Planned, Draft, Transfer, Beside);
					Rows.push_back(Planned.bAfter ? Cast<FStepsMove>(Draft).NextStepValues(Values) : Values);
				}
				const FRecordset Made = System["stock.move"].CreateMany(Rows);
				for (size_t Index = 0; Index < Places.size(); ++Index)
				{
					MadeOf.at(Places.at(Index)) = Made.Id(NumberAs<uint32_t>(Index));
				}
				All = All | Made;
			}
			return All;
		}
	} // namespace

	std::pair<FRecordset, FRecordset> JoinAndChain(const FRecordset& Asked, const FRecordset& Reach)
	{
		FTransferGroups Groups(Asked.Env());
		Groups.Keep(Asked, NoneOf(Asked), PlanChains(Asked), Reach);
		// The drafts as they are once kept: one validated or cancelled by another request meanwhile is not opened again. The
		// chains are planned again from them, and from the stock and rules there are now.
		const FRecordset Drafts = Asked.Filtered(&IsDraft);
		const FChainPlan Plan = PlanChains(Drafts);
		Groups.Join(Drafts);
		const std::map<st_id, FRecordset> ShortParts = SettleDrafts(Drafts, Plan);
		FRecordset All = Drafts;
		for (const auto& [Draft, Part] : ShortParts)
		{
			All = All | Part;
		}
		return {All, MakeChained(Drafts, Plan, ShortParts, Groups)};
	}

	// ---- what a change of one move does to those after it ----

	FRecordset OnwardFrom(const FRecordset& Moves)
	{
		return Moves.Mapped("move_dest_ids").Filtered([](const FRecordset& Move)
		{ return !IsReturn(Move); });
	}

	namespace
	{
		double AskedInAll(const FRecordset& Moves)
		{
			double Sum = 0;
			for (const FRecordset&& Move : Moves)
			{
				Sum += Move.Get("product_qty").AsFloat();
			}
			return Sum;
		}
		bool IsCorrection(const FRecordset& Move)
		{
			return IdIn(Move, "correction_id") != 0;
		}
		// The done moves these take goods back from or add to.
		FRecordset PutRightBy(const FRecordset& Moves)
		{
			return Moves.Mapped("origin_returned_move_id") | Moves.Mapped("corrected_move_id");
		}
		// The moves of which these change what is left: themselves, those they put right, and those that had brought what a
		// corrected one took on: a part of it lies there again, or more of it is gone.
		FRecordset WithThoseChanged(const FRecordset& Moves)
		{
			return Moves | PutRightBy(Moves) | PutRightBy(Moves.Filtered(&IsCorrection)).Mapped("move_orig_ids");
		}
		// Asks for `Quantity` of the move, as the system: holding more, it lets go of all it holds and takes again.
		void AskFor(const FRecordset& Move, double Quantity)
		{
			const bool bTooMuch = HeldForMove(Move) > Quantity + (QuantityStep / 2);
			if (bTooMuch)
			{
				Cast<FStockMove>(Move).DoUnreserve();
			}
			const auto [Unit, Amount] = InMoveUnitIfExact(Move, Quantity);
			Base::Write(Move, Move.Env().Vals({{"uom_id", FValue::Ref(Unit)}, {"product_uom_qty", FValue(Amount)}, {"state", Move.Get("state")}}));
			if (bTooMuch)
			{
				Cast<FStockMove>(Move).ActionAssign();
			}
			FollowChangedLines(Move);
		}
		// Asks for so much more of the open ones among the moves (less, below zero): more of the last made, less of the last
		// made first. Those changed are added to `Touched`, those with nothing left to take on to `Emptied`.
		void AskForDifference(const FRecordset& Moves, double Difference, FRecordset& Touched, FRecordset& Emptied)
		{
			std::vector<st_id> Open = Unfinished(Moves).Ids();
			std::ranges::stable_sort(Open, std::greater<>());
			for (const FRecordset&& Last : Moves.Browse(Open))
			{
				if (IsAboutZero(Difference))
				{
					break;
				}
				const double Asked = Last.Get("product_qty").AsFloat();
				const double Now = std::max(Asked + Difference, 0.0);
				Difference += Asked - Now;
				if (IsAboutZero(Now))
				{
					Emptied = Emptied | Last;
					continue;
				}
				AskFor(Last, Now);
				Touched = Touched | Last;
			}
		}
		// The moves pushed on after these ask for what is there for them and still to come (ToTakeOn). Gives those changed, and
		// those with nothing left to take on.
		std::pair<FRecordset, FRecordset> FollowBrought(const FRecordset& Changed)
		{
			FRecordset Touched = NoneOf(Changed);
			FRecordset Emptied = Touched;
			FRecordset Settled = Touched;
			for (const FRecordset&& After : Unfinished(Changed.Mapped("move_dest_ids")).Filtered(&FollowsOrigin))
			{
				if (Settled.Contains(After.Id()) || IsDraft(After))
				{
					continue;
				}
				const FRecordset Origins = After.Related("move_orig_ids");
				const FRecordset Together = Unfinished(FollowingAfter(Origins));
				Settled = Settled | Together;
				for (const auto& [Rule, Quantity] : ToTakeOn(Origins, Together)) // the steps of each rule take on their own goods
				{
					const FRecordset Steps = Together.Filtered([&](const FRecordset& Step)
					{ return IdIn(Step, "rule_id") == Rule; });
					AskForDifference(Steps, Quantity - AskedInAll(Steps), Touched, Emptied);
				}
			}
			return {Touched, Emptied};
		}

		// Whether every one of the moves is in one of these states (none is, of no moves).
		bool AllIn(const FRecordset& Siblings, std::initializer_list<std::string_view> States)
		{
			return Siblings.Filtered([&](const FRecordset& Sibling)
			{ return std::ranges::find(States, StateOf(Sibling)) == States.end(); })
			    .IsEmpty();
		}
		bool WaitsForItsOrder(const FRecordset& Place)
		{
			return Place.Get("chain_only").AsBool();
		}
		// The moves before these, as the system, that bring goods to a place where goods wait for their order.
		FRecordset BringingFor(const FRecordset& Moves)
		{
			return Moves.Sudo().Mapped("move_orig_ids").Filtered([](const FRecordset& Move)
			{ return WaitsForItsOrder(Move.Related("location_dest_id")); });
		}
	} // namespace

	FRecordset CancelReach(const FRecordset& Moves)
	{
		FRecordset All = Moves.Sudo();
		for (FRecordset Step = All; !Step.IsEmpty();)
		{
			Step = Unfinished(BringingFor(Step)) - All;
			All = All | Step;
		}
		return WithThoseAfter(WithWhatTheyRead(All));
	}

	void RefuseHiddenAfter(const FRecordset& Moves, const FRecordset& Cancelling)
	{
		for (const FRecordset&& Move : Moves.Filtered([](const FRecordset& One)
		{ return One.Get("propagate_cancel").AsBool(); }))
		{
			const FRecordset After = Move.Sudo().Related("move_dest_ids");
			if (AllIn(After.Mapped("move_orig_ids") - Cancelling.Sudo(), {"cancel"}))
			{
				RequirePlacesSeen(Moves.Browse(After.Ids()));
			}
		}
	}

	namespace
	{
		// After moves were cancelled, as Odoo's _action_cancel. A move that propagates its cancel, once every other move
		// before those after it is cancelled, cancels those after it that start where it ends, and the others no longer wait
		// for it: all as the user, who may not reach a move they may not see (RequirePlacesSeen). One that does not propagate
		// lets those after it go once every other move before them is done or cancelled: as the system, as in Odoo, for whom
		// this is the end of a link of the user's own move, not a change of theirs. Those pushed on after it are left out:
		// they follow what is brought (FollowBrought). Gives the moves to cancel next.
		FRecordset CancelOrLeaveNext(const FRecordset& Cancelled)
		{
			RefuseHiddenAfter(Cancelled, Cancelled);
			FRecordset Next = NoneOf(Cancelled);
			for (const FRecordset&& Move : Cancelled)
			{
				const FRecordset Every = Move.Sudo().Related("move_dest_ids");
				const FRecordset After = Every - Every.Filtered(&FollowsOrigin);
				const FRecordset Siblings = After.Mapped("move_orig_ids") - Move.Sudo();
				if (!Move.Get("propagate_cancel").AsBool())
				{
					for (const FRecordset&& Dest : AllIn(Siblings, {"done", "cancel"}) ? After : NoneOf(After))
					{
						BreakChainLink(Dest, Move.Id());
					}
					continue;
				}
				if (!AllIn(Siblings, {"cancel"}))
				{
					continue;
				}
				const st_id Ends = IdIn(Move, "location_dest_id");
				const FRecordset InChain = After.Filtered([&](const FRecordset& Dest)
				{ return StateOf(Dest) != "done" && IdIn(Dest, "location_id") == Ends; });
				for (const FRecordset&& Dest : Cancelled.Browse((After - InChain).Ids()))
				{
					BreakChainLink(Dest, Move.Id());
				}
				Next = Next | Cancelled.Browse(InChain.Ids());
			}
			return Next;
		}
		// The open moves before the cancelled ones that bring goods to a place where they wait for their order, when no open
		// move after them is left to take them: those done went without them.
		// review: Odoo leaves these open unless a setting says otherwise; here what they bring would be nobody's
		FRecordset BringingForNobody(const FRecordset& Cancelled)
		{
			const FRecordset Before = Unfinished(BringingFor(Cancelled)).Filtered([](const FRecordset& Move)
			{ return AllIn(Move.Related("move_dest_ids"), {"done", "cancel"}); });
			return Cancelled.Browse(Before.Ids());
		}

		// Cancels one level: the lines go, the state follows. Gives the moves to cancel next. The done moves that brought goods
		// for them to a place where goods wait for their order are added to `Brought`.
		FRecordset CancelLevel(const FRecordset& Level, FRecordset& Brought)
		{
			RequirePlacesSeen(Level);
			Base::Unlink(AllLinked(Level, "move_line_ids")); // each one's unlink asks the user's right to it
			Base::Write(Level, Level.Env().Vals({{"state", "cancel"}, {"quantity", FValue(0.0)}}));
			FollowMoves(Level.Mapped("picking_id"));
			const FRecordset Next = CancelOrLeaveNext(Level) | BringingForNobody(Level);
			// What came back for a cancelled move back is not sent back once more.
			const FRecordset Forward = Level.Filtered([](const FRecordset& Move)
			{ return !IsReturn(Move); });
			Brought = Brought | BringingFor(Forward).Filtered([](const FRecordset& Move)
			{ return StateOf(Move) == "done"; });
			// As Odoo: a cancelled move waits for nothing. Odoo clears the links as the user, which leaves those the user may
			// not read; here it is as the system, so that a cancelled move waits for none: the links are the user's own
			// move's, not a change of the moves before it.
			Base::Write(Level.Sudo(), Level.Env().Vals({{"procure_method", "make_to_stock"}, {"move_orig_ids", FValue::Ids(std::vector<st_id>{})}}));
			return Next;
		}
	} // namespace

	FRecordset ProposeReturn(const FRecordset& Operation, st_id From, st_id To, const std::vector<FProposedReturn>& Goods, const FVals& TransferValues)
	{
		const FEnv System = Operation.Env();
		const FRecordset First = Goods.front().Brought;
		FVals Values = System.Vals({{"picking_type_id", FValue::Ref(Operation.Id())}, {"location_id", FValue::Ref(From)}, {"location_dest_id", FValue::Ref(To)}, {"company_id", First.Get("company_id")}, {"origin", First.Get("origin")}, {"origin_model", First.Get("origin_model")}, {"origin_id", First.Get("origin_id")}, {"scheduled_date", FValue(Now())}, {"user_id", FValue()}});
		for (const std::string_view Field : {"partner_id", "return_id"})
		{
			Values.Set(Field, TransferValues.Has(Field) ? TransferValues.Get(Field) : FValue());
		}
		const FRecordset Transfer = Base::Create(System["stock.picking"], Values);
		std::vector<FVals> Rows;
		for (const FProposedReturn& One : Goods)
		{
			const auto [Unit, Amount] = InMoveUnitIfExact(One.Brought, One.Quantity);
			const st_id Brought = One.Brought.Id();
			FVals Row = System.Vals({{"picking_id", FValue::Ref(Transfer.Id())}, {"uom_id", FValue::Ref(Unit)}, {"product_uom_qty", FValue(Amount)}, {"origin_returned_move_id", FValue::Ref(One.Returned.Id())}, {"move_orig_ids", FValue::Ids(&Brought, 1)}, {"procure_method", "make_to_order"}, {"to_refund", TransferValues.Has("return_id")}, {"product_id", One.Brought.Get("product_id")}, {"restrict_partner_id", One.Brought.Get("restrict_partner_id")}, {"price_unit", One.Returned.Get("price_unit")}, {"date", FValue(Now())}});
			for (const std::string_view Field : {"picking_type_id", "location_id", "location_dest_id", "company_id", "partner_id", "origin", "origin_model", "origin_id"})
			{
				Row.Set(Field, Transfer.Get(Field));
			}
			Rows.push_back(Row);
		}
		System["stock.move"].CreateMany(Rows);
		return Transfer;
	}

	namespace
	{
		// Of what lies untaken, what this move brought, by where it lies, in the product's unit: taken off `Untaken`.
		std::map<FQuantKey, double> LeftOf(const FRecordset& Brought, std::map<FQuantKey, double>& Untaken)
		{
			std::map<FQuantKey, double> Left;
			for (const FRecordset&& Line : Brought.Related("move_line_ids"))
			{
				const FQuantKey Key = KeyOfLine(Line, true);
				double& Lies = Untaken[Key];
				const double Take = std::clamp(Lies, 0.0, Line.Get("quantity_product_uom").AsFloat());
				Lies -= Take;
				Left[Key] += Take;
			}
			return Left;
		}
		// Goods brought for moves now cancelled, to a place where goods wait for their order: first those that still wait for
		// the same goods take them; what is left is proposed back to stock, a draft for each order and place, by the
		// warehouse's internal transfers. Nothing is proposed for a place of no warehouse. `bReady`: confirmed and holding the
		// goods, no draft, as Odoo has it when an order asks for less.
		void ProposeBackToStock(const FRecordset& Brought, bool bReady = false)
		{
			Cast<FStockMove>(Unfinished(Brought.Mapped("move_dest_ids")).Filtered([](const FRecordset& Move)
			{ return !IsDraft(Move); }))
				.ActionAssign();
			std::map<FQuantKey, double> Untaken = ThereFor(Brought, NoneOf(Brought));
			std::map<std::tuple<st_id, std::string, int64_t>, std::vector<FProposedReturn>> Goods; // by place and document
			for (const FRecordset&& Move : Brought)
			{
				double Left = 0;
				for (const auto& [Key, Quantity] : LeftOf(Move, Untaken))
				{
					Left += Quantity;
				}
				if (Left >= QuantityStep / 2)
				{
					Goods[{IdIn(Move, "location_dest_id"), std::string(Move.Get("origin_model").AsStr()), Move.Get("origin_id").AsInt()}].push_back({.Brought = Move, .Returned = Move, .Quantity = Left});
				}
			}
			for (const auto& [Key, Lines] : Goods)
			{
				const st_id From = std::get<0>(Key);
				const FRecordset Warehouse = Brought.Env()["stock.location"].Browse({From}).Related("warehouse_id");
				if (!Warehouse.IsEmpty())
				{
					const FRecordset Back = ProposeReturn(Warehouse.Related("int_type_id"), From, IdIn(Warehouse, "lot_stock_id"), Lines, Brought.Env().Vals({})).Related("move_ids");
					if (bReady)
					{
						Cast<FStockMove>(Back).ActionConfirm();
						Cast<FStockMove>(Back).ActionAssign();
					}
				}
			}
		}
	} // namespace

	void SettleChain(const FRecordset& Cancelling, const FRecordset& Changed)
	{
		FRecordset Level = Unfinished(Cancelling);
		FRecordset All = Level;
		FRecordset Moved = WithThoseChanged(Changed.Sudo());
		FRecordset Brought = NoneOf(Moved);
		while (!Level.IsEmpty() || !Moved.IsEmpty())
		{
			const FRecordset Next = Level.IsEmpty() ? Level : CancelLevel(Level, Brought);
			const auto [Touched, Emptied] = FollowBrought(Moved | Level.Sudo());
			Level = Unfinished(Next | Level.Browse(Emptied.Ids())) - All;
			All = All | Level;
			Moved = Touched;
		}
		if (!Brought.IsEmpty())
		{
			ProposeBackToStock(Brought);
		}
		if (!All.IsEmpty())
		{
			Cast<FStepsMove>(All).AfterCancel();
		}
	}

	// ---- what done moves brought and no move takes ----

	namespace
	{
		bool IsDone(const FRecordset& Move)
		{
			return StateOf(Move) == "done";
		}
		// The open moves after this one that take goods on from where it put them down.
		FRecordset TakingFrom(const FRecordset& Move)
		{
			const FRecordset Brought = Move.Related("location_dest_id");
			return Unfinished(OnwardFrom(Move)).Filtered([&](const FRecordset& After)
			{ const FRecordset From = After.Related("location_id"); return Stock::IsWithin(From, Brought) || Stock::IsWithin(Brought, From); });
		}
		// Whether what the move brought is for the next step to take on, and no move is there to do it. What a return brings
		// arrives as any goods do, and is not sent back where it came from (FChainPlanner::Push). What a correction gives
		// back is left to the move that had brought it (WithThoseGivenBack), and what one adds where goods wait for their order
		// is that order's or nobody's. What a count found was at that place all along, and what an
		// inspection rejected stays where it was set apart.
		bool WaitsForAStep(const FRecordset& Move)
		{
			const FRecordset To = Move.Related("location_dest_id");
			const bool bRejected = IdIn(Move.Related("picking_type_id"), "reject_location_id") == To.Id();
			const bool bOfAnother = IsCorrection(Move) && (IsReturn(Move) || WaitsForItsOrder(To));
			return IsDone(Move) && !bOfAnother && !bRejected && KeepsStock(To) && Move.Related("location_id").Get("usage").AsStr() != "inventory" && TakingFrom(Move).IsEmpty();
		}
		// The moves that wait for these goods further on, as a receipt does for what another warehouse sends, wait for the step
		// that takes them on now: it is linked in between.
		void PutBetween(const FRecordset& Made)
		{
			for (const FRecordset&& Before : Made.Mapped("move_orig_ids"))
			{
				const FRecordset Steps = Made & Before.Related("move_dest_ids"); // several, where rules of several shelves took them on
				for (const FRecordset&& After : Unfinished(OnwardFrom(Before)) - Steps - TakingFrom(Before))
				{
					Base::Write(After, After.Env().Vals({{"move_orig_ids", FValue::Ids((After.Related("move_orig_ids") - Before) | Steps)}}));
				}
			}
		}
		// Whether the move brought goods to where they wait for their order, and every move that would take them on is
		// finished: its own, or those of the move it corrects. A return brought them for nobody.
		bool OutlastsItsOrder(const FRecordset& Move)
		{
			const FRecordset Onward = OnwardFrom(Move | Move.Related("corrected_move_id"));
			return IsDone(Move) && !IsReturn(Move) && WaitsForItsOrder(Move.Related("location_dest_id")) && !Onward.IsEmpty() && Unfinished(Onward).IsEmpty();
		}
	} // namespace

	FRecordset WithThoseGivenBack(const FRecordset& Finished)
	{
		const FRecordset TakenBack = Finished.Sudo().Filtered([](const FRecordset& Move)
		{ return IsCorrection(Move) && IsReturn(Move); });
		return Finished | Finished.Browse(PutRightBy(TakenBack).Mapped("move_orig_ids").Filtered(&IsDone).Ids());
	}

	// review: the names of the groups are kept after the quants of the step that did the moves, as those of its rests are
	// (the order at the top of StockEngine.cpp)
	void TakeOnWhatIsLeft(const FRecordset& Finished)
	{
		const FRecordset Waiting = Finished.Sudo().Filtered(&WaitsForAStep);
		std::optional<std::map<FQuantKey, double>> Untaken; // worked out only where a rule takes goods on
		const FChainPlan Plan = PlanOnward(Finished.Browse(Waiting.Ids()), [&](const FRecordset& Move)
		{
			if (!Untaken)
			{
				Untaken = ThereFor(Waiting, NoneOf(Waiting));
			}
			return LeftOf(Move, *Untaken);
		});
		if (Plan.Moves.empty())
		{
			return;
		}
		FTransferGroups Groups(Finished.Env());
		Groups.Keep(NoneOf(Finished), NoneOf(Finished), Plan, Waiting);
		const FRecordset Made = MakeChained(Waiting, Plan, {}, Groups);
		PutBetween(Made);
		Cast<FStockMove>(Made).ActionConfirm();
	}

	// speed: the quants the goods were brought to are read again for each step that hands them over
	void ProposeWhatNobodyTakes(const FRecordset& Finished)
	{
		const FRecordset Done = Finished.Sudo().Filtered(&IsDone);
		const FRecordset Left = (Done | BringingFor(Done)).Filtered(&OutlastsItsOrder);
		if (!Left.IsEmpty())
		{
			ProposeBackToStock(Left);
		}
	}

	void ProposeSurplusOf(const FRecordset& Moves)
	{
		const FRecordset Brought = BringingFor(Moves.Sudo()).Filtered(&IsDone);
		if (!Brought.IsEmpty())
		{
			ProposeBackToStock(Brought, true);
		}
	}

	void GiveWay(const FRecordset& Brought, const FQuantKey& Key, double Quantity)
	{
		const FRecordset Before = Brought.Sudo();
		const FRecordset Place = Before.Env()["stock.location"].Browse({Key.Location});
		const FRecordset Product = Before.Env()["product.product"].Browse({Key.Product});
		if (!KeepsStock(Place) || !CountsProduct(Product))
		{
			return; // nothing is held there
		}
		const std::map<FQuantKey, double> Left = LeftOfBrought(Before);
		const auto Lies = Left.find(Key);
		// What none of them took yet goes first, then what the steps after hold: its own, then those of what was added to it.
		double Over = Quantity - (Lies == Left.end() ? 0.0 : std::max(Lies->second, 0.0));
		const FRecordset Own = Unfinished(OnwardFrom(Before));
		const FRecordset Others = Unfinished(OnwardFrom(WithAdded(Before))) - Own;
		for (const FRecordset& After : {Own, Others})
		{
			std::vector<st_id> Lines = After.Mapped("move_line_ids").Ids();
			std::ranges::stable_sort(Lines, std::greater<>());
			for (const FRecordset&& Line : Before.Env()["stock.move.line"].Browse(Lines))
			{
				if (Over < QuantityStep / 2 || KeyOfLine(Line, false) != Key)
				{
					continue;
				}
				// What is picked is not let go of: the engine refuses to take it, and says for which transfer it is picked.
				Over -= Line.Get("picked").AsBool() ? Line.Get("quantity_product_uom").AsFloat() : LetGoOfPart(Line, Over);
			}
		}
		if (Over >= QuantityStep / 2)
		{
			const FEnv UserEnv = Brought.Env().Sudo(false);
			throw FError(FLocText::Format(LOCTEXT("WentOnAlready", "{0} of \"{1}\" went on from \"{2}\" with the next step already. Correct that step first."), RoundTo(Over, QuantityStep), NameForUser(UserEnv, Product), NameForUser(UserEnv, Place)));
		}
	}

	// ---- deadlines ----

	FRecordset WholeChain(const FRecordset& Moves)
	{
		FRecordset All = Moves.Sudo();
		for (FRecordset Step = All; !Step.IsEmpty();)
		{
			Step = Unfinished(Step.Mapped("move_dest_ids") | Step.Mapped("move_orig_ids")) - All;
			All = All | Step;
		}
		return All;
	}
	void ShiftDeadlines(const FRecordset& Moves, const std::map<st_id, FValue>& Before)
	{
		FRecordset Shifted = Moves.Sudo();
		for (const FRecordset&& Move : Moves.Sudo())
		{
			const FValue Had = Before.at(Move.Id());
			const FValue Has = Move.Get("date_deadline");
			// Of the chain only what the user may see: another company's moves past a transit place keep their own deadline.
			const FRecordset Reached = Moves.Browse((WholeChain(Move) - Shifted).Ids()).Seen();
			for (const FRecordset&& Other : Reached.Sudo())
			{
				Shifted = Shifted | Other;
				const FValue Theirs = Other.Get("date_deadline");
				const bool bByAsMuch = !Had.IsNull() && !Has.IsNull() && !Theirs.IsNull();
				const FValue Now = bByAsMuch ? FValue(FDatetimeValue{Theirs.AsDatetime().Micros + Has.AsDatetime().Micros - Had.AsDatetime().Micros}) : Has;
				Base::Write(Other, Other.Env().Vals({{"date_deadline", Now}, {"state", Other.Get("state")}}));
			}
		}
	}
} // namespace StockEngine

#undef LOCTEXT_NAMESPACE
