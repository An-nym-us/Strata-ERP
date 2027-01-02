// Which rule answers a need, and the moves that follow from it: from the place that needs the goods back to stock (pulled),
// all at once, and from where goods were brought on to where they are meant to go (pushed), the next step when one is done.
// Planned here, made in StockChain.cpp.
#include "StockChain.h"
#include "StockBrought.h"
#include "Strata/Base.h"
#include "stock/StockEngineParts.h"
#include "stock/StockMoves.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Stock"

namespace StockEngine
{
	namespace
	{
		constexpr int64_t MicrosPerDay = 86400000000;

		// What a rule says, read once for a plan.
		struct FRuleRow
		{
			st_id Id = 0, Route = 0, Warehouse = 0, NextWarehouse = 0, From = 0, To = 0, Operation = 0, Partner = 0;
			st_id FirstStop = 0; // where its operation puts goods down, for the steps after it to take on; 0: at its own end
			std::string Procure;
			bool bTransparent = false, bPropagate = false;
			int64_t Delay = 0; // in microseconds
		};

		// What is asked for, and where the search for its rule stands.
		struct FNeed
		{
			st_id Product = 0, Place = 0, Warehouse = 0, Company = 0;
			std::vector<st_id> Routes; // those the move names itself, and those of the packages its goods came in
		};

		// Plans the chains of the drafts of one confirmation. Rules, routes and warehouses are the company's configuration,
		// which decides whoever confirms.
		// access: read as the system, of the drafts' own companies alone (RulesAt); the drafts are the user's
		// (RequirePlacesSeen, asked by the step)
		class FChainPlanner
		{
		public:
			explicit FChainPlanner(const FEnv& InUserEnv)
				: UserEnv(InUserEnv), System(InUserEnv.Sudo())
			{
			}
			FChainPlanner(const FChainPlanner&) = delete;
			FChainPlanner& operator=(const FChainPlanner&) = delete;
			FChainPlanner(FChainPlanner&&) = delete;
			FChainPlanner& operator=(FChainPlanner&&) = delete;
			~FChainPlanner() = default;
			// What was planned, for whoever takes it over.
			FChainPlan& Planned() noexcept
			{
				return Plan;
			}
			void Add(const FRecordset& Draft);
			void AddOnward(const FRecordset& Done, const FLeftOf& LeftOf);
			// The rule that takes on such goods of a done move; none when they stay.
			const FRuleRow* RuleOnward(const FRecordset& Done, const FQuantKey& Goods);
			const FRuleRow& RuleFor(const FNeed& Need);
			FNeed NeedOf(const FRecordset& Move, st_id Place);
			bool IsWithin(st_id Place, st_id Other);
			// Where a move of a pull rule ends when its goods are needed at `Place`: there, or where the first of its steps does.
			st_id EndOf(const FRuleRow& Rule, st_id Place);

		private:
			const FEnv UserEnv, System;
			FChainPlan Plan{};
			std::map<std::pair<st_id, bool>, std::vector<FRuleRow>> RulesOfPlace{}; // by place, pushed or pulled
			std::map<st_id, std::vector<st_id>> Above{}, ProductRoutes{}, WarehouseRoutes{}, PackageRoutes{};
			// What moves planned before take of a product at a place, by the owner and the lots they ask for.
			std::map<std::pair<st_id, st_id>, std::map<std::pair<st_id, std::vector<st_id>>, double>> Promised{};
			double LeftIn(const FStockAsked& Asked, st_id Place);

			const std::vector<st_id>& PlaceAndAbove(st_id Place);
			const std::vector<st_id>& RoutesOfProduct(st_id Product);
			const std::vector<st_id>& RoutesOfWarehouse(st_id Warehouse);
			const std::vector<st_id>& RoutesOfPackage(st_id Package);
			const std::vector<FRuleRow>& RulesAt(st_id Place, bool bPushed, st_id Company);
			const FRuleRow* Find(const FNeed& Need, bool bPushed);
			void RefuseCircle(std::vector<st_id>& Used, const FRuleRow& Rule) const;
			double ShortOf(const FStockAsked& Asked, double Wanted);
			void FollowRule(FPlannedMove& Next, const FRuleRow& Rule, const FNeed& Need);
			void Pull(const FRecordset& Draft, double Quantity, bool bShort);
			void Push(const FRecordset& Draft, FNeed Need, double Quantity);
			FNeed NeedAt(const FRecordset& Done, const FQuantKey& Goods);
			[[nodiscard]] static bool TakesOn(const FRecordset& Move, const FRuleRow& Rule, st_id Place);
			st_id PushedTo(const FRuleRow& Rule, st_id Final);
			[[nodiscard]] st_id WarehouseOf(st_id Place, st_id Otherwise) const;
		};

