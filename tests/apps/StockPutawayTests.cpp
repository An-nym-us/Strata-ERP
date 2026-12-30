// Which shelf goods are put on: the rule that is most about them, the room a shelf has by weight, quantity, packages and
// what lies there, two who fill one shelf at once, and whose rules and categories they are.
#include "StockChainWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"
#include "worlds/StockWorld.h"

#include <cstddef>
#include <map>
#include <vector>

using namespace Strata;
using namespace StockChainWorld;

namespace
{
	struct FShelvesWorld : FChainWorld
	{
		st_id Left = 0, Right = 0, Top = 0;

		FShelvesWorld() noexcept(false)
		{
			AsSystem([&](FEnv& Env)
			{
				Left = MakePlace(Env, "A Left");
				Right = MakePlace(Env, "B Right");
				Top = MakePlace(Env, "C Top");
				Env.Commit();
			});
		}
		FShelvesWorld(const FShelvesWorld&) = delete;
		FShelvesWorld& operator=(const FShelvesWorld&) = delete;
		FShelvesWorld(FShelvesWorld&&) = delete;
		FShelvesWorld& operator=(FShelvesWorld&&) = delete;
		~FShelvesWorld() = default;
		// A rule of the shelf: goods go to `To`.
		FRecordset AddRule(const FEnv& Env, st_id To, FStockValues More = {}) const
		{
			FVals Vals = Env.Vals({{"location_in_id", FValue::Ref(Shelf)}, {"location_out_id", FValue::Ref(To)}, {"company_id", FValue::Ref(Company)}});
			for (const auto& Each : More)
			{
				Vals.Set(Each.first, Each.second);
			}
			return Base::Create(Env["stock.putaway.rule"], Vals);
		}
		// A category given to the left, the right and the top shelf, and a rule that seeks the first of them with room.
		[[nodiscard]] st_id Limit(const FEnv& Env, FStockValues Limits) const
		{
			const st_id Category = Base::Create(Env["stock.storage.category"], Env.Vals(Limits)).Id();
			Base::Write(Env["stock.location"].Browse({Left, Right, Top}), Env.Vals({{"storage_category_id", FValue::Ref(Category)}}));
			AddRule(Env, Shelf, {{"sublocation", "closest_location"}, {"storage_category_id", FValue::Ref(Category)}});
			return Category;
		}
		static void AddCapacity(const FEnv& Env, st_id Category, const char* Of, st_id Id, double Quantity)
		{
			Base::Create(Env["stock.storage.category.capacity"], Env.Vals({{"storage_category_id", FValue::Ref(Category)}, {Of, FValue::Ref(Id)}, {"quantity", FValue(Quantity)}}));
		}
		// Where a receipt of so much of a product (the lamp when none) is put.
		[[nodiscard]] st_id PutWhere(const FEnv& Env, double Quantity, st_id Item = 0) const
		{
			const FRecordset Move = MoveOf(Env, MakeMove(Env, Vendors, Shelf, Receipts, Quantity, 0, Item));
			Move.Call(Stock::ConfirmMoves);
			return Move.Related("move_line_ids").Related("location_dest_id").Id();
		}
	};

