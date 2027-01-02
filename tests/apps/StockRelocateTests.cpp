// Moving stock to another place on the spot and saying how much there is (StockRelocate.h): who may, what becomes of
// what was held back and of packages, when an administrator is asked, and what the stock screens show beside it.
#include "StockCountWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"
#include "worlds/StockWorld.h"

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockCountWorld;

namespace
{
	struct FRelocateWorld : FCountWorld
	{
		st_id Bin = 0;

		FRelocateWorld() noexcept(false)
		{
			AsSystem([&](FEnv& Env)
			{
				Bin = MakePlace(Env, "Bin");
				Env.Commit();
			});
		}
		FRelocateWorld(const FRelocateWorld&) = delete;
		FRelocateWorld& operator=(const FRelocateWorld&) = delete;
		FRelocateWorld(FRelocateWorld&&) = delete;
		FRelocateWorld& operator=(FRelocateWorld&&) = delete;
		~FRelocateWorld() = default;

		// The stock of a product at a place, one quant for each lot, package and owner.
		static std::vector<st_id> Quants(st_id Item, st_id Place)
		{
			std::vector<st_id> Ids;
			AsSystem([&](FEnv& Env)
			{ Ids = Base::Search(Env["stock.quant"], FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Item)}, {.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Place)}, {.Field = "quantity", .OperatorCode = ST_NE, .Value = 0.0}}).Ids(); });
			return Ids;
		}
		// Presses the button that asks where these go: the question's id, or 0 with what was refused.
		static std::pair<st_id, std::string> Ask(const Server::FHeaders& Who, const std::vector<st_id>& Which)
		{
			const FRemote Answer = On(Who, "stock.quant", "call/action_stock_quant_relocate", FJsonDoc{{"ids", Which}});
			if (Answer.Status != 200)
			{
				return {0, Answer.Body.dump()};
			}
			const FJsonDoc& Window = Answer.Body["result"];
			CHECK_EQ(Window.value("res_model", std::string()), "stock.quant.relocate");
			CHECK_EQ(Window.value("target", std::string()), "new");
			return {Window.value("res_id", st_id{0}), ""};
		}
		// Asks, answers and moves, as the administrator; what was refused, or nothing.
		[[nodiscard]] std::string Relocate(const std::vector<st_id>& Which, const FJsonDoc& Where) const
		{
			const auto [Question, Refused] = Ask(AsAdmin, Which);
			if (Question == 0)
			{
				return Refused;
			}
			const std::string Written = Write(AsAdmin, "stock.quant.relocate", Question, Where);
			return Written.empty() ? Press(AsAdmin, "stock.quant.relocate", Question, "action_relocate_quants") : Written;
		}
		// Puts a value into what a form holds: a link by its id.
		static void Put(FJsonDoc& Values, const std::string& Field, const FJsonDoc& Value)
		{
			const FJsonDoc Given = Value.is_object() ? Value["id"] : Value;
			Values.erase(Field);
			Values.emplace(Field, Given);
		}
		// What a form holds once the model has answered to a change of `Changed`, or, with none, to its opening; what was
		// refused, in "refused".
		static FJsonDoc Answered(const Server::FHeaders& Who, FJsonDoc Values, std::string_view Changed = {})
		{
			FJsonDoc Asked{{"values", Values}};
			if (!Changed.empty())
			{
				Asked["field"] = Changed;
			}
			const FRemote Answer = On(Who, "stock.change.product.qty", "onchange", Asked);
			if (Answer.Status != 200)
			{
				return {{"refused", Answer.Body.dump()}};
			}
			const FJsonDoc Made = Answer.Body.value("value", FJsonDoc::object());
			for (const auto& [Key, Value] : Made.items())
			{
				if (Key == "quantity" || Key == "new_quantity" || Key == "quantity_typed") // the rest is worked out from what was sent, and not typed
				{
					Put(Values, Key, Value);
				}
			}
			return Values;
		}
		// Opens the window of a product's or a quant's button as the client does: what it holds, or what was refused, in "refused".
		static FJsonDoc OpenQuantity(const Server::FHeaders& Who, const char* Model, st_id Id, const FJsonDoc& More = FJsonDoc::object())
		{
			const bool bQuant = std::string_view(Model) == "stock.quant";
			const FRemote Window = On(Who, Model, bQuant ? "call/action_set_quantity" : "call/action_update_quantity_on_hand", FJsonDoc{{"ids", {Id}}});
			if (Window.Status != 200)
			{
				return {{"refused", Window.Body.dump()}};
			}
			FJsonDoc Values = FJsonDoc::object();
			const FJsonDoc Own = On(Who, "stock.change.product.qty", "default_get").Body.at("values");
			for (const auto& [Key, Value] : Own.items())
			{
				Put(Values, Key, Value);
			}
			for (const auto& [Key, Value] : Window.Body["result"]["defaults"].items())
			{
				if (Key.starts_with("default_") && !Value.is_null())
				{
					Put(Values, Key.substr(8), Value);
				}
			}
			Values.update(More);
			return Answered(Who, Values);
		}
		// Presses Apply in a window that holds this: what was said or refused.
		static std::string Apply(const Server::FHeaders& Who, const FJsonDoc& Values)
		{
			const FRemote Made = On(Who, "stock.change.product.qty", "create", FJsonDoc{{"values", Values}});
			return Made.Status != 200 ? Made.Body.dump() : On(Who, "stock.change.product.qty", "call/change_product_qty", FJsonDoc{{"ids", {Made.Body["id"]}}}).Body.dump();
		}
		// Opens the window, says how much there is, and applies it: what was said or refused.
		static std::string Set(const Server::FHeaders& Who, const char* Model, st_id Id, double Quantity, const FJsonDoc& More = FJsonDoc::object())
		{
			FJsonDoc Values = OpenQuantity(Who, Model, Id, More);
			if (Values.contains("refused"))
			{
				return Values["refused"].get<std::string>();
			}
			Values["new_quantity"] = Quantity;
			return Apply(Who, Values);
		}
		// What Set was refused with, or nothing when it was done.
		static std::string RefusedSet(const std::string& Said)
		{
			return Has(Said, "\"result\"") ? std::string() : Said;
		}
		// The company lets a counter post so much alone, of products worth this much.
		void LetPost(double Value) const
		{
			FCountWorld::Set("product.product", Product, {{"count_value", 1.0}});
			CHECK_EQ(On(AsAdmin, "res.config.settings", "call/set_values", FJsonDoc{{"args", {{{"count_approval_value", Value}}}}}).Status, 200);
		}
	};

	void RelocateTests()
	{
		Run("stock relocation: an administrator moves what is chosen at once, and what was held back looks for stock again", []
		{
			const FRelocateWorld World;
			World.Receive(5);
			World.Receive(2, World.Desk);
			st_id Transfer = 0;
			AsSystem([&](FEnv& Env)
			{
				Transfer = World.MakeTransfer(Env, {{World.Product, 3}});
				Env["stock.picking"].Browse({Transfer}).Related("move_ids").Call(Stock::ConfirmMoves);
				CHECK_EQ(World.OnShelf(Env).second, 3.0);
				Env.Commit();
			});
			const std::vector<st_id> Lamps = FRelocateWorld::Quants(World.Product, World.Shelf);
			std::vector<st_id> Both = Lamps;
			Both.push_back(FRelocateWorld::Quants(World.Desk, World.Shelf).at(0));
			CHECK_EQ(World.Relocate(Both, {{"dest_location_id", World.Bin}, {"message", "Shelf broke"}}), "");
			CHECK_EQ(World.Stock(), 0.0);
			CHECK_EQ(World.Stock(World.Product, World.Bin), 5.0);
			CHECK_EQ(World.Stock(World.Desk, World.Bin), 2.0);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(FRelocateWorld::OnShelf(Env, World.Shelf, World.Product).second, 0.0);
				const FRecordset Lines = Base::Search(Env["stock.move.line"], FDomain{{.Field = "reference", .OperatorCode = ST_EQ, .Value = "Shelf broke"}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}});
				CHECK_EQ(Lines.Num(), 2U);
				CHECK(Lines.Mapped("picking_id").IsEmpty());
			});
			FCountWorld::StockAddsUp();
			// Moved where it is already, nothing happens; without words the history says what was done.
			const std::vector<st_id> There = FRelocateWorld::Quants(World.Product, World.Bin);
			CHECK_EQ(World.Relocate(There, {{"dest_location_id", World.Bin}}), "");
			CHECK_EQ(FRelocateWorld::Quants(World.Product, World.Bin), There);
			CHECK_EQ(World.Relocate(There, {{"dest_location_id", World.Shelf}}), "");
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Base::Search(Env["stock.move"], FDomain{{.Field = "reference", .OperatorCode = ST_EQ, .Value = "Quantity Relocated"}}).Num(), 1U); });
		});

		Run("stock relocation: nobody but an administrator, only what is there, and only among one company's places", []
		{
			const FRelocateWorld World;
			World.Receive(5);
			const std::vector<st_id> Lamps = FRelocateWorld::Quants(World.Product, World.Shelf);
			CHECK(Has(FRelocateWorld::Ask(World.AsClerk, Lamps).second, "Only an Inventory administrator does this."));
			CHECK_EQ(FRelocateWorld::Ask(World.AsNobody, Lamps).first, st_id{0});
			CHECK(On(World.AsClerk, "stock.quant.relocate", "create", FJsonDoc{{"values", {{"quant_ids", Lamps}, {"dest_location_id", World.Bin}}}}).Status != 200);
			CHECK(Has(FRelocateWorld::Ask(World.AsAdmin, {}).second, "Only stock that is there"));

			// Another's question is nobody else's.
			const st_id Mine = FRelocateWorld::Ask(World.AsAdmin, Lamps).first;
			CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.quant.relocate", Mine, "chosen_ids"), FJsonDoc(Lamps));
			CHECK(!FCountWorld::Press(World.AsClerk, "stock.quant.relocate", Mine, "action_relocate_quants").empty());
			CHECK(Has(FCountWorld::Press(World.AsAdmin, "stock.quant.relocate", Mine, "action_relocate_quants"), "Say where it goes"));

			const st_id Away = FEngineWorld::MakeOtherWarehouse(World.South);
			World.ReceiveSouth(4, Away);
			std::vector<st_id> Mixed = Lamps;
			Mixed.push_back(FRelocateWorld::Quants(World.Product, Away).at(0));
			CHECK_EQ(FRelocateWorld::Ask(World.AsAdmin, Mixed).first, st_id{0});
			CHECK(!World.Relocate(Lamps, {{"dest_location_id", Away}}).empty());
			CHECK(Has(World.Relocate(Lamps, {{"dest_location_id", World.Customers}}), "its own company's places"));
			AsSystem([&](FEnv& Env)
			{
				World.SendBelowZero(Env, World.Output, 4, World.Desk);
				Env.Commit();
			});
			CHECK(Has(FRelocateWorld::Ask(World.AsAdmin, FRelocateWorld::Quants(World.Desk, World.Output)).second, "Only stock that is there")); // four fewer than none
			// Taken away between the question and the answer.
			World.Send(5);
			CHECK_EQ(FCountWorld::Write(World.AsAdmin, "stock.quant.relocate", Mine, {{"dest_location_id", World.Bin}}), "");
			CHECK(!FCountWorld::Press(World.AsAdmin, "stock.quant.relocate", Mine, "action_relocate_quants").empty());
			CHECK_EQ(World.Stock(World.Product, World.Bin), 0.0);
			CHECK_EQ(World.Stock(World.Product, Away), 4.0);
		});

		Run("stock relocation: a package goes along whole, is opened when a part of it goes, and takes in what is put there", []
		{
			const FRelocateWorld World;
			st_id Box = 0;
			st_id Empty = 0;
			AsSystem([&](FEnv& Env)
			{
				Box = Base::Create(Env["stock.package"], Env.Vals({{"name", "Box"}})).Id();
				Empty = Base::Create(Env["stock.package"], Env.Vals({{"name", "Empty"}})).Id();
				for (const st_id Item : {World.Product, World.Desk})
				{
					const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, 0, 2, 0, Item)});
					In.Call(Stock::ConfirmMoves);
					Base::Write(In.Related("move_line_ids"), Env.Vals({{"result_package_id", FValue::Ref(Box)}}));
					In.Call(Stock::FinishMoves, false);
				}
				Env.Commit();
			});
			const auto PlaceOf = [](st_id Package)
			{
				st_id Place = 0;
				AsSystem([&](FEnv& Env)
				{ Place = Env["stock.package"].Browse({Package}).Related("location_id").Id(); });
				return Place;
			};
			const auto PackageOf = [](st_id Item, st_id Place)
			{
				st_id Package = 0;
				AsSystem([&](FEnv& Env)
				{ Package = Env["stock.quant"].Browse(FRelocateWorld::Quants(Item, Place)).Related("package_id").Id(); });
				return Package;
			};
			std::vector<st_id> All = FRelocateWorld::Quants(World.Product, World.Shelf);
			All.push_back(FRelocateWorld::Quants(World.Desk, World.Shelf).at(0));
			CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.quant.relocate", FRelocateWorld::Ask(World.AsAdmin, All).first, "partial_package_names"), FJsonDoc(""));
			CHECK_EQ(World.Relocate(All, {{"dest_location_id", World.Bin}}), "");
			CHECK_EQ(PlaceOf(Box), World.Bin);
			CHECK_EQ(PackageOf(World.Desk, World.Bin), Box);

			const std::vector<st_id> Part = FRelocateWorld::Quants(World.Product, World.Bin);
			CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.quant.relocate", FRelocateWorld::Ask(World.AsAdmin, Part).first, "partial_package_names"), FJsonDoc("Box"));
			CHECK_EQ(World.Relocate(Part, {{"dest_location_id", World.Shelf}}), "");
			CHECK_EQ(PackageOf(World.Product, World.Shelf), st_id{0});
			CHECK_EQ(PackageOf(World.Desk, World.Bin), Box);
			CHECK_EQ(PlaceOf(Box), World.Bin);

			// Into a package: an empty one where the goods are, and one that is there; never one that is elsewhere.
			const std::vector<st_id> Unpacked = FRelocateWorld::Quants(World.Product, World.Shelf);
			CHECK(Has(World.Relocate(Unpacked, {{"dest_package_id", Box}}), "is not at that place"));
			CHECK_EQ(World.Relocate(Unpacked, {{"dest_package_id", Empty}}), "");
			CHECK_EQ(PackageOf(World.Product, World.Shelf), Empty);
			CHECK_EQ(World.Relocate(FRelocateWorld::Quants(World.Product, World.Shelf), {{"dest_package_id", Box}, {"dest_location_id", World.Bin}}), "");
			CHECK_EQ(PackageOf(World.Product, World.Bin), Box);
			FCountWorld::StockAddsUp();
		});
	}

	void OrderTests()
	{
		Run("stock relocation: the packages are kept before the quants in them, as everywhere", []
		{
			const FRelocateWorld World;
			st_id Box = 0;
			AsSystem([&](FEnv& Env)
			{
				Box = Base::Create(Env["stock.package"], Env.Vals({{"name", "Box"}})).Id();
				const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, 0, 2)});
				In.Call(Stock::ConfirmMoves);
				Base::Write(In.Related("move_line_ids"), Env.Vals({{"result_package_id", FValue::Ref(Box)}}));
				In.Call(Stock::FinishMoves, false);
				Env.Commit();
			});
			const st_id Quant = FRelocateWorld::Quants(World.Product, World.Shelf).at(0);
			const auto ToTheBin = [&World, Quant](FEnv& Env)
			{
				const FRecordset Question = Base::Create(Env["stock.quant.relocate"], Env.Vals({{"quant_ids", FValue::Ids({Quant})}, {"dest_location_id", FValue::Ref(World.Bin)}}));
				Question.Call(TMethod<void()>{"action_relocate_quants"});
			};
			const auto [Keeper, Mover] = StandBetween({"stock_package", Box}, ToTheBin, {"stock_quant", Quant});
			CHECK_EQ(Keeper, "");
			CHECK_EQ(Mover, "");
			CHECK_EQ(World.Stock(World.Product, World.Bin), 2.0);
			FCountWorld::StockAddsUp();
		});
	}

	void QuantityTests()
	{
		Run("update quantity: a clerk says how much there is, and it is posted alone or waits for an administrator as a count does", []
		{
			const FRelocateWorld World;
			World.Receive(10);
			World.LetPost(3);
			CHECK_EQ(FRelocateWorld::RefusedSet(FRelocateWorld::Set(World.AsClerk, "product.product", World.Product, 8)), "");
			CHECK_EQ(World.Stock(), 8.0);
			const st_id Quant = FRelocateWorld::Quants(World.Product, World.Shelf).at(0);
			CHECK(Has(FRelocateWorld::Set(World.AsClerk, "stock.quant", Quant, 1), "administrator"));
			CHECK_EQ(World.Stock(), 8.0);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Counts = Base::Search(Env["stock.count"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "spot"}});
				CHECK_EQ(Counts.Num(), 2U);
				CHECK_EQ(StateOf(Counts[0]), "to_approve"); // the newest first
				CHECK_EQ(StateOf(Counts[1]), "posted");
			});
			// While it waits, nobody says another number for the same goods.
			CHECK(Has(FRelocateWorld::Set(World.AsClerk, "stock.quant", Quant, 7), "still open"));
			FCountWorld::CancelCounts();
			CHECK_EQ(FRelocateWorld::RefusedSet(FRelocateWorld::Set(World.AsClerk, "stock.quant", Quant, 7.5)), "");
			CHECK_EQ(World.Stock(), 7.5);
			CHECK(!FRelocateWorld::RefusedSet(FRelocateWorld::Set(World.AsClerk, "stock.quant", Quant, -1)).empty());
			CHECK_EQ(World.Stock(), 7.5);
			// An administrator approves such a count, so theirs waits for nobody.
			CHECK_EQ(FRelocateWorld::RefusedSet(FRelocateWorld::Set(World.AsAdmin, "stock.quant", Quant, 1)), "");
			CHECK_EQ(World.Stock(), 1.0);
			FCountWorld::StockAddsUp();
		});

		Run("update quantity: the window begins with what is on hand, so that applying it at once changes nothing", []
		{
			const FRelocateWorld World;
			World.Receive(10);
			World.Receive(3, 0, World.Bin);
			World.LetPost(100);
			const FJsonDoc Opened = FRelocateWorld::OpenQuantity(World.AsClerk, "product.product", World.Product);
			CHECK_EQ(Opened.value("quantity", 0.0), 10.0);
			CHECK_EQ(Opened.value("new_quantity", 0.0), 10.0);
			CHECK_EQ(FRelocateWorld::RefusedSet(FRelocateWorld::Apply(World.AsClerk, Opened)), "");
			CHECK_EQ(World.Stock(), 10.0);
			const FJsonDoc OfQuant = FRelocateWorld::OpenQuantity(World.AsClerk, "stock.quant", FRelocateWorld::Quants(World.Product, World.Bin).at(0));
			CHECK_EQ(OfQuant.value("new_quantity", 0.0), 3.0);

			// Another place named in it is another stock.
			FJsonDoc Elsewhere = Opened;
			Elsewhere["location_id"] = World.Bin;
			Elsewhere = FRelocateWorld::Answered(World.AsClerk, Elsewhere, "location_id");
			CHECK_EQ(Elsewhere.value("quantity", 0.0), 3.0);
			CHECK_EQ(Elsewhere.value("new_quantity", 0.0), 3.0);

			// A number typed is that of a lot known already, or of none yet.
			const st_id Drill = FLocationWorld::Make("product.product", {{"name", "Drill"}, {"store_by", "lot"}, {"count_value", 1.0}});
			CHECK_EQ(FRelocateWorld::RefusedSet(FRelocateWorld::Set(World.AsClerk, "product.product", Drill, 2, {{"lot_name", "LOT-7"}})), "");
			FJsonDoc Typed = FRelocateWorld::OpenQuantity(World.AsClerk, "product.product", Drill);
			CHECK_EQ(Typed.value("new_quantity", 9.0), 0.0);
			Typed["lot_name"] = "LOT-7";
			CHECK_EQ(FRelocateWorld::Answered(World.AsClerk, Typed, "lot_name").value("quantity", 0.0), 2.0);
			CHECK_EQ(FRelocateWorld::RefusedSet(FRelocateWorld::Set(World.AsClerk, "product.product", Drill, 5, {{"lot_name", "LOT-7"}})), "");
			CHECK_EQ(World.Stock(Drill), 5.0);
		});

		Run("update quantity: a number the person typed stays theirs, whatever they name after it", []
		{
			const FRelocateWorld World;
			World.Receive(10);
			World.Receive(3, 0, World.Bin);
			World.LetPost(1000);
			const auto Types = [&World](FJsonDoc Values, const char* Field, const FJsonDoc& Value)
			{
				FRelocateWorld::Put(Values, Field, Value);
				return FRelocateWorld::Answered(World.AsClerk, Values, Field);
			};
			const FJsonDoc Opened = FRelocateWorld::OpenQuantity(World.AsClerk, "product.product", World.Product);
			CHECK_EQ(Opened.value("quantity_typed", true), false);

			// The place is chosen before the form was told that a number was typed: 18 is what is posted, at the place chosen.
			FJsonDoc AtOnce = Opened;
			FRelocateWorld::Put(AtOnce, "new_quantity", 18);
			AtOnce = Types(AtOnce, "location_id", World.Bin);
			CHECK_EQ(AtOnce.value("quantity", 0.0), 3.0);
			CHECK_EQ(AtOnce.value("new_quantity", 0.0), 18.0);
			CHECK_EQ(FRelocateWorld::RefusedSet(FRelocateWorld::Apply(World.AsClerk, AtOnce)), "");
			CHECK_EQ(World.Stock(World.Product, World.Bin), 18.0);
			CHECK_EQ(World.Stock(), 10.0);

			// Typed 18, the bin has 18, and the shelf 10 again: still 18. Typed back to the 10 that was shown: still 10 at the bin.
			const FJsonDoc Same = Types(Types(Types(Opened, "new_quantity", 18), "location_id", World.Bin), "location_id", World.Shelf);
			CHECK_EQ(Same.value("quantity", 0.0), 10.0);
			CHECK_EQ(Same.value("new_quantity", 0.0), 18.0);
			CHECK_EQ(Types(Types(Types(Opened, "new_quantity", 12), "new_quantity", 10), "location_id", World.Bin).value("new_quantity", 0.0), 10.0);
			CHECK_EQ(Types(Types(Opened, "location_id", World.Bin), "location_id", World.Shelf).value("new_quantity", 0.0), 10.0); // nobody typed: it follows

			// The number first and the lot after it: a new lot, and one there is something of already.
			const st_id Drill = FLocationWorld::Make("product.product", {{"name", "Drill"}, {"store_by", "lot"}, {"count_value", 1.0}});
			FJsonDoc Drills = FRelocateWorld::OpenQuantity(World.AsClerk, "product.product", Drill);
			FRelocateWorld::Put(Drills, "new_quantity", 12);
			CHECK_EQ(FRelocateWorld::RefusedSet(FRelocateWorld::Apply(World.AsClerk, Types(Drills, "lot_name", "LOT-9"))), "");
			CHECK_EQ(World.Stock(Drill), 12.0);
			FRelocateWorld::Put(Drills, "new_quantity", 7);
			const FJsonDoc Known = Types(Drills, "lot_name", "LOT-9");
			CHECK_EQ(Known.value("quantity", 0.0), 12.0);
			CHECK_EQ(FRelocateWorld::RefusedSet(FRelocateWorld::Apply(World.AsClerk, Known)), "");
			CHECK_EQ(World.Stock(Drill), 7.0);
			FCountWorld::StockAddsUp();
		});

		Run("update quantity: stock that moved since the window showed it is not undone, and the person is told both numbers", []
		{
			const FRelocateWorld World;
			World.Receive(10);
			World.LetPost(100);
			FJsonDoc Values = FRelocateWorld::OpenQuantity(World.AsClerk, "product.product", World.Product);
			Values["new_quantity"] = 12;
			World.Send(5);
			CHECK(Has(FRelocateWorld::Apply(World.AsClerk, Values), "10 were on hand when you gave your number, and 5 are now"));
			CHECK_EQ(World.Stock(), 5.0);
			AsSystem([&](FEnv& Env)
			{ CHECK(Base::Search(Env["stock.count"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "spot"}}).IsEmpty()); }); // nothing is left open
			CHECK_EQ(FRelocateWorld::RefusedSet(FRelocateWorld::Set(World.AsClerk, "product.product", World.Product, 7)), "");
			CHECK_EQ(World.Stock(), 7.0);
			// Who says nothing of what they were shown was shown nothing.
			CHECK(Has(FRelocateWorld::Apply(World.AsClerk, {{"product_id", World.Product}, {"location_id", World.Shelf}, {"new_quantity", 1}}), "0 were on hand"));
			CHECK_EQ(World.Stock(), 7.0);
		});

		Run("update quantity: a lot number is that of the place's company, though another company has the same one", []
		{
			const FRelocateWorld World;
			const st_id Away = FEngineWorld::MakeOtherWarehouse(World.South);
			const st_id Drill = FLocationWorld::Make("product.product", {{"name", "Drill"}, {"store_by", "lot"}, {"count_value", 1.0}});
			const st_id Saw = FLocationWorld::Make("product.product", {{"name", "Saw"}, {"store_by", "lot"}, {"count_value", 1.0}});
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["stock.lot"], Env.Vals({{"name", "LOT-8"}, {"product_id", FValue::Ref(Saw)}, {"company_id", FValue()}}));
				Env.Commit();
			});
			// An administrator who works in both companies, in this one first.
			MultiCompany(true);
			const auto In = [&World](const char* Model, const char* What, FJsonDoc Body)
			{
				Body["context"] = {{"allowed_company_ids", {World.Company, World.South}}};
				return On(World.AsAdmin, Model, What, Body);
			};
			for (const std::vector<st_id>& Companies : {std::vector<st_id>{World.Company, World.South}, std::vector<st_id>{World.South, World.Company}})
			{
				CHECK_EQ(On(World.AsAdmin, "res.config.settings", "call/set_values", FJsonDoc{{"args", {{{"stock_approvals", false}}}}, {"context", {{"allowed_company_ids", Companies}}}}).Status, 200);
			}
			// Opens the window at a place for goods of a typed lot number, says how much there is and applies it: what was shown, and what was refused.
			const auto Says = [&](st_id Item, const char* Number, st_id Place, double Quantity)
			{
				FJsonDoc Values{{"product_id", Item}, {"location_id", Place}, {"lot_name", Number}, {"quantity", 0.0}, {"new_quantity", 0.0}};
				const FRemote Answer = In("stock.change.product.qty", "onchange", FJsonDoc{{"values", Values}, {"field", "lot_name"}});
				const double Shown = Answer.Body.value("value", FJsonDoc::object()).value("quantity", 0.0);
				Values["quantity"] = Shown;
				Values["new_quantity"] = Quantity;
				const FRemote Made = In("stock.change.product.qty", "create", FJsonDoc{{"values", Values}});
				const FRemote Said = Made.Status == 200 ? In("stock.change.product.qty", "call/change_product_qty", FJsonDoc{{"ids", {Made.Body["id"]}}}) : Made;
				return std::pair<double, std::string>{Shown, Said.Status == 200 ? "" : Said.Body.dump()};
			};
			using FSaid = std::pair<double, std::string>;
			CHECK(Says(Drill, "LOT-7", World.Shelf, 2) == (FSaid{0.0, ""})); // the older of the two, which a search without the company finds first
			CHECK(Says(Drill, "LOT-7", Away, 5) == (FSaid{0.0, ""}));
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Base::Search(Env["stock.lot"], FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Drill)}}).Num(), 2U); });
			const FSaid Again = Says(Drill, "LOT-7", Away, 6);
			CHECK_EQ(Again.first, 5.0);
			CHECK_EQ(Again.second, "");
			CHECK_EQ(World.Stock(Drill, Away), 6.0);
			CHECK_EQ(World.Stock(Drill), 2.0);

			// One of no company is everybody's.
			CHECK(Says(Saw, "LOT-8", Away, 3) == (FSaid{0.0, ""}));
			CHECK(Says(Saw, "LOT-8", Away, 4) == (FSaid{3.0, ""}));
			CHECK_EQ(World.Stock(Saw, Away), 4.0);
		});

		Run("update quantity: at another place, of a lot that is new, and never what one may not see", []
		{
			const FRelocateWorld World;
			World.LetPost(100);
			CHECK_EQ(FRelocateWorld::RefusedSet(FRelocateWorld::Set(World.AsClerk, "product.product", World.Product, 4, {{"location_id", World.Bin}})), "");
			CHECK_EQ(World.Stock(World.Product, World.Bin), 4.0);
			CHECK_EQ(World.Stock(), 0.0);
			const st_id Numbered = FLocationWorld::Make("product.product", {{"name", "Drill"}, {"store_by", "lot"}, {"count_value", 1.0}});
			CHECK(!FRelocateWorld::RefusedSet(FRelocateWorld::Set(World.AsClerk, "product.product", Numbered, 2)).empty()); // of which lot?
			CHECK_EQ(FRelocateWorld::RefusedSet(FRelocateWorld::Set(World.AsClerk, "product.product", Numbered, 2, {{"lot_name", "LOT-7"}})), "");
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env["stock.quant"].Browse(FRelocateWorld::Quants(Numbered, World.Shelf)).Related("lot_id").Get("name").AsStr(), "LOT-7"); });

			const st_id Away = FEngineWorld::MakeOtherWarehouse(World.South);
			World.ReceiveSouth(4, Away);
			CHECK(!FRelocateWorld::RefusedSet(FRelocateWorld::Set(World.AsClerk, "product.product", World.Product, 1, {{"location_id", Away}})).empty());
			CHECK(!FRelocateWorld::RefusedSet(FRelocateWorld::Set(World.AsClerk, "stock.quant", FRelocateWorld::Quants(World.Product, Away).at(0), 1)).empty());
			CHECK(!FRelocateWorld::RefusedSet(FRelocateWorld::Set(World.AsNobody, "product.product", World.Product, 1)).empty());
			CHECK(On(World.AsNobody, "stock.change.product.qty", "create", FJsonDoc{{"values", {{"product_id", World.Product}, {"location_id", World.Bin}, {"new_quantity", 1}}}}).Status != 200);
			CHECK_EQ(World.Stock(World.Product, Away), 4.0);
			CHECK_EQ(World.Stock(World.Product, World.Bin), 4.0);
		});
	}

	void ScreenTests()
	{
		Run("stock screens: what lies in Quarantine is on hand, stock is listed by product, and an owner's goods are told apart", []
		{
			const FRelocateWorld World;
			World.Receive(5);
			st_id Quarantine = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Hub = Env["stock.warehouse"].Browse({World.Warehouse});
				Base::Write(Hub, Env.Vals({{"reception_steps", "three_steps"}}));
				Quarantine = Hub.Related("wh_reject_stock_loc_id").Id();
				Env.Commit();
			});
			World.Receive(2, 0, Quarantine);
			// As in Odoo: every place of the warehouse counts, the one for rejected goods as well.
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "product.product", World.Product, "qty_available"), FJsonDoc(7.0));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "product.product", World.Product, "virtual_available"), FJsonDoc(7.0));
			// But nothing takes from there, so nobody is told that it could be sent (975).
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "product.product", World.Product, "free_qty"), FJsonDoc(5.0));

			// An administrator who finds them sound puts them on the shelf.
			CHECK_EQ(World.Relocate(FRelocateWorld::Quants(World.Product, Quarantine), {{"dest_location_id", World.Shelf}}), "");
			CHECK_EQ(World.Stock(World.Product, Quarantine), 0.0);
			CHECK_EQ(World.Stock(), 7.0);
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "product.product", World.Product, "free_qty"), FJsonDoc(7.0));

			CHECK(!Has(FLocationWorld::Screen(World.AsClerk, "stock.quant", "list"), "name=\"owner_id\"")); // until goods of others are looked after
			CHECK_EQ(On(World.AsAdmin, "res.config.settings", "call/set_values", FJsonDoc{{"args", FJsonDoc::array({FJsonDoc{{"group_stock_tracking_owner", true}}})}}).Status, 200);
			const std::string List = FLocationWorld::Screen(World.AsClerk, "stock.quant", "list");
			CHECK(Has(List, "name=\"owner_id\""));
			const size_t Package = List.find("name=\"package_id\"");
			CHECK(Package != std::string::npos && List.find("name=\"package_id\"", Package + 1) == std::string::npos); // one column of it, not two
			const std::string Search = FLocationWorld::Screen(World.AsClerk, "stock.quant", "search");
			CHECK(Has(Search, "name=\"of_others\"") && Has(Search, "name=\"by_owner\""));
			const std::string Clerk = FLocationWorld::Screen(World.AsClerk, "stock.quant", "form");
			CHECK(Has(Clerk, "action_set_quantity") && !Has(Clerk, "action_stock_quant_relocate"));
			CHECK(Has(FLocationWorld::Screen(World.AsAdmin, "stock.quant", "form"), "action_stock_quant_relocate"));
			CHECK(Has(FLocationWorld::Screen(World.AsClerk, "product.product", "form"), "action_update_quantity_on_hand"));
		});
	}

	void AppsStockRelocateTestsEach()
	{
		RelocateTests();
		OrderTests();
		QuantityTests();
		ScreenTests();
	}
} // namespace

extern const FArea AppsStockRelocateTests;
constinit const FArea AppsStockRelocateTests("stock relocation", {}, AppsStockRelocateTestsEach);