		// The place and those above it, the nearest first.
		const std::vector<st_id>& FChainPlanner::PlaceAndAbove(st_id Place)
		{
			const auto [Found, bNew] = Above.try_emplace(Place);
			for (FRecordset At = System["stock.location"].Browse({Place}); bNew && !At.IsEmpty(); At = At.Related("location_id"))
			{
				Found->second.push_back(At.Id());
			}
			return Found->second;
		}
		bool FChainPlanner::IsWithin(st_id Place, st_id Other)
		{
			const std::vector<st_id>& Chain = PlaceAndAbove(Place);
			return std::ranges::find(Chain, Other) != Chain.end();
		}
		st_id FChainPlanner::EndOf(const FRuleRow& Rule, st_id Place)
		{
			return Rule.FirstStop == 0 || IsWithin(Place, Rule.FirstStop) ? Place : Rule.FirstStop;
		}
		// The routes the product names, and its category and those above it.
		const std::vector<st_id>& FChainPlanner::RoutesOfProduct(st_id Product)
		{
			const auto [Found, bNew] = ProductRoutes.try_emplace(Product);
			if (bNew)
			{
				const FRecordset One = System["product.product"].Browse({Product});
				FRecordset Routes = One.Related("route_ids");
				for (FRecordset Category = One.Related("categ_id"); !Category.IsEmpty(); Category = Category.Related("parent_id"))
				{
					Routes = Routes | Category.Related("route_ids");
				}
				Found->second = Routes.Ids();
			}
			return Found->second;
		}
		const std::vector<st_id>& FChainPlanner::RoutesOfWarehouse(st_id Warehouse)
		{
			const auto [Found, bNew] = WarehouseRoutes.try_emplace(Warehouse);
			if (bNew && (Warehouse != 0))
			{
				Found->second = Base::Search(System["stock.route"], FDomain{{.Field = "warehouse_ids", .OperatorCode = ST_EQ, .Value = FValue::Ref(Warehouse)}, {.Field = "active", .OperatorCode = ST_EQ, .Value = true}}).Ids();
			}
			return Found->second;
		}
		// The routes that the types of the package name, and of those it is in.
		const std::vector<st_id>& FChainPlanner::RoutesOfPackage(st_id Package)
		{
			const auto [Found, bNew] = PackageRoutes.try_emplace(Package);
			for (FRecordset One = System["stock.package"].Browse({Package}); bNew && Package != 0 && !One.IsEmpty(); One = One.Related("parent_package_id"))
			{
				for (const st_id Route : One.Related("package_type_id").Related("route_ids").Ids())
				{
					Found->second.push_back(Route);
				}
			}
			return Found->second;
		}
		// The rules that bring goods to the place (pulled), or take on goods that arrive there (pushed), in the order they
		// are tried: by route, then by rule. Only those in use, with an operation of the company, and of the company or
		// of every company.
		const std::vector<FRuleRow>& FChainPlanner::RulesAt(st_id Place, bool bPushed, st_id Company)
		{
			const auto [Found, bNew] = RulesOfPlace.try_emplace({Place, bPushed});
			if (!bNew)
			{
				return Found->second; // a place is one company's, or shared by drafts of one company (Add)
			}
			const FDomain InUse{{.Field = bPushed ? "location_src_id" : "location_dest_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Place)}, {.Field = "action", .OperatorCode = ST_NE, .Value = bPushed ? "pull" : "push"}, {.Field = "active", .OperatorCode = ST_EQ, .Value = true}, {.Field = "route_id.active", .OperatorCode = ST_EQ, .Value = true}, {.Field = "picking_type_id.active", .OperatorCode = ST_EQ, .Value = true}, {.Field = "picking_type_id.company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company)}};
			const FDomain OfCompany = FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company)}};
			FRecordset Rules = Base::Search(System["stock.rule"], (InUse && OfCompany).OrderBy("sequence, id"));
			Rules = Rules.Sorted([](const FRecordset& Rule)
			{ return std::make_pair(Rule.Related("route_id").Get("sequence").AsInt(), Rule.Related("route_id").Id()); });
			for (const FRecordset&& Rule : Rules)
			{
				const st_id FirstStop = Rule.Get("location_dest_from_rule").AsBool() ? 0 : IdIn(Rule.Related("picking_type_id"), "default_location_dest_id");
				Found->second.push_back({.Id = Rule.Id(), .Route = IdIn(Rule, "route_id"), .Warehouse = IdIn(Rule, "warehouse_id"), .NextWarehouse = IdIn(Rule, "propagate_warehouse_id"), .From = IdIn(Rule, "location_src_id"), .To = IdIn(Rule, "location_dest_id"), .Operation = IdIn(Rule, "picking_type_id"), .Partner = IdIn(Rule, "partner_address_id"), .FirstStop = FirstStop, .Procure = std::string(Rule.Get("procure_method").AsStr()), .bTransparent = Rule.Get("auto").AsStr() == "transparent", .bPropagate = Rule.Get("propagate_cancel").AsBool(), .Delay = Rule.Get("delay").AsInt() * MicrosPerDay});
			}
			return Found->second;
		}

		// As Odoo 19 looks for one: at the place itself, then at each place above it; there, of the routes the move names,
		// then those of its product and its category, then those of the warehouse, the first rule of that warehouse or of
		// none. Nothing when there is none.
		const FRuleRow* FChainPlanner::Find(const FNeed& Need, bool bPushed)
		{
			for (const st_id Place : PlaceAndAbove(Need.Place))
			{
				const std::vector<FRuleRow>& Rules = RulesAt(Place, bPushed, Need.Company);
				for (const std::vector<st_id>* Routes : {&Need.Routes, &RoutesOfProduct(Need.Product), &RoutesOfWarehouse(Need.Warehouse)})
				{
					const auto Fits = [&](const FRuleRow& Rule)
					{ return std::ranges::find(*Routes, Rule.Route) != Routes->end() && (!Rule.Warehouse || !Need.Warehouse || Rule.Warehouse == Need.Warehouse); };
					const auto Rule = std::ranges::find_if(Rules, Fits);
					if (Rule != Rules.end())
					{
						return &*Rule;
					}
				}
			}
			return nullptr;
		}
		const FRuleRow& FChainPlanner::RuleFor(const FNeed& Need)
		{
			const FRuleRow* const Rule = Find(Need, false);
			if (Rule == nullptr)
			{
				throw FError(FLocText::Format(LOCTEXT("NoRule", "No rule says how to bring \"{0}\" to \"{1}\". Check the routes of the product, its category and the warehouse."), NameForUser(UserEnv, System["product.product"].Browse({Need.Product})), NameForUser(UserEnv, System["stock.location"].Browse({Need.Place}))));
			}
			return *Rule;
		}
		// A chain that comes to the same rule again would never end.
		void FChainPlanner::RefuseCircle(std::vector<st_id>& Used, const FRuleRow& Rule) const
		{
			if (std::ranges::find(Used, Rule.Id) == Used.end())
			{
				Used.push_back(Rule.Id);
				return;
			}
			std::string Names;
			for (const st_id Id : Used)
			{
				Names += (Names.empty() ? "" : ", ") + NameForUser(UserEnv, System["stock.rule"].Browse({Id}));
			}
			throw FError(FLocText::Format(LOCTEXT("RuleCircle", "These rules lead back to where they began, so the goods would never arrive: {0}. Change one of them."), Names));
		}

		st_id FChainPlanner::WarehouseOf(st_id Place, st_id Otherwise) const
		{
			const st_id Own = IdIn(System["stock.location"].Browse({Place}), "warehouse_id");
			return (Own != 0) ? Own : Otherwise;
		}
		FNeed FChainPlanner::NeedOf(const FRecordset& Move, st_id Place)
		{
			const st_id Said = IdIn(Move, "warehouse_id");
			return {.Product = IdIn(Move, "product_id"), .Place = Place, .Warehouse = WarehouseOf(Place, (Said != 0) ? Said : IdIn(Move.Related("picking_type_id"), "warehouse_id")), .Company = IdIn(Move, "company_id"), .Routes = Move.Related("route_ids").Ids()};
		}

		// Whether two who ask for these owners' stock and these lots may be after the same goods.
		bool MayMeet(const std::pair<st_id, std::vector<st_id>>& One, const std::pair<st_id, std::vector<st_id>>& Other)
		{
			const bool bOwners = One.first == Other.first || (One.first == 0) || (Other.first == 0); // none: a vendor's too
			const bool bLots = One.second.empty() || Other.second.empty() || std::ranges::any_of(One.second, [&](st_id Lot)
			{ return std::ranges::find(Other.second, Lot) != Other.second.end(); });
			return bOwners && bLots;
		}
		// What a move asking so finds free in a place and all under it, once what the moves planned before take there is taken off.
		double FChainPlanner::LeftIn(const FStockAsked& Asked, st_id Place)
		{
			double Free = 0;
			for (const std::vector<FValue>& Row : System["stock.quant"].ReadGroup(MayTake(PlacesToTakeFrom(System, Place), Asked), {"product_id"}, {"quantity:sum", "reserved_quantity:sum"}))
			{
				Free = Row.at(1).AsFloat() - Row.at(2).AsFloat();
			}
			const std::pair Kind{Asked.Owner, Asked.Lots};
			for (const auto& [Where, Before] : Promised)
			{
				for (const auto& [Other, Taken] : Before)
				{
					Free -= Where.first == Asked.Product && IsWithin(Where.second, Place) && MayMeet(Kind, Other) ? Taken : 0;
				}
			}
			return Free;
		}

		// How much of `Wanted` is not free of the stock a move asking so may take (MayTake, as its reservation will), once what
		// the moves planned before take of it is taken off.
		// review: read before anyone's quants are kept, as Odoo does: of two who confirm at once both may count on the same
		// stock, and one then waits for more to come in, as any move from stock does
		double FChainPlanner::ShortOf(const FStockAsked& Asked, double Wanted)
		{
			if (!KeepsStock(System["stock.location"].Browse({Asked.Place})))
			{
				return 0; // a vendor or production gives without end
			}
			double Free = LeftIn(Asked, Asked.Place);
			for (const st_id Higher : PlaceAndAbove(Asked.Place))
			{ // one who takes from a place this is a part of may need what lies here: no more is given than is left there (888)
				if (Higher != Asked.Place && Promised.contains({Asked.Product, Higher}))
				{
					Free = std::min(Free, LeftIn(Asked, Higher));
				}
			}
			const double Given = std::clamp(Free, 0.0, Wanted);
			Promised[{Asked.Product, Asked.Place}][{Asked.Owner, Asked.Lots}] += Given;
			const double Short = Wanted - Given;
			return Short < QuantityStep / 2 ? 0 : Short; // untested (< as <=): nothing is short by exactly half a step
		}

		// Has a planned move bring what is needed as a pull rule says: from where, to where, by whom, and so much earlier.
		void FChainPlanner::FollowRule(FPlannedMove& Next, const FRuleRow& Rule, const FNeed& Need)
		{
			Next.Rule = Rule.Id;
			Next.Operation = Rule.Operation;
			Next.From = Rule.From;
			Next.To = EndOf(Rule, Need.Place);
			Next.Final = Next.To == Need.Place ? 0 : Need.Place;
			Next.Warehouse = (Rule.Warehouse != 0) ? Rule.Warehouse : Need.Warehouse;
			Next.bPropagate = Rule.bPropagate;
			Next.Date -= Rule.Delay;
			Next.Deadline = Next.Deadline ? std::optional<int64_t>(*Next.Deadline - Rule.Delay) : std::nullopt;
		}

		// The moves that bring what the draft needs to where it starts: rule by rule back, until one takes it from stock.
		void FChainPlanner::Pull(const FRecordset& Draft, double Quantity, bool bShort)
		{
			std::vector<st_id> Used;
			FNeed Need = NeedOf(Draft, IdIn(Draft, "location_id"));
			// What a receipt from another warehouse waits for is that warehouse's to send, as its rule says.
			if (const st_id Sender = Draft.Related("rule_id").IsEmpty() ? 0 : IdIn(Draft.Related("rule_id"), "propagate_warehouse_id"); Sender != 0)
			{
				Need.Warehouse = WarehouseOf(Need.Place, Sender);
			}
			FStockAsked Asked = AskedBy(Draft); // of each step: from its own place, at its own time
			Asked.bAnyAge = false;              // each goes to a place of the company's own
			FPlannedMove Next;
			Next.Draft = Draft.Id();
			Next.bShort = bShort;
			Next.Date = Draft.Get("date").AsDatetime().Micros;
			const FValue Deadline = Draft.Get("date_deadline");
			Next.Deadline = Deadline.IsNull() ? std::nullopt : std::optional<int64_t>(Deadline.AsDatetime().Micros);
			while (KeepsStock(System["stock.location"].Browse({Need.Place}))) // a vendor or production gives without end
			{
				const FRuleRow& Rule = RuleFor(Need);
				RefuseCircle(Used, Rule);
				FollowRule(Next, Rule, Need);
				Next.Partner = (Rule.Partner != 0) ? Rule.Partner : IdIn(Draft, "partner_id");
				Asked.Place = Rule.From;
				Asked.Date = Next.Date;
				double Short = 0;
				if (Rule.Procure == "make_to_order")
				{
					Short = Quantity;
				}
				else if (Rule.Procure != "make_to_stock")
				{
					Short = ShortOf(Asked, Quantity);
				}
				if (!IsAboutZero(Quantity - Short))
				{
					Next.Procure = "make_to_stock";
					Next.Quantity = Quantity - Short;
					Plan.Moves.push_back(Next);
				}
				if (IsAboutZero(Short))
				{
					return;
				}
				Next.Procure = "make_to_order";
				Next.Quantity = Quantity = Short;
				Plan.Moves.push_back(Next);
				Next.Beside = NumberAs<int>(Plan.Moves.size()) - 1;
				++Next.Level;
				Need.Place = Rule.From;
				Need.Warehouse = WarehouseOf(Rule.From, (Rule.NextWarehouse != 0) ? Rule.NextWarehouse : Next.Warehouse);
			}
		}

		// Where a push rule brings goods that are meant for `Final`: to its own end, or right to theirs, when that lies within
		// it, or when both are outside the stock: what goes out goes to the place it was sent out for, a transit place too.
		st_id FChainPlanner::PushedTo(const FRuleRow& Rule, st_id Final)
		{
			const auto IsOutside = [&](st_id Place)
			{ return System["stock.location"].Browse({Place}).Get("usage").AsStr() != "internal"; };
			return Final != 0 && (IsWithin(Final, Rule.To) || (IsOutside(Rule.To) && IsOutside(Final))) ? Final : Rule.To;
		}
		// Whether the rule takes the move's goods on from where they lie: not to where they are, nor, as Odoo, what came back
		// to where it was returned from.
		bool FChainPlanner::TakesOn(const FRecordset& Move, const FRuleRow& Rule, st_id Place)
		{
			const FRecordset Returned = Move.Related("origin_returned_move_id");
			return Rule.To != Place && (Returned.IsEmpty() || Rule.To != IdIn(Returned, "location_dest_id"));
		}
		// The move that takes so much of a done move's goods on from where they arrived: the next step alone, as Odoo since 18;
		// the one after it is made when this one is done. A draft may be sent further itself, by rules without a step of their
		// own. `Need` says where the goods lie: below the move's own end when its lines put them on a shelf there. The next step
		// starts at that end all the same, or where its rule does when that is further in, as Odoo's.
		void FChainPlanner::Push(const FRecordset& Draft, FNeed Need, double Quantity)
		{
			std::vector<st_id> Used;
			const bool bDone = StateOf(Draft) == "done";
			const st_id End = IdIn(Draft, "location_dest_id");
			FPlannedMove Next;
			Next.Draft = Draft.Id();
			Next.bAfter = true;
			Next.Procure = "make_to_order";
			Next.Quantity = Quantity;
			Next.Partner = IdIn(Draft, "partner_id");
			const st_id Final = IdIn(Draft, "location_final_id");
			Next.Date = Draft.Get("date").AsDatetime().Micros;
			const FValue Deadline = Draft.Get("date_deadline");
			Next.Deadline = Deadline.IsNull() ? std::nullopt : std::optional<int64_t>(Deadline.AsDatetime().Micros);
			for (const FRuleRow* Rule = Find(Need, true); (Rule != nullptr) && TakesOn(Draft, *Rule, Need.Place); Rule = Find(Need, true))
			{
				const bool bAddsNoStep = Rule->bTransparent && (!bDone || Next.Beside >= 0); // what brings the goods here brings them on
				if (!bAddsNoStep && (!bDone || Next.Beside >= 0))
				{
					return; // a step for when these goods are there
				}
				RefuseCircle(Used, *Rule);
				Next.Date += Rule->Delay;
				if (bAddsNoStep)
				{
					if (Next.Beside < 0)
					{
						Plan.Redirects[Draft.Id()] = {.To = Rule->To, .Date = Next.Date};
					}
					else
					{
						Plan.Moves.back().To = Rule->To;
						Plan.Moves.back().Date = Next.Date;
					}
				}
				else
				{
					Next.Rule = Rule->Id;
					Next.Operation = Rule->Operation;
					Next.Warehouse = (Rule->Warehouse != 0) ? Rule->Warehouse : Need.Warehouse;
					Next.From = IsWithin(End, Rule->From) ? End : Rule->From;
					Next.To = PushedTo(*Rule, Final);
					Next.Final = Final != 0 ? Final : Next.To;
					Next.bPropagate = Rule->bPropagate;
					Plan.Moves.push_back(Next);
					Next.Beside = NumberAs<int>(Plan.Moves.size()) - 1;
				}
				Need.Place = Plan.Moves.empty() || bAddsNoStep ? Rule->To : Plan.Moves.back().To;
				Need.Warehouse = WarehouseOf(Need.Place, Need.Warehouse);
			}
		}

		// A move with others before it is supplied by them, and one with others after it is taken on by them. What a count
		// found is at that place, and stays there: it did not arrive.
		void FChainPlanner::Add(const FRecordset& Draft)
		{
			const std::string Supply(Draft.Get("procure_method").AsStr());
			if (Draft.Related("move_dest_ids").IsEmpty() && Draft.Related("location_id").Get("usage").AsStr() != "inventory")
			{
				Push(Draft, NeedOf(Draft, IdIn(Draft, "location_dest_id")), Draft.Get("product_qty").AsFloat());
			}
			if (Supply == "make_to_stock" || !Draft.Related("move_orig_ids").IsEmpty())
			{
				return;
			}
			const double Wanted = Draft.Get("product_qty").AsFloat();
			double Short = Wanted;
			if (Supply == "mts_else_mto")
			{
				Short = ShortOf(AskedBy(Draft), Wanted);
				Plan.Shorts[Draft.Id()] = Short;
			}
			if (!IsAboutZero(Short))
			{
				Pull(Draft, Short, !IsAboutZero(Wanted - Short));
			}
		}
		// What goods lying at that place, in that package, ask for next.
		FNeed FChainPlanner::NeedAt(const FRecordset& Done, const FQuantKey& Goods)
		{
			FNeed Need = NeedOf(Done, Goods.Location);
			const std::vector<st_id>& OfPackage = RoutesOfPackage(Goods.Package);
			Need.Routes.insert(Need.Routes.end(), OfPackage.begin(), OfPackage.end());
			return Need;
		}
		const FRuleRow* FChainPlanner::RuleOnward(const FRecordset& Done, const FQuantKey& Goods)
		{
			const FNeed Need = NeedAt(Done, Goods);
			const FRuleRow* const Rule = Find(Need, true);
			return Rule != nullptr && TakesOn(Done, *Rule, Need.Place) ? Rule : nullptr;
		}
		// What is left of a done move's goods, taken on by the rules there are now: each shelf and each package its lines put
		// them in is looked at by itself, as Odoo does, and what one rule takes on goes in one move. What no rule takes on stays.
		void FChainPlanner::AddOnward(const FRecordset& Done, const FLeftOf& LeftOf)
		{
			const FRecordset Lines = Done.Related("move_line_ids");
			if (Lines.Filtered([&](const FRecordset& Line)
			{ return RuleOnward(Done, KeyOfLine(Line, true)) != nullptr; })
			        .IsEmpty())
			{
				return;
			}
			struct FTaken
			{
				const FRuleRow* Rule = nullptr;
				FNeed Need{};
				double Quantity = 0;
			};
			std::vector<FTaken> Taken;
			for (const auto& [Goods, Left] : LeftOf(Done))
			{
				const FRuleRow* const Rule = RuleOnward(Done, Goods);
				if (Rule == nullptr)
				{
					continue;
				}
				const auto Same = std::ranges::find(Taken, Rule, &FTaken::Rule);
				FTaken& One = Same == Taken.end() ? Taken.emplace_back(FTaken{.Rule = Rule, .Need = NeedAt(Done, Goods)}) : *Same;
				One.Quantity += Left;
			}
			// Those that start further in take their goods first: one that starts at the move's end takes from any shelf there.
			std::ranges::stable_sort(Taken, std::greater<>(), [&](const FTaken& One)
			{ return PlaceAndAbove(One.Rule->From).size(); });
			for (const FTaken& One : Taken)
			{
				if (One.Quantity >= QuantityStep / 2)
				{
					Push(Done, One.Need, One.Quantity);
				}
			}
		}

		// A planner for each company, whose rules are its own.
		using FPlanners = std::map<st_id, FChainPlanner>;
		FChainPlanner& PlannerOf(FPlanners& Planners, const FRecordset& Move, const FEnv& UserEnv)
		{
			return Planners.try_emplace(IdIn(Move, "company_id"), UserEnv).first->second;
		}
		// All they planned, as one plan.
		FChainPlan TakePlans(FPlanners& Planners)
		{
			std::vector<FPlannedMove> Moves;
			std::map<st_id, double> Shorts;
			std::map<st_id, FRedirect> Redirects;
			for (auto& [Company, Planner] : Planners)
			{
				FChainPlan& Part = Planner.Planned();
				const int Before = NumberAs<int>(Moves.size());
				for (FPlannedMove& Move : Part.Moves)
				{
					Move.Beside += Move.Beside < 0 ? 0 : Before;
					Moves.push_back(std::move(Move));
				}
				Shorts.merge(Part.Shorts);
				Redirects.merge(Part.Redirects);
			}
			return {.Moves = std::move(Moves), .Shorts = std::move(Shorts), .Redirects = std::move(Redirects)};
		}
	} // namespace

	// speed: each draft is planned on its own, from rules, routes and warehouses read once for each company's drafts
	FChainPlan PlanChains(const FRecordset& Drafts)
	{
		FPlanners Planners;
		for (const FRecordset&& Draft : Drafts.Sudo())
		{
			PlannerOf(Planners, Draft, Drafts.Env()).Add(Draft);
		}
		return TakePlans(Planners);
	}
	FChainPlan PlanOnward(const FRecordset& DoneMoves, const FLeftOf& LeftOf)
	{
		FPlanners Planners;
		for (const FRecordset&& Move : DoneMoves.Sudo())
		{
			PlannerOf(Planners, Move, DoneMoves.Env()).AddOnward(Move, LeftOf);
		}
		return TakePlans(Planners);
	}

	namespace
	{
		// Which rule takes on each of the goods the moves brought; nothing is said of goods that all lie at one place in one
		// package, as they can only go together.
		std::map<FQuantKey, st_id> RulesOfBrought(const FRecordset& Done)
		{
			std::set<std::pair<st_id, st_id>> Spots; // by place and package
			for (const FRecordset&& Line : Done.Related("move_line_ids"))
			{
				const FQuantKey Key = KeyOfLine(Line, true);
				Spots.emplace(Key.Location, Key.Package);
			}
			std::map<FQuantKey, st_id> Rules;
			if (Spots.size() < 2)
			{
				return Rules; // speed: no rule is looked for where there is nothing to choose
			}
			FChainPlanner Planner(Done.Env());
			for (const FRecordset&& Move : Done)
			{
				for (const FRecordset&& Line : Move.Related("move_line_ids"))
				{
					const FQuantKey Key = KeyOfLine(Line, true);
					if (const FRuleRow* const Rule = Planner.RuleOnward(Move, Key); Rule != nullptr)
					{
						Rules.try_emplace(Key, Rule->Id);
					}
				}
			}
			return Rules;
		}
	} // namespace

	// A step whose rule takes on none of what was brought was made by rules that somebody changed since: goods no rule takes
	// on are such a step's, the one's that starts nearest above them. A step whose rule stands never takes them.
	std::map<FQuantKey, st_id> StepsTakingOn(const FRecordset& Origins, const FRecordset& Steps, const std::map<FQuantKey, double>& Goods)
	{
		const std::map<FQuantKey, st_id> Rules = RulesOfBrought(Origins.Filtered([](const FRecordset& Move)
		{ return StateOf(Move) == "done"; }));
		std::map<st_id, FRecordset> StartOf; // by the rule of the step
		std::set<st_id> Standing;
		for (const FRecordset&& Step : Steps)
		{
			const st_id Rule = IdIn(Step, "rule_id");
			StartOf.try_emplace(Rule, Step.Related("location_id"));
			if (std::ranges::any_of(Rules, [Rule](const auto& Brought)
			{ return Brought.second == Rule; }))
			{
				Standing.insert(Rule);
			}
		}
		std::map<FQuantKey, st_id> Whose;
		for (const auto& [Key, Quantity] : Goods)
		{
			if (const auto Own = Rules.find(Key); Own != Rules.end() && Standing.contains(Own->second))
			{
				Whose[Key] = Own->second;
				continue;
			}
			const FRecordset Place = Origins.Env()["stock.location"].Browse({Key.Location});
			FRecordset Nearest;
			for (const auto& [Rule, Start] : StartOf)
			{
				if (!Standing.contains(Rule) && Stock::IsWithin(Place, Start) && (!Whose.contains(Key) || Stock::IsWithin(Start, Nearest)))
				{
					Whose[Key] = Rule;
					Nearest = Start;
				}
			}
		}
		return Whose;
	}

	// Needs a rule answers alike are written together, so that what a move's write asks and keeps is asked and kept once.
	void AnswerNeeds(const FRecordset& Needs)
	{
		struct FAnswer
		{
			FVals Values;
			std::vector<st_id> Moves{};
		};
		FPlanners Planners;
		std::map<std::tuple<st_id, st_id, int64_t, int64_t, std::optional<int64_t>>, FAnswer> Alike; // by rule, end, last place, day and deadline
		for (const FRecordset&& Need : Needs)
		{
			const FRecordset Read = Need.Sudo();
			FChainPlanner& Planner = PlannerOf(Planners, Read, Needs.Env());
			const FRuleRow& Rule = Planner.RuleFor(Planner.NeedOf(Read, IdIn(Read, "location_dest_id")));
			const st_id Place = IdIn(Read, "location_dest_id");
			const st_id End = Planner.EndOf(Rule, Place);
			FVals Values = Need.Env().Vals({{"location_id", FValue::Ref(Rule.From)}, {"location_dest_id", FValue::Ref(End)}, {"location_final_id", End == Place ? Read.Get("location_final_id") : FValue::Ref(Place)}, {"picking_type_id", FValue::Ref(Rule.Operation)}, {"rule_id", FValue::Ref(Rule.Id)}, {"procure_method", FValue(std::string_view(Rule.Procure))}, {"propagate_cancel", Rule.bPropagate}, {"date", FValue(FDatetimeValue{Read.Get("date").AsDatetime().Micros - Rule.Delay})}});
			if (Rule.Partner != 0)
			{
				Values.Set("partner_id", FValue::Ref(Rule.Partner));
			}
			if (const FValue Deadline = Read.Get("date_deadline"); !Deadline.IsNull())
			{
				Values.Set("date_deadline", FValue(FDatetimeValue{Deadline.AsDatetime().Micros - Rule.Delay}));
			}
			const FValue Deadline = Values.Get("date_deadline");
			const std::tuple Key(Rule.Id, End, Values.Get("location_final_id").AsInt(), Values.Get("date").AsDatetime().Micros, Deadline.IsNull() ? std::nullopt : std::optional(Deadline.AsDatetime().Micros));
			Alike.try_emplace(Key, Values).first->second.Moves.push_back(Need.Id());
		}
		for (const auto& [Key, Answer] : Alike)
		{
			Base::Write(Needs.Browse(Answer.Moves), Answer.Values);
		}
	}
} // namespace StockEngine

#undef LOCTEXT_NAMESPACE