	void RuleTests()
	{
		Run("stock putaway: the rule most about the goods is taken: their product before their category, that before the one above, that before any", []
		{
			const FShelvesWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Lights = Base::Create(Env["product.category"], Env.Vals({{"name", "Lights"}}));
				const FRecordset Lamps = Base::Create(Env["product.category"], Env.Vals({{"name", "Lamps"}, {"parent_id", FValue::Ref(Lights.Id())}}));
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"categ_id", FValue::Ref(Lamps.Id())}}));
				CHECK_EQ(World.PutWhere(Env, 1), World.Shelf); // no rule
				const st_id Floor = World.MakePlace(Env, "Floor");
				World.AddRule(Env, Floor, {{"sequence", 1}});
				CHECK_EQ(World.PutWhere(Env, 1), Floor);
				World.AddRule(Env, World.Top, {{"category_id", FValue::Ref(Lights.Id())}, {"sequence", 5}});
				CHECK_EQ(World.PutWhere(Env, 1), World.Top);
				World.AddRule(Env, World.Right, {{"category_id", FValue::Ref(Lamps.Id())}, {"sequence", 6}});
				CHECK_EQ(World.PutWhere(Env, 1), World.Right);
				const FRecordset OfProduct = World.AddRule(Env, World.Left, {{"product_id", FValue::Ref(World.Product)}, {"sequence", 9}});
				CHECK_EQ(World.PutWhere(Env, 1), World.Left);
				CHECK_EQ(World.PutWhere(Env, 1, World.Desk), Floor);                                            // which none of them is about
				World.AddRule(Env, World.Right, {{"product_id", FValue::Ref(World.Product)}, {"sequence", 3}}); // as much about it, and before
				CHECK_EQ(World.PutWhere(Env, 1), World.Right);
				Base::Write(Base::Search(Env["stock.putaway.rule"], FDomain{{.Field = "sequence", .OperatorCode = ST_EQ, .Value = 3}}), Env.Vals({{"active", false}}));
				CHECK_EQ(World.PutWhere(Env, 1), World.Left);
				// A place no longer in use, or taken from under the shelf, is not chosen.
				const st_id Elsewhere = Base::Create(Env["stock.location"], Env.Vals({{"name", "Elsewhere"}, {"company_id", FValue::Ref(World.Company)}, {"location_id", FValue::Ref(World.Shelf)}})).Id();
				Base::Write(OfProduct, Env.Vals({{"location_out_id", FValue::Ref(Elsewhere)}}));
				CHECK_EQ(World.PutWhere(Env, 0.5), Elsewhere);
				Base::Search(Env["stock.move"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "assigned"}}).Call(Stock::CancelMoves);
				Base::Write(Env["stock.location"].Browse({Elsewhere}), Env.Vals({{"active", false}}));
				CHECK_EQ(World.PutWhere(Env, 1), World.Right);
			});
		});

		Run("stock putaway: goods go where they went last; a place a person chose, and one of a picked line, stays", []
		{
			const FShelvesWorld World;
			AsSystem([&](FEnv& Env)
			{
				World.AddRule(Env, World.Shelf, {{"sublocation", "last_used"}});
				CHECK_EQ(World.PutWhere(Env, 1), World.Shelf);
				const FRecordset Move = MoveOf(Env, World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 2));
				Move.Call(Stock::ConfirmMoves);
				Base::Write(Move.Related("move_line_ids"), Env.Vals({{"location_dest_id", FValue::Ref(World.Right)}}));
				Move.Call(Stock::ReserveMoves);
				CHECK_EQ(Move.Related("move_line_ids").Related("location_dest_id").Id(), World.Right);
				Move.Call(Stock::FinishMoves, false);
				CHECK_EQ(World.PutWhere(Env, 1), World.Right);
				CHECK_EQ(World.PutWhere(Env, 1, World.Desk), World.Shelf); // another product was never there
				CheckStockHolds(Env);
			});
		});
	}

	void RoomTests()
	{
		Run("stock putaway: a shelf takes as many as its category says, those on their way counted; a full one is passed over, and all full, the goods stay below", []
		{
			const FShelvesWorld World;
			AsSystem([&](FEnv& Env)
			{
				FShelvesWorld::AddCapacity(Env, World.Limit(Env, {{"name", "Small"}}), "product_id", World.Product, 10);
				CHECK_EQ(World.PutWhere(Env, 6), World.Left);
				CHECK_EQ(World.PutWhere(Env, 6), World.Right);              // 6 are on their way to the left
				CHECK_EQ(World.PutWhere(Env, 4), World.Left);               // exactly full
				CHECK_EQ(World.PutWhere(Env, 11), World.Shelf);             // nowhere room for all of it
				CHECK_EQ(World.PutWhere(Env, 100, World.Desk), World.Left); // the category does not limit desks
				Base::Search(Env["stock.move"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "assigned"}}).Call(Stock::FinishMoves, false);
				CHECK_EQ(World.PutWhere(Env, 1), World.Right); // what lies there counts as well, and it has some already
				CHECK_EQ(World.PutWhere(Env, 4), World.Top);
				CheckStockHolds(Env);
			});
		});

		Run("stock putaway: several moves of one call fill the shelves one after the other, none too full", []
		{
			const FShelvesWorld World;
			AsSystem([&](FEnv& Env)
			{
				FShelvesWorld::AddCapacity(Env, World.Limit(Env, {{"name", "Small"}}), "product_id", World.Product, 100);
				std::vector<st_id> Moves;
				Moves.reserve(200);
				for (int Index = 0; Index < 200; ++Index)
				{
					Moves.push_back(World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 1.5));
				}
				Env["stock.move"].Browse(Moves).Call(Stock::ConfirmMoves);
				std::map<st_id, double> On;
				for (const FRecordset&& Line : Env["stock.move"].Browse(Moves).Mapped("move_line_ids"))
				{
					On[Line.Related("location_dest_id").Id()] += NumberOf(Line, "quantity");
				}
				CHECK(IsSame(On[World.Left], 99) && IsSame(On[World.Right], 99) && IsSame(On[World.Top], 99) && IsSame(On[World.Shelf], 3));
			});
		});

		Run("stock putaway: a shelf bears its weight, and takes goods beside others only as its category says", []
		{
			const FShelvesWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"weight", FValue(2.0)}}));
				Base::Write(Env["product.product"].Browse({World.Desk}), Env.Vals({{"weight", FValue(30.0)}}));
				const FRecordset Category = Env["stock.storage.category"].Browse({World.Limit(Env, {{"name", "Light"}, {"max_weight", FValue(50.0)}})});
				CHECK_EQ(World.PutWhere(Env, 11), World.Left);
				CHECK_EQ(World.PutWhere(Env, 1, World.Desk), World.Right); // 22 and 30 are more than 50
				CHECK_EQ(World.PutWhere(Env, 14), World.Left);             // 50, no more
				CHECK_EQ(World.PutWhere(Env, 1), World.Right);
				Base::Write(Category, Env.Vals({{"max_weight", FValue(0.0)}, {"allow_new_product", "same"}})); // no limit
				CHECK_EQ(World.PutWhere(Env, 100), World.Left);
				CHECK_EQ(World.PutWhere(Env, 1, World.Desk), World.Top); // the others have lamps
				Base::Write(Category, Env.Vals({{"allow_new_product", "empty"}}));
				CHECK_EQ(World.PutWhere(Env, 1), World.Shelf); // something is on its way to each
				CHECK_ERROR("cannot be negative", Env.Atomic([&]
				{ Base::Write(Category, Env.Vals({{"max_weight", FValue(-1.0)}})); }));
			});
		});

		Run("stock putaway: a package goes to one shelf with all it holds, and a shelf takes so many of a type", []
		{
			const FShelvesWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Pallet = Base::Create(Env["stock.package.type"], Env.Vals({{"name", "Pallet"}})).Id();
				const st_id Category = World.Limit(Env, {{"name", "Pallets"}});
				FShelvesWorld::AddCapacity(Env, Category, "package_type_id", Pallet, 1);
				FShelvesWorld::AddCapacity(Env, Category, "product_id", World.Product, 1); // of loose lamps
				const auto ReceivePallet = [&]
				{
					const st_id Package = Base::Create(Env["stock.package"], Env.Vals({{"name", "PAL"}, {"package_type_id", FValue::Ref(Pallet)}})).Id();
					FRecordset Moves = Env["stock.move"];
					for (const st_id Item : {World.Product, World.Desk})
					{
						const FRecordset Move = MoveOf(Env, World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 5, 0, Item));
						Base::Write(FEngineWorld::MakeLine(Env, Move, World.Vendors, 5), Env.Vals({{"result_package_id", FValue::Ref(Package)}}));
						Moves = Moves | Move;
					}
					Moves.Call(Stock::ConfirmMoves);
					Moves.Call(Stock::ReserveMoves);
					const std::vector<st_id> Shelves = Moves.Mapped("move_line_ids").Mapped("location_dest_id").Ids();
					CHECK_EQ(Shelves.size(), size_t(1));
					return Shelves.front();
				};
				CHECK_EQ(ReceivePallet(), World.Left);
				CHECK_EQ(ReceivePallet(), World.Right);
				CHECK_ERROR("of one product or of one package type", Env.Atomic([&]
				{ Base::Create(Env["stock.storage.category.capacity"], Env.Vals({{"storage_category_id", FValue::Ref(Category)}, {"quantity", FValue(1.0)}})); }));
			});
		});

		Run("stock putaway: of two who put goods on one shelf at once, the second counts what the first brings and takes the next", []
		{
			const FShelvesWorld World;
			st_id First = 0;
			st_id Second = 0;
			AsSystem([&](FEnv& Env)
			{
				FShelvesWorld::AddCapacity(Env, World.Limit(Env, {{"name", "Small"}}), "product_id", World.Product, 10);
				First = World.MakeMove(Env, World.Vendors, World.Shelf, 0, 6);
				Second = World.MakeMove(Env, World.Vendors, World.Shelf, 0, 6);
				Env.Commit();
			});
			CHECK_EQ(AtOnce(StepOn(Stock::ConfirmMoves, First), StepOn(Stock::ConfirmMoves, Second)), "");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(MoveOf(Env, First).Related("move_line_ids").Related("location_dest_id").Id(), World.Left);
				CHECK_EQ(MoveOf(Env, Second).Related("move_line_ids").Related("location_dest_id").Id(), World.Right);
			});
		});
	}

	void AccessTests()
	{
		Run("stock putaway: rules and storage categories are kept by administrators, of one company each, and lead under the place they are of", []
		{
			const FShelvesWorld World;
			MultiCompany(true);
			const st_id SouthShelf = FShelvesWorld::MakeOtherWarehouse(World.South);
			st_id SouthRule = 0;
			st_id SouthCategory = 0;
			st_id Rule = 0;
			AsSystem([&](FEnv& Env)
			{
				SouthCategory = Base::Create(Env["stock.storage.category"], Env.Vals({{"name", "South's"}, {"company_id", FValue::Ref(World.South)}})).Id();
				SouthRule = Base::Create(Env["stock.putaway.rule"], Env.Vals({{"location_in_id", FValue::Ref(SouthShelf)}, {"location_out_id", FValue::Ref(SouthShelf)}, {"company_id", FValue::Ref(World.South)}})).Id();
				Rule = World.AddRule(Env, World.Left).Id();
				CHECK_ERROR("under the place they arrive in", Env.Atomic([&]
				{ World.AddRule(Env, World.Output); }));
				CHECK_ERROR("of its own company", Env.Atomic([&]
				{ World.AddRule(Env, World.Left, {{"company_id", FValue::Ref(World.South)}}); }));
				CHECK_ERROR("of its own company", Env.Atomic([&]
				{ World.AddRule(Env, World.Left, {{"company_id", FValue()}}); }));
				CHECK_ERROR("of the place's company", Env.Atomic([&]
				{ Base::Write(Env["stock.location"].Browse({World.Left}), Env.Vals({{"storage_category_id", FValue::Ref(SouthCategory)}})); }));
				CHECK_ERROR("among those of a storage category", Env.Atomic([&]
				{ World.AddRule(Env, World.Left, {{"sublocation", "closest_location"}}); }));
				const FRecordset Everybodys = Base::Create(Env["stock.storage.category"], Env.Vals({{"name", "Anybody's"}}));
				Base::Write(Env["stock.location"].Browse({World.Left}), Env.Vals({{"storage_category_id", FValue::Ref(Everybodys.Id())}}));
				CHECK_ERROR("used outside that company", Env.Atomic([&]
				{ Base::Write(Everybodys, Env.Vals({{"company_id", FValue::Ref(World.South)}})); }));
				Base::Write(Everybodys, Env.Vals({{"company_id", FValue::Ref(World.Company)}}));
				Env.Commit();
			});
			const auto Read = [&](const Server::FHeaders& Who, const char* Model, st_id Id)
			{ return On(Who, Model, "read", FJsonDoc{{"ids", {Id}}, {"fields", {"company_id"}}}); };
			const auto Seen = [&](const Server::FHeaders& Who, const char* Model, st_id Id)
			{ const FRemote Got = Read(Who, Model, Id); return Got.Status == 200 && Got.Body["records"].size() == 1; };
			CHECK(Seen(World.AsClerk, "stock.putaway.rule", Rule));
			CHECK(!Seen(World.AsClerk, "stock.putaway.rule", SouthRule) && !Seen(World.AsClerk, "stock.storage.category", SouthCategory));
			CHECK(!Seen(World.AsNobody, "stock.putaway.rule", Rule));
			const auto Write = [&](const Server::FHeaders& Who, FJsonDoc Values)
			{ return On(Who, "stock.putaway.rule", "write", FJsonDoc{{"ids", {Rule}}, {"values", Values}}).Status; };
			CHECK_EQ(Write(World.AsClerk, {{"sequence", 2}}), 403);
			CHECK_EQ(Write(World.AsAdmin, {{"sequence", 2}}), 200);
			// What an administrator of one company names of another is answered as what is not there.
			const FRemote Hidden = On(World.AsAdmin, "stock.putaway.rule", "write", FJsonDoc{{"ids", {Rule}}, {"values", {{"location_out_id", SouthShelf}}}});
			const FRemote Missing = On(World.AsAdmin, "stock.putaway.rule", "write", FJsonDoc{{"ids", {Rule}}, {"values", {{"location_out_id", 99999999}}}});
			CHECK(Hidden.Status != 200);
			CHECK_EQ(Hidden.Status, Missing.Status);
			CHECK_EQ(RefusalWithoutId(Hidden, SouthShelf), RefusalWithoutId(Missing, 99999999)); // the id asked for aside
		});
	}

	void AppsStockPutawayTestsEach()
	{
		RuleTests();
		RoomTests();
		AccessTests();
	}
} // namespace

extern const FArea AppsStockPutawayTests;
constinit const FArea AppsStockPutawayTests("stock putaway", {}, AppsStockPutawayTestsEach);
