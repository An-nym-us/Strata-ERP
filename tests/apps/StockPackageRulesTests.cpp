// What packages keep to: weights, package types, the company wall, two who move the same box at once, the order of locks,
// and a transfer of several hundred packages.
#include "StockPackageWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "stock/StockPackages.h"
#include "worlds/LoginWorld.h"
#include "worlds/StockWorld.h"

#include <cstddef>
#include <functional>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockPackageWorld;

namespace
{
	void WeightTests()
	{
		Run("packages: one weighs itself, its goods and those inside it; more than its type may carry is refused", []
		{
			const FPackageWorld World;
			st_id Light = 0;
			st_id Strong = 0;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"weight", FValue(2.0)}}));
				Light = FPackageWorld::MakeType(Env, "disposable", 0.5, 6.5);
				Strong = FPackageWorld::MakeType(Env, "reusable", 10, 18);
				Env.Commit();
			});
			World.AsSal([&](FEnv& Env)
			{
				const auto WeightOf = [&](st_id Package)
				{ return FPackageWorld::One(Env, Package).Get("weight").AsFloat(); };
				const st_id Pallet = FPackageWorld::MakePackage(Env, 0, Strong);
				const st_id Box = World.MakeFull(Env, 3, 0, Pallet, Light); // just what it may
				CHECK_EQ(WeightOf(Box), 6.5);
				CHECK_EQ(WeightOf(Pallet), 16.5);
				CHECK_ERROR("would weigh 8.5, and a package of type disposable may weigh 6.5", Env.Atomic([&]
				{ World.Fill(Env, Box, 1); }));
				CHECK_EQ(WeightOf(Box), 6.5);
				CHECK_ERROR("would weigh 18.5", Env.Atomic([&]
				{ World.MakeFull(Env, 1, 0, Pallet); })); // the pallet, by what is put inside it
				const st_id Plain = World.MakeFull(Env, 1);
				CHECK_ERROR("would weigh 18.5", Base::Write(FPackageWorld::One(Env, Plain), Env.Vals({{"parent_package_id", FValue::Ref(Pallet)}})));
				const st_id Heavy = World.MakeFull(Env, 4);
				CHECK_ERROR("would weigh 8.5", Base::Write(FPackageWorld::One(Env, Heavy), Env.Vals({{"package_type_id", FValue::Ref(Light)}})));
				// A package too heavy already is still moved: nothing is put into it.
				AsSystem([&](FEnv& System)
				{
					Base::Write(System["stock.package.type"].Browse({Light}), System.Vals({{"max_weight", FValue(1.0)}}));
					System.Commit();
				});
			});
			World.AsSal([&](FEnv& Env)
			{
				const st_id Box = Base::Search(Env["stock.package"], FDomain{{.Field = "package_type_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Light)}}).Id();
				World.MoveWhole(Env, {Box}).Call(Stock::ValidateTransfer);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Box), World.Bin);
			});
		});

		Run("packages: a type has a barcode of its own and nothing below zero, and keeps its company once packages are of it", []
		{
			const FPackageWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto Make = [&](FStockValues Values)
				{ return Base::Create(Env["stock.package.type"], Env.Vals(Values)); };
				const FRecordset Type = Make({{"name", "Box"}, {"barcode", "BOX-1"}});
				CHECK_EQ(std::string(Type.Get("package_use").AsStr()), "disposable");
				Env.Commit();
				CHECK_ERROR("A barcode can only be given to one package type", Make({{"name", "Other"}, {"barcode", "BOX-1"}}));
				Env.Rollback();
				for (const char* Field : {"height", "width", "packaging_length", "base_weight", "max_weight"})
				{
					CHECK_ERROR("cannot be negative", Make({{"name", "Below"}, {Field, FValue(-1.0)}}));
					Env.Rollback();
				}
				const auto OfCompany = [&](st_id Company)
				{ Base::Write(Type, Env.Vals({{"company_id", Company ? FValue::Ref(Company) : FValue()}})); };
				OfCompany(World.South); // no package is of it yet
				OfCompany(World.Company);
				FPackageWorld::MakePackage(Env, 0, Type.Id());
				OfCompany(World.Company); // as it is
				CHECK_ERROR("stays once packages are of it", OfCompany(World.South));
				OfCompany(0);
				CHECK_ERROR("stays once packages are of it", OfCompany(World.South));
			});
		});
	}

	// ---- the company wall ----

	void CompanyTests()
	{
		Run("packages: another company's package is not read, counted, named, moved, filled, nested, unpacked or deleted", []
		{
			const FPackageWorld World;
			st_id Theirs = 0;
			st_id TheirType = 0;
			st_id TheirStock = 0;
			st_id Ours = 0;
			AsSystem([&](FEnv& Env)
			{
				TheirStock = Base::Create(Env["stock.location"], Env.Vals({{"name", "South Stock"}, {"usage", "internal"}, {"company_id", FValue::Ref(World.South)}})).Id();
				TheirType = Base::Create(Env["stock.package.type"], Env.Vals({{"name", "South Box"}, {"company_id", FValue::Ref(World.South)}})).Id();
				Theirs = Base::Create(Env["stock.package"], Env.Vals({{"name", "SOUTH-1"}, {"company_id", FValue::Ref(World.South)}, {"package_type_id", FValue::Ref(TheirType)}})).Id();
				const FRecordset In = Env["stock.move"].Browse({World.MakeSouthMove(Env, World.Vendors, TheirStock, 5)});
				In.Call(Stock::ConfirmMoves);
				Base::Write(In.Related("move_line_ids"), Env.Vals({{"result_package_id", FValue::Ref(Theirs)}}));
				In.Call(Stock::FinishMoves, false);
				CHECK_EQ(FPackageWorld::One(Env, Theirs).Related("company_id").Id(), World.South);
				Env.Commit();
			});
			World.AsSal([&](FEnv& Env)
			{
				Ours = World.MakeFull(Env, 2);
			});
			World.AsSal([&](FEnv& Env)
			{
				CHECK_EQ(Base::Search(Env["stock.package"], FDomain()).Ids(), std::vector<st_id>{Ours});
				CHECK(Base::Search(Env["stock.package"], FDomain{{"name", ST_EQ, "SOUTH-1"}}).IsEmpty());
				CHECK(Base::Search(Env["stock.package.type"], FDomain{{"name", ST_EQ, "South Box"}}).IsEmpty());
				const FRecordset Hidden = FPackageWorld::One(Env, Theirs);
				const FRecordset Mine = FPackageWorld::One(Env, Ours);
				const FRecordset Transfer = World.MoveWhole(Env, {Ours});
				const FRecordset Line = Transfer.Related("move_line_ids");
				const FValue ToTheirs = FValue::Ref(Theirs);
				const auto Refused = [&](const std::function<void()>& Step)
				{
					const std::string Words = RefusalOf([&]
					{ Env.Atomic(Step); });
					CHECK(!Words.empty());
					CHECK(!Has(Words, "SOUTH-1") && !Has(Words, "South"));
				};
				Refused([&]
				{ std::ignore = Hidden.Get("name"); });
				Refused([&]
				{ Base::Write(Hidden, Env.Vals({{"name", "Mine"}})); });
				Refused([&]
				{ Base::Write(Hidden, Env.Vals({{"parent_package_id", FValue::Ref(Ours)}})); });
				Refused([&]
				{ Base::Write(Mine, Env.Vals({{"parent_package_id", ToTheirs}})); });
				Refused([&]
				{ Base::Write(Mine, Env.Vals({{"package_type_id", FValue::Ref(TheirType)}})); });
				Refused([&]
				{ Base::Create(Env["stock.package"], Env.Vals({{"parent_package_id", ToTheirs}})); });
				Refused([&]
				{ Base::Create(Env["stock.package"], Env.Vals({{"company_id", FValue::Ref(World.South)}})); });
				Refused([&]
				{ Base::Create(Env["stock.package.type"], Env.Vals({{"name", "New"}, {"company_id", FValue::Ref(World.South)}})); });
				Refused([&]
				{ Hidden.Call(Stock::Unpack); });
				Refused([&]
				{ Hidden.Call(Stock::PutInPack); });
				Refused([&]
				{ Base::Unlink(Hidden); });
				Refused([&]
				{ Base::Write(Transfer, Env.Vals({{"package_ids", FValue::Ids(&Theirs, 1, ST_IDS_ADD)}})); });
				Refused([&]
				{ World.MoveWhole(Env, {Theirs}); });
				Refused([&]
				{ Base::Write(Line, Env.Vals({{"result_package_id", ToTheirs}})); });
				Refused([&]
				{ Base::Write(Line, Env.Vals({{"package_id", ToTheirs}})); });
				// A package that does not exist is refused in the same words.
				CHECK_EQ(RefusalOf([&]
				{ Env.Atomic([&]
				  { Base::Write(Mine, Env.Vals({{"parent_package_id", ToTheirs}})); }); }),
				         RefusalOf([&]
				{ Env.Atomic([&]
				  { Base::Write(Mine, Env.Vals({{"parent_package_id", FValue::Ref(Theirs + 1000)}})); }); }));
				Transfer.Call(Stock::ValidateTransfer);
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Theirs), TheirStock);
				CHECK_EQ(FPackageWorld::Held(Env, Theirs, TheirStock, World.Product), 5.0);
				FPackageWorld::CheckPlaces(Env);
			});
		});

		Run("packages: at a place all companies share one is of none, and of the company that receives it then", []
		{
			const FPackageWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Transit = Base::Create(Env["stock.location"], Env.Vals({{"name", "Transit"}, {"usage", "transit"}})).Id();
				const st_id TheirStock = Base::Create(Env["stock.location"], Env.Vals({{"name", "South Stock"}, {"usage", "internal"}, {"company_id", FValue::Ref(World.South)}})).Id();
				const st_id Pallet = FPackageWorld::MakePackage(Env);
				const st_id Box = World.MakeFull(Env, 2, 0, Pallet);
				World.MoveWhole(Env, {Pallet}, Transit).Call(Stock::ValidateTransfer);
				CHECK(FPackageWorld::One(Env, Pallet).Related("company_id").IsEmpty());
				CHECK(FPackageWorld::One(Env, Box).Related("company_id").IsEmpty());
				const FRecordset In = Env["stock.move"].Browse({World.MakeSouthMove(Env, Transit, TheirStock, 2)});
				In.Call(Stock::ConfirmMoves);
				In.Call(Stock::ReserveMoves);
				Base::Write(In.Related("move_line_ids"), Env.Vals({{"result_package_id", FValue::Ref(Box)}}));
				In.Call(Stock::FinishMoves, false);
				CHECK_EQ(FPackageWorld::One(Env, Pallet).Related("company_id").Id(), World.South);
				CHECK_EQ(FPackageWorld::One(Env, Box).Related("company_id").Id(), World.South);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Pallet), TheirStock);
				CHECK_ERROR("belongs to another company", World.Fill(Env, Box, 1)); // ours no more
			});
		});

		Run("packages: a clerk reads package types and an administrator alone changes them; who is not of Inventory sees neither", []
		{
			const FPackageWorld World;
			const auto Status = [](const Server::FHeaders& Who, const char* Model, const char* Call, const FJsonDoc& Body)
			{ return On(Who, Model, Call, Body).Status; };
			const FJsonDoc Pallet{{"values", {{"name", "Pallet"}}}};
			const FJsonDoc All{{"domain", FJsonDoc::array()}, {"fields", {"name"}}};
			CHECK_EQ(Status(World.AsAdmin, "stock.package.type", "create", Pallet), 200);
			CHECK_EQ(Status(World.AsClerk, "stock.package.type", "create", Pallet), 403);
			CHECK_EQ(Status(World.AsClerk, "stock.package.type", "search_read", All), 200);
			CHECK_EQ(Status(World.AsClerk, "stock.package", "create", FJsonDoc{{"values", FJsonDoc::object()}}), 200);
			for (const char* Model : {"stock.package", "stock.package.type"})
			{
				CHECK_EQ(Status(World.AsNobody, Model, "search_read", All), 404); // as a model there is not
			}
			CHECK_EQ(Status(World.AsNobody, "stock.package", "call/unpack", FJsonDoc{{"ids", {1}}}), 404);
		});
	}

	// ---- many, and at once ----

	void AtOnceTests()
	{
		Run("packages: of two who move the same box at once, one moves it and the other is refused or finds it gone", []
		{
			const FPackageWorld World;
			st_id Pallet = 0;
			st_id Box = 0;
			st_id First = 0;
			st_id Second = 0;
			AsSystem([&](FEnv& Env)
			{
				Pallet = FPackageWorld::MakePackage(Env);
				Box = World.MakeFull(Env, 4, 0, Pallet);
				World.MakeFull(Env, 1, 0, Pallet);
				First = World.MoveWhole(Env, {Box}).Id();
				// The second has only one of the four, by a line typed by hand that holds nothing back, and would take the box along.
				const FRecordset Late = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Output, World.Internal, 1)});
				Late.Call(Stock::ConfirmMoves);
				Second = Late.Related("picking_id").Id();
				Base::Unlink(Late.Related("move_line_ids"));
				const FRecordset Line = FEngineWorld::MakeLine(Env, Late, World.Shelf, 1);
				Base::Write(Line, Env.Vals({{"package_id", FValue::Ref(Box)}, {"result_package_id", FValue::Ref(Box)}}));
				Env.Commit();
			});
			const std::string Refused = AtOnce(ValidateThem({First}), ValidateThem({Second}));
			CHECK(Has(Refused, "There is not enough stock"));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Box), World.Bin);
				CHECK_EQ(FPackageWorld::Held(Env, Box, World.Bin, World.Product), 4.0);
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({First})), "done");
				CHECK(StateOf(Env["stock.picking"].Browse({Second})) != "done");
				FPackageWorld::CheckPlaces(Env);
			});
		});

		Run("packages: a box put on a pallet while the pallet is moved waits, and is refused as they are apart then", []
		{
			const FPackageWorld World;
			st_id Pallet = 0;
			st_id Box = 0;
			st_id Transfer = 0;
			AsSystem([&](FEnv& Env)
			{
				Pallet = World.MakeFull(Env, 1);
				Box = World.MakeFull(Env, 2);
				Transfer = World.MoveWhole(Env, {Pallet}).Id();
				Env.Commit();
			});
			const auto OnThePallet = [&](FEnv& Env)
			{ Base::Write(FPackageWorld::One(Env, Box), Env.Vals({{"parent_package_id", FValue::Ref(Pallet)}})); };
			CHECK(Has(AtOnce(ValidateThem({Transfer}), OnThePallet, true, World.Sal), TwoPlaces));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(FPackageWorld::ContainerOf(Env, Box), 0);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Pallet), World.Bin);
				FPackageWorld::CheckPlaces(Env);
			});
		});

		Run("packages: a validation keeps its moves, then the packages by id, then the quants", []
		{
			const FPackageWorld World;
			st_id Pallet = 0;
			st_id Box = 0;
			st_id Move = 0;
			st_id Quant = 0;
			AsSystem([&](FEnv& Env)
			{
				Pallet = FPackageWorld::MakePackage(Env);
				Box = World.MakeFull(Env, 4, 0, Pallet);
				Move = World.MoveWhole(Env, {Pallet}).Related("move_ids").Id();
				Quant = Base::Search(Env["stock.quant"], FDomain{{.Field = "package_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Box)}}).Id();
				Env.Commit();
			});
			const auto CheckNoCircle = [](const std::pair<std::string, std::string>& Refused)
			{
				CHECK_EQ(Refused.first, "");
				CHECK_EQ(Refused.second, "");
			};
			const auto Try = [&](FEnv& Env)
			{
				Env["stock.move"].Browse({Move}).Call(Stock::FinishMoves, false);
				Env.Rollback();
			};
			CheckNoCircle(StandBetween({"stock_move", Move}, Try, {"stock_package", Pallet}));
			CheckNoCircle(StandBetween({"stock_package", Pallet}, Try, {"stock_package", Box}));
			CheckNoCircle(StandBetween({"stock_package", Box}, FinishOne(Move), {"stock_quant", Quant}));
		});

		Run("packages: a transfer of several hundred packages moves them all, with the packages they stand in", []
		{
			const FPackageWorld World;
			static constexpr int Pallets = 20;
			static constexpr int BoxesOnEach = 15;
			std::vector<st_id> Tops;
			AsSystem([&](FEnv& Env)
			{
				std::vector<FVals> Rows;
				std::vector<FVals> Lines;
				for (int Index = 0; Index < Pallets; ++Index)
				{
					Tops.push_back(FPackageWorld::MakePackage(Env));
				}
				Rows.reserve(size_t{Pallets} * BoxesOnEach);
				for (int Index = 0; Index < Pallets * BoxesOnEach; ++Index)
				{
					Rows.push_back(Env.Vals({{"parent_package_id", FValue::Ref(Tops.at(static_cast<size_t>(Index / BoxesOnEach)))}}));
				}
				const std::vector<st_id> Boxes = Env["stock.package"].CreateMany(Rows).Ids();
				const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, 0, double{Pallets} * BoxesOnEach)});
				Lines.reserve(Boxes.size());
				for (const st_id Box : Boxes)
				{
					Lines.push_back(Env.Vals({{"move_id", FValue::Ref(In.Id())}, {"company_id", FValue::Ref(World.Company)}, {"product_id", FValue::Ref(World.Product)}, {"uom_id", FValue::Ref(World.Units)}, {"quantity", 1.0}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(World.Shelf)}, {"result_package_id", FValue::Ref(Box)}}));
				}
				In.Call(Stock::ConfirmMoves);
				Base::Unlink(In.Related("move_line_ids"));
				Env["stock.move.line"].CreateMany(Lines);
				In.Call(Stock::FinishMoves, false);
				Env.Commit();
			});
			World.AsSal([&](FEnv& Env)
			{
				const FRecordset Transfer = World.MoveWhole(Env, Tops);
				CHECK_EQ(Transfer.Related("move_line_ids").Ids().size(), static_cast<size_t>(Pallets * BoxesOnEach));
				Transfer.Call(Stock::ValidateTransfer);
				const FRecordset All = Base::Search(Env["stock.package"], FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Bin)}});
				CHECK_EQ(All.Ids().size(), static_cast<size_t>((Pallets * BoxesOnEach) + Pallets));
				CHECK_EQ(All.Mapped("parent_package_id").Ids().size(), Tops.size()); // none left its pallet
				FPackageWorld::CheckPlaces(Env);
			});
		});
	}

	// ---- what is shown ----

	// With the switch off nobody sees a package, so none keeps a person from what they do.
	void SwitchedOffTests()
	{
		Run("packages: switched off, a part of what lies in a box is delivered and the box stays; all of it takes the box along", []
		{
			const FPackageWorld World;
			st_id Box = 0;
			World.AsSal([&](FEnv& Env)
			{ Box = World.MakeFull(Env, 5); });
			World.SwitchParts({{"group_tracking_lot", false}});
			World.AsSal([&](FEnv& Env)
			{
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 5)});
				Out.Call(Stock::ConfirmMoves);
				const FRecordset Line = Out.Related("move_line_ids");
				CHECK_EQ(Line.Related("result_package_id").Id(), Box); // reserved whole, it was to go along
				Base::Write(Line, Env.Vals({{"quantity", FValue(3.0)}}));
				Out.Call(Stock::FinishMoves, true);
				CHECK_EQ(StateOf(Out), "done");
				CHECK(Line.Related("result_package_id").IsEmpty());
				CHECK_EQ(FPackageWorld::Held(Env, Box, World.Shelf, World.Product), 2.0);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Box), World.Shelf);
				const FRecordset Rest = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 2)});
				Rest.Call(Stock::ConfirmMoves);
				Rest.Call(Stock::FinishMoves, false);
				CHECK_EQ(Rest.Related("move_line_ids").Related("result_package_id").Id(), Box);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Box), World.Customers);
				FPackageWorld::CheckPlaces(Env);
			});
		});

		Run("packages: switched off, a transfer that named a pallet brings what is there of it, and the pallet stays with the rest", []
		{
			const FPackageWorld World;
			st_id Pallet = 0;
			st_id Taken = 0;
			st_id Left = 0;
			st_id Transfer = 0;
			World.AsSal([&](FEnv& Env)
			{
				Pallet = FPackageWorld::MakePackage(Env);
				Taken = World.MakeFull(Env, 1, 0, Pallet);
				Left = World.MakeFull(Env, 2, 0, Pallet);
				Transfer = World.MoveWhole(Env, {Pallet}).Id();
			});
			World.SwitchParts({{"group_tracking_lot", false}});
			World.AsSal([&](FEnv& Env)
			{
				const FRecordset Moving = Env["stock.picking"].Browse({Transfer});
				Base::Unlink(Moving.Related("move_line_ids").Filtered([&](const FRecordset& Line)
				{ return Line.Related("package_id").Id() == Left; }));
				Moving.Call(Stock::ValidateTransfer);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Taken), World.Bin);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, Taken), 0);
				CHECK_EQ(FPackageWorld::PlaceOf(Env, Pallet), World.Shelf);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, Left), Pallet);
				CHECK(Moving.Related("package_ids").IsEmpty());
				FPackageWorld::CheckPlaces(Env);
			});
		});
	}

	void ScreenTests()
	{
		Run("packages: what a package held and when is found by its done lines, with those inside it; its label prints", []
		{
			const FPackageWorld World;
			st_id Pallet = 0;
			st_id Box = 0;
			World.AsSal([&](FEnv& Env)
			{
				Pallet = FPackageWorld::MakePackage(Env);
				Box = World.MakeFull(Env, 2, 0, Pallet);
				World.MakeFull(Env, 3); // another's
				World.MoveWhole(Env, {Pallet}).Call(Stock::ValidateTransfer);
				const FRecordset Form = FPackageWorld::One(Env, Pallet);
				CHECK_EQ(Form.Related("contained_quant_ids").Related("package_id").Id(), Box);
				CHECK(FPackageWorld::One(Env, Pallet).Related("quant_ids").Filtered([](const FRecordset& Quant)
				{ return Quant.Get("quantity").AsFloat() > 0; })
				          .IsEmpty());
			});
			const FJsonDoc Held = FJsonDoc::array({"&", FJsonDoc::array({"state", "=", "done"}), "|", FJsonDoc::array({"package_id", "child_of", Pallet}), FJsonDoc::array({"result_package_id", "child_of", Pallet})});
			const FRemote Found = On(World.AsClerk, "stock.move.line", "search_read", FJsonDoc{{"domain", Held}, {"fields", {"quantity"}}});
			CHECK_EQ(Found.Status, 200);
			CHECK_EQ(Found.Body["records"].size(), 2U);
			CHECK_EQ(Found.Body["records"][0]["quantity"].get<double>(), 2.0);
		});

		Run("packages: their menus and the transfer's button are shown while the switch is on", []
		{
			const FPackageWorld World;
			World.SwitchParts({{"group_tracking_lot", false}});
			CHECK(!Has(FLocationWorld::Screen(World.AsClerk, "stock.picking", "form"), "package_ids"));
			World.SwitchParts({{"group_tracking_lot", true}});
			const std::string Form = FLocationWorld::Screen(World.AsClerk, "stock.picking", "form");
			CHECK(Has(Form, "action_put_in_pack") && Has(Form, "package_ids") && Has(Form, "result_package_id"));
			CHECK(Has(FLocationWorld::Screen(World.AsClerk, "stock.package", "kanban"), "content_description"));
		});
	}

	void AppsStockPackageRulesTestsEach()
	{
		WeightTests();
		CompanyTests();
		AtOnceTests();
		SwitchedOffTests();
		ScreenTests();
	}
} // namespace

extern const FArea AppsStockPackageRulesTests;
constinit const FArea AppsStockPackageRulesTests("stock package rules", {}, AppsStockPackageRulesTestsEach);
