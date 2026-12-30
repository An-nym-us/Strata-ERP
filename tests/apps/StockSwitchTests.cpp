// The three parts of Inventory a company may do without: lots and serial numbers, packages, and batch picking. With all
// switched off nobody meets a word of them, on screens, menus or printed slips, and nobody has a right that is for them
// alone; each switched on shows itself and not the others.
#include "StockCountWorld.h"
#include "Harness.h"
#include "StockReturnWorld.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"
#include "worlds/StockWorld.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include <Strata/TextPatterns.h>
#include <array>
#include <functional>

using namespace Strata;
using namespace StockCountWorld;
using namespace StockReturnWorld;

namespace
{
	struct FSwitch
	{
		const char* Setting;
		const char* Words; // what names it: fields, methods, menus and headings
		// What is only its own: the views of these models, the lists opened from their forms alone, and what a button only the part shows prints. Nothing leads there
		// while the part is off (LeadsTo), so what they say is not looked at then.
		const char* Models;
		const char* OwnView;
		const char* OwnAction;
	};
	constexpr std::array<FSwitch, 3> Switches{{
		{.Setting = "group_stock_production_lot", .Words = R"(\b(lot_id|lot_ids|lot_name|restrict_lot_ids|use_create_lots|use_existing_lots|action_number_lines|removal_date|expiration_date|tracking|[Ll]ots?|[Ss]erials?|Expired)\b)", .Models = R"(stock\.lot)", .OwnView = R"(stock\.move\.line\.lot\.history|product\.label\.lot)", .OwnAction = "stock.action_lot_history"},
		{.Setting = "group_tracking_lot", .Words = R"(\b(package_id|package_ids|result_package_id|package_type_ids?|action_put_in_pack|[Pp]ackages?|Put in Pack)\b)", .Models = R"(stock\.package(\.type)?)", .OwnView = R"(stock\.move\.line\.package\.history)", .OwnAction = "stock.action_package_history"},
		{.Setting = "group_stock_picking_batch", .Words = R"(\b(batch_id|batch_slot|auto_batch|batch_max_[a-z]+|batch_group_by_[a-z_]+|says_how_to_batch|action_put_in_batch|action_make_batches|action_open_wave|is_wave|[Ww]ave|[Ww]aves|[Bb]atch|[Bb]atches|[Bb]atching|Pick Round)\b)", .Models = R"(stock\.picking\.batch(\.line(\.slot)?)?|stock\.add\.to\.wave)", .OwnView = "", .OwnAction = ""},
	}};
	using FOnOff = std::array<bool, 3>;

	// Storage Locations are on all the while: their screens speak of packages too.
	void Turn(const FLocationWorld& World, const FOnOff& On3)
	{
		FJsonDoc Values{{"group_stock_multi_locations", true}};
		for (size_t Index = 0; Index < Switches.size(); ++Index)
		{
			Values[Switches.at(Index).Setting] = On3.at(Index);
		}
		World.SwitchParts(Values);
	}
	bool IsOfPart(const FSwitch& Part, const std::string& Model)
	{
		return std::regex_match(Model, std::regex(Part.Models));
	}

	// The comments and the activities of a model are kept in tables of the mail app's, alike for every model: its own words
	// ("tracking"), and no screen of Inventory.
	bool IsInventorys(const std::string& Model) noexcept
	{
		const bool bOfMail = Model.ends_with(".message") || Model.ends_with(".activity");
		return !bOfMail && (Model.starts_with("stock.") || Model.starts_with("product.") || Model == "res.partner");
	}
	bool IsOfPartOff(const FOnOff& On3, const std::string& Model)
	{
		bool bOff = false;
		for (size_t Index = 0; Index < Switches.size(); ++Index)
		{
			bOff = bOff || (!On3.at(Index) && IsOfPart(Switches.at(Index), Model));
		}
		return bOff;
	}

	// One view as a person is sent it.
	struct FSeen
	{
		std::string Name, Model, Arch, Choices; // the choices of its selection fields
	};
	// The labels a person may choose from in the selection fields the view has.
	std::string ChoicesIn(const std::string& Arch, const FJsonDoc& Fields)
	{
		std::string Out;
		for (const FJsonDoc& Field : Fields)
		{
			if (!Field.contains("selection") || !Has(Arch, "name=\"" + Field["name"].get<std::string>() + "\""))
			{
				continue;
			}
			for (const FJsonDoc& Choice : Field["selection"])
			{
				Out += Choice["label"].get<std::string>() + "; ";
			}
		}
		return Out;
	}
	// Every view of Inventory's a person may open, but those of a part that is off (`On3`). Put in Pack is left out on a step
	// that asks for packages: its operation type says so, whatever the switch.
	std::vector<FSeen> ViewsOf(st_id Person, const Server::FHeaders& Who, const FOnOff& On3)
	{
		const std::regex AskedByStep(R"(<button[^>]*invisible="not package_required[^>]*>)");
		const std::regex StoredWord("'(lot|serial|package|batch)'"); // a choice's stored value in a condition: nobody reads it
		const Host::FEnvPtr Handle = Host::NewEnvAs(Person);
		const FEnv Env(Handle.get());
		std::vector<FSeen> Out;
		for (const FRecordset&& View : Base::Search(Env.Sudo()["ir.ui.view"], FDomain{{.Field = "inherit_id", .OperatorCode = ST_EQ, .Value = FValue()}}))
		{
			const std::string Model(View.Get("model").AsStr());
			const std::string Type(View.Get("type").AsStr());
			const std::string Name(View.Get("name").AsStr());
			bool bOfPartOff = IsOfPartOff(On3, Model);
			for (size_t Index = 0; Index < Switches.size(); ++Index)
			{
				bOfPartOff = bOfPartOff || (!On3.at(Index) && std::regex_match(Name, std::regex(Switches.at(Index).OwnView)));
			}
			FRemote Fields = IsInventorys(Model) && !bOfPartOff ? On(Who, Model, "fields_get") : FRemote();
			if (Fields.Status != 200)
			{
				continue;
			}
			const std::string Sent = std::regex_replace(std::string(Base::GetView(Env[Model], View.Id(), Type).Get("arch").AsStr()), AskedByStep, "");
			const std::string Arch = std::regex_replace(Sent, StoredWord, "");
			Out.push_back({.Name = Name, .Model = Model, .Arch = Arch, .Choices = ChoicesIn(Arch, Fields.Body["fields"])});
		}
		return Out;
	}
	// What of it names the part: "<where>: <word>", in the views, the menus and the removal strategies offered.
	std::vector<std::string> Met(const std::vector<FSeen>& Views, const Server::FHeaders& Who, const char* Words)
	{
		const std::regex Named(Words);
		std::vector<std::string> Out;
		const auto Look = [&](const std::string& Where, const std::string& Text)
		{
			std::smatch Found;
			if (std::regex_search(Text, Found, Named))
			{
				Out.push_back(Where + ": " + Found.str());
			}
		};
		Look("the menus", AskAs(Who, "GET", "/api/menus").Body.dump());
		Look("the removal strategies", On(Who, "product.removal", "search_read", FJsonDoc{{"domain", FJsonDoc::array()}, {"fields", {"name"}}}).Body.dump());
		for (const FSeen& View : Views)
		{
			Look(View.Name, View.Arch);
			Look(View.Name + ", to choose", View.Choices);
		}
		return Out;
	}
	// The views and menus that lead to a screen of the part: a menu of one of its models, or a button or link that opens one.
	std::vector<std::string> LeadsTo(const std::vector<FSeen>& Views, const Server::FHeaders& Who, const FSwitch& Part)
	{
		std::vector<std::string> Out;
		const std::string Menus = AskAs(Who, "GET", "/api/menus").Body.dump();
		if (std::regex_search(Menus, std::regex(std::string("\"") + Part.Models + "\"")))
		{
			Out.emplace_back("the menus");
		}
		std::vector<st_id> Actions;
		AsSystem([&](FEnv& Env)
		{
			for (const FRecordset&& Action : Base::Search(Env["ir.actions.act_window"], FDomain()))
			{
				if (IsOfPart(Part, std::string(Action.Get("res_model").AsStr())))
				{
					Actions.push_back(Action.Id());
				}
			}
			if (*Part.OwnAction)
			{
				Actions.push_back(Env.Ref(Part.OwnAction).Id());
			}
		});
		CHECK(!Actions.empty());
		for (const FSeen& View : Views)
		{
			for (const st_id Action : Actions)
			{
				const std::string Id = "=\"" + std::to_string(Action) + "\"";
				if (Has(View.Arch, "name" + Id) || Has(View.Arch, "action" + Id))
				{
					Out.push_back(View.Name);
				}
			}
		}
		return Out;
	}
	// What a person is offered to filter, group and export by, on every model of Inventory they may open: each field with
	// its label, its help, its choices and the model it leads to. A screen offers no others.
	struct FOffered
	{
		std::string Field, Texts, Model;
	};
	std::vector<FOffered> FieldsOffered(const Server::FHeaders& Who, const FOnOff& On3)
	{
		std::vector<std::string> Models;
		AsSystem([&](FEnv& Env)
		{
			for (const FRecordset&& One : Base::Search(Env["ir.model"], FDomain()))
			{
				Models.emplace_back(One.Get("model").AsStr());
			}
		});
		std::vector<FOffered> Out;
		for (const std::string& Model : Models)
		{
			const FRemote Told = IsInventorys(Model) && !IsOfPartOff(On3, Model) ? On(Who, Model, "fields_get") : FRemote();
			if (Told.Status != 200)
			{
				continue;
			}
			for (const FJsonDoc& Field : Told.Body["fields"])
			{
				const std::string Name = Field["name"].get<std::string>();
				std::string Texts = Name + "; " + Field.value("label", "") + "; " + Field.value("help", "");
				for (const FJsonDoc& Choice : Field.value("selection", FJsonDoc::array()))
				{
					Texts += "; " + Choice["label"].get<std::string>();
				}
				Out.push_back({.Field = std::format("{}.{}", Model, Name), .Texts = Texts, .Model = Field.value("model", "")});
			}
		}
		return Out;
	}
	// Those of them that name the part or lead to it.
	std::vector<std::string> OfferedOf(const std::vector<FOffered>& Fields, const FSwitch& Part)
	{
		const std::regex Named(Part.Words);
		std::vector<std::string> Out;
		for (const FOffered& Field : Fields)
		{
			if (std::regex_search(Field.Texts, Named) || IsOfPart(Part, Field.Model))
			{
				Out.push_back(Field.Field);
			}
		}
		return Out;
	}
	std::string Joined(const std::vector<std::string>& Lines)
	{
		std::string Out;
		for (const std::string& Line : Lines)
		{
			Out += Line + "; ";
		}
		return Out;
	}
	st_id AdminId()
	{
		st_id Admin = 0;
		AsSystem([&](FEnv& Env)
		{ Admin = Env.Ref("base.user_admin").Id(); });
		return Admin;
	}

	void AppsStockSwitchTestsEach()
	{
		Run("stock switches: with lots, packages and batches off nobody meets a word of them; each alone shows itself and not the others", []
		{
			const FLocationWorld World;
			const st_id Admin = AdminId();
			for (const FOnOff& On3 : {FOnOff{{false, false, false}}, FOnOff{{true, false, false}}, FOnOff{{false, true, false}}, FOnOff{{false, false, true}}, FOnOff{{true, true, true}}})
			{
				Turn(World, On3);
				for (const auto& [Person, Who] : {std::pair<st_id, const Server::FHeaders&>(World.Sal, World.AsClerk), {Admin, World.AsAdmin}})
				{
					const std::vector<FSeen> Views = ViewsOf(Person, Who, On3);
					CHECK(Views.size() > 20);
					const auto Product = std::ranges::find(Views, std::string("product.product.form"), &FSeen::Name);
					CHECK(Product != Views.end() && Has(Product->Arch, "stock.lot.product_id") == On3.front()); // the way from a product to its lots
					for (size_t Index = 0; Index < Switches.size(); ++Index)
					{
						const std::vector<std::string> Words = Met(Views, Who, Switches.at(Index).Words);
						const std::vector<std::string> Ways = LeadsTo(Views, Who, Switches.at(Index));
						if (On3.at(Index))
						{
							CHECK(Words.size() > 2 && !Ways.empty());
							continue;
						}
						CHECK_EQ(Joined(Words), "");
						CHECK_EQ(Joined(Ways), "");
					}
				}
			}
		});

		Run("stock switches: no filter, grouping or export is offered a field of a part that is off, and none is answered", []
		{
			const FLocationWorld World;
			for (const FOnOff& On3 : {FOnOff{{false, false, false}}, FOnOff{{true, false, false}}, FOnOff{{false, true, false}}, FOnOff{{false, false, true}}, FOnOff{{true, true, true}}})
			{
				Turn(World, On3);
				for (const Server::FHeaders& Who : {std::cref(World.AsClerk), std::cref(World.AsAdmin)})
				{
					const std::vector<FOffered> Fields = FieldsOffered(Who, On3);
					CHECK(Fields.size() > 200);
					for (size_t Index = 0; Index < Switches.size(); ++Index)
					{
						const std::vector<std::string> Found = OfferedOf(Fields, Switches.at(Index));
						CHECK(!On3.at(Index) || Found.size() > 2);
						CHECK_EQ(On3.at(Index) ? std::string() : Joined(Found), "");
					}
					for (const auto& [Field, bOn] : {std::pair{"lot_id", On3.at(0)}, {"package_id", On3.at(1)}})
					{
						for (const char* Model : {"stock.quant", "stock.move.line", "stock.count.line"})
						{
							CHECK_EQ(On(Who, Model, "search", FJsonDoc{{"domain", {{Field, "=", false}}}}).Status == 200, bOn);
							CHECK_EQ(On(Who, Model, "read_group", FJsonDoc{{"groupby", {Field}}}).Status == 200, bOn);
						}
					}
				}
			}
		});

		Run("stock switches: where stock is and moves, its lot and package are said while they are on", []
		{
			const FLocationWorld World;
			Turn(World, {{true, true, true}});
			const std::vector<FSeen> Views = ViewsOf(World.Sal, World.AsClerk, {{true, true, true}});
			for (const char* Name : {"stock.picking.document.transfer", "stock.quant.list", "stock.quant.form", "stock.quant.search", "stock.move.line.list", "stock.move.line.search"})
			{
				const auto Found = std::ranges::find_if(Views, [&](const FSeen& View)
				{ return View.Name == Name; });
				CHECK(Found != Views.end());
				CHECK_EQ(std::string(Name) + (Has(Found->Arch, "name=\"lot_id\"") ? " lot" : "") + (Has(Found->Arch, "name=\"package_id\"") ? " package" : ""), std::string(Name) + " lot package");
			}
		});

		Run("stock switches: what is only for a part is nobody's right while it is off, and a clerk's again when it is on", []
		{
			const FLocationWorld World;
			const st_id Lamp = FLocationWorld::Make("product.product", {{"name", "Lamp"}});
			const FJsonDoc All{{"domain", FJsonDoc::array()}, {"fields", {"id"}}};
			const auto Status = [](const Server::FHeaders& Who, const char* Model, const char* Call, const FJsonDoc& Body)
			{ return On(Who, Model, Call, Body).Status; };
			// A model nobody has a right to is answered for as one that is not there. Batches an administrator may always delete, so
			// they are there for them, and not to be read.
			const auto Check = [&](const char* Number, int Wanted)
			{
				CHECK_EQ(Status(World.AsClerk, "stock.lot", "create", FJsonDoc{{"values", {{"name", Number}, {"product_id", Lamp}}}}), Wanted);
				CHECK_EQ(Status(World.AsClerk, "stock.package", "create", FJsonDoc{{"values", FJsonDoc::object()}}), Wanted);
				for (const char* Model : {"stock.picking.batch", "stock.picking.batch.line", "stock.picking.batch.line.slot"})
				{
					CHECK_EQ(Status(World.AsClerk, Model, "search_read", All), Wanted == 200 ? 200 : 404);
					CHECK_EQ(Status(World.AsAdmin, Model, "search_read", All), Wanted == 200 || std::string_view(Model) == "stock.picking.batch" ? Wanted : 404);
				}
				CHECK_EQ(Status(World.AsAdmin, "stock.lot", "create", FJsonDoc{{"values", {{"name", std::string(Number) + "/2"}, {"product_id", Lamp}}}}), Wanted);
				CHECK_EQ(Status(World.AsAdmin, "stock.package", "create", FJsonDoc{{"values", FJsonDoc::object()}}), Wanted);
				// What the forms do not have is not offered to a filter or an export either.
				const std::string Transfers = On(World.AsClerk, "stock.picking", "fields_get").Body.dump();
				const std::string Types = On(World.AsClerk, "stock.picking.type", "fields_get").Body.dump();
				CHECK_EQ(Has(Transfers, "\"batch_id\"") && Has(Transfers, "\"package_ids\"") && Has(Types, "\"use_create_lots\"") && Has(Types, "\"auto_batch\""), Wanted == 200);
				CHECK_EQ(Has(Transfers, "\"batch_id\"") || Has(Transfers, "\"package_ids\"") || Has(Types, "\"use_create_lots\"") || Has(Types, "\"auto_batch\""), Wanted == 200);
			};
			Check("L1", 403);
			Turn(World, {{true, true, true}});
			Check("L2", 200);
			Turn(World, {{false, false, false}});
			Check("L3", 403);
			// Stock and old transfers may still name them: they stay readable, or a return of such goods would be refused.
			CHECK_EQ(Status(World.AsClerk, "stock.lot", "search_read", All), 200);
			CHECK_EQ(Status(World.AsClerk, "stock.package", "search_read", All), 200);
		});

		Run("stock switches: with lots and packages off a clerk's stock of them is traced and told still, and another company's is not", []
		{
			const FEngineWorld World;
			const st_id Away = StockEngineWorld::FEngineWorld::MakeOtherWarehouse(World.South);
			st_id Lot = 0;
			st_id Box = 0;
			st_id Mine = 0;
			st_id Went = 0;
			AsSystem([&](FEnv& Env)
			{
				// The number, the place Yard and the customers are of every company.
				Lot = Base::Create(Env["stock.lot"], Env.Vals({{"name", "L-1"}, {"product_id", FValue::Ref(World.Product)}, {"company_id", FValue()}})).Id();
				Box = Base::Create(Env["stock.package"], Env.Vals({{"company_id", FValue::Ref(World.Company)}})).Id();
				const st_id Yard = Base::Create(Env["stock.location"], Env.Vals({{"name", "Yard"}, {"usage", "internal"}})).Id();
				const auto Moved = [&](st_id From, st_id To, double Quantity, st_id OfCompany, st_id Into = 0)
				{
					const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, From, To, 0, Quantity, 0, 0, OfCompany)});
					const FRecordset Line = FEngineWorld::MakeLine(Env, Move, From, Quantity);
					Base::Write(Line, Env.Vals({{"lot_id", FValue::Ref(Lot)}, {"result_package_id", Into ? FValue::Ref(Into) : FValue()}}));
					Move.Call(Stock::FinishMoves, false);
					return Line.Id();
				};
				Mine = Moved(World.Vendors, Yard, 5, World.Company);
				Moved(World.Vendors, Yard, 7, World.South);
				Moved(World.Vendors, Away, 70, World.South);
				Moved(World.Vendors, World.Shelf, 4, World.Company, Box);
				Went = Moved(Yard, World.Customers, 2, World.Company);
				Env.Commit();
			});
			World.SwitchParts({{"group_stock_production_lot", false}, {"group_tracking_lot", false}});
			AsSystem([&](FEnv& Env) { // there is something to keep from the clerk
				CHECK_EQ(Env["stock.move.line"].Browse({Went}).Related("came_from_line_ids").Num(), 2U);
				CHECK_EQ(Env["stock.lot"].Browse({Lot}).Get("product_qty").AsFloat(), 84.0);
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				CHECK(Env["stock.move.line"].Browse({Went}).Related("came_from_line_ids").Ids() == std::vector<st_id>{Mine});
				CHECK(Env["stock.move.line"].Browse({Mine}).Related("went_to_line_ids").Ids() == std::vector<st_id>{Went});
				CHECK_EQ(Env["stock.lot"].Browse({Lot}).Get("product_qty").AsFloat(), 14.0); // the shelf's and the yard's
				const FRecordset Held = Env["stock.package"].Browse({Box});
				CHECK_EQ(std::string(Held.Get("content_description").AsStr()), "4 Lamp");
				CHECK_EQ(Held.Related("contained_quant_ids").Get("quantity").AsFloat(), 4.0);
			});
		});

		Run("stock switches: with lots and packages off a clerk counts what has them, a blind count tells nothing, and no line is found by them", []
		{
			const FCountWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Box = Base::Create(Env["stock.package"], Env.Vals({{"name", "BOX-7"}, {"company_id", FValue::Ref(World.Company)}})).Id();
				for (const auto& [Product, Quantity] : {std::pair{World.Product, 4.0}, {World.Desk, 6.0}})
				{
					const st_id Lot = Base::Create(Env["stock.lot"], Env.Vals({{"name", "L-1"}, {"product_id", FValue::Ref(Product)}, {"company_id", FValue::Ref(World.Company)}})).Id();
					const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, 0, Quantity, 0, Product)});
					Base::Write(FEngineWorld::MakeLine(Env, Move, World.Vendors, Quantity), Env.Vals({{"lot_id", FValue::Ref(Lot)}, {"result_package_id", FValue::Ref(Box)}}));
					Move.Call(Stock::FinishMoves, false);
				}
				Env.Commit();
			});
			const auto Finds = [&](const char* Text)
			{
				const FRemote Found = On(World.AsClerk, "stock.count.line", "search", FJsonDoc{{"domain", {{"find_text", "ilike", Text}}}});
				CHECK_EQ(Found.Status, 200);
				return Found.Body["ids"];
			};
			World.SwitchParts({{"group_stock_production_lot", false}, {"group_tracking_lot", false}});
			st_id Line = World.Line(World.Count(World.AsClerk, {{"product_ids", {World.Product}}}));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", Line, "qty_expected"), FJsonDoc(4.0));
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count.line", Line, "action_as_expected"), std::string());
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", Line, "qty_counted"), FJsonDoc(4.0));
			const st_id Blind = World.Line(World.Count(World.AsAdmin, {{"blind", true}, {"product_ids", {World.Desk}}}), World.Desk);
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", Blind, "qty_expected"), FJsonDoc(nullptr));
			CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.count.line", Blind, "qty_expected"), FJsonDoc(6.0));
			CHECK_EQ(Finds("Lam"), FJsonDoc::array({Line}));
			const auto Told = [&]
			{ return FCountWorld::Read(World.AsClerk, "stock.count.line", Line, "find_text").dump(); };
			for (const bool bOn : {false, true})
			{
				World.SwitchParts({{"group_stock_production_lot", bOn}});
				CHECK_EQ(Finds("L-1").size(), size_t(bOn ? 2 : 0));
				CHECK_EQ(Has(Told(), "L-1"), bOn);
			}
			StockCountWorld::FCountWorld::CancelCounts();
			World.SwitchParts({{"group_tracking_lot", true}});
			Line = World.Line(World.Count(World.AsClerk, {{"product_ids", {World.Product}}})); // with packages on it names the box
			StockCountWorld::FCountWorld::CancelCounts();
			for (const bool bOn : {true, false})
			{
				World.SwitchParts({{"group_tracking_lot", bOn}});
				CHECK_EQ(Finds("BOX-7").size(), size_t(bOn ? 1 : 0));
				CHECK_EQ(Has(Told(), "BOX-7"), bOn);
			}
		});

		Run("stock switches: with lots and packages off a clerk returns goods of a lot, out of that lot and no other", []
		{
			const FReturnWorld World;
			const st_id First = World.Lot("L-1");
			const st_id Second = World.Lot("L-2");
			World.DoneInLots(true, {{.Lot = First, .Package = 0, .Quantity = 5}});
			const st_id Receipt = World.DoneInLots(true, {{.Lot = Second, .Package = 0, .Quantity = 5}});
			World.SwitchParts({{"group_stock_production_lot", false}, {"group_tracking_lot", false}});
			FReturnWorld::Keep(World.Sal, [&](FEnv& Env)
			{
				CHECK_ERROR("Lamp: 5 Units can still be returned, not 6", FReturnWorld::Returned(Env, Receipt, 6, true)); // and no lot is named
				FReturnWorld::Returned(Env, Receipt, 2, true);
			});
			AsSystem([&](FEnv& Env)
			{
				for (const auto& [Lot, Left] : {std::pair{First, 5.0}, {Second, 3.0}})
				{
					CHECK_EQ(Base::Search(Env["stock.quant"], FDomain{{"lot_id", ST_EQ, FValue::Ref(Lot)}, {"location_id", ST_EQ, FValue::Ref(World.Shelf)}}).Get("quantity").AsFloat(), Left);
				}
				FReturnWorld::CheckQuantsAddUp(Env);
			});
		});

		Run("stock switches: with lots off nobody makes a product stored by them, in whatever way it is brought in", []
		{
			const FCountWorld World;
			const st_id Own = World.Desk;
			const auto Asks = [&](const char* StoredBy)
			{
				const FRemote Made = On(World.AsAdmin, "product.product", "create", FJsonDoc{{"values", {{"name", "Milk"}, {"store_by", StoredBy}}}});
				const std::string Written = FCountWorld::Write(World.AsAdmin, "product.product", Own, {{"store_by", StoredBy}});
				return std::pair(Made.Status == 200, Written.empty());
			};
			World.SwitchParts({{"group_stock_production_lot", false}});
			for (const char* StoredBy : {"lot", "serial"})
			{
				CHECK(Asks(StoredBy) == std::pair(false, false));
			}
			CHECK_EQ(On(World.AsAdmin, "product.product", "create", FJsonDoc{{"values", {{"name", "Bread"}, {"is_storable", true}}}}).Status, 200);
			World.SwitchParts({{"group_stock_production_lot", true}});
			CHECK(Asks("lot") == std::pair(true, true));
		});

		Run("stock switches: a delivery slip names lots only while its own setting is on, and never while lots are off", []
		{
			const FCountWorld World;
			const auto SlipNamesLots = [&]
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
				const FEnv Env(Handle.get());
				const FRecordset Slip = Env.Sudo().Ref("stock.document_delivery");
				return Has(std::string(Base::GetView(Env["stock.picking"], Slip.Id(), std::string(Slip.Get("type").AsStr())).Get("arch").AsStr()), "lot_id");
			};
			CHECK(!SlipNamesLots()); // off until somebody asks for it
			World.SwitchParts({{"group_lot_on_delivery_slip", true}});
			CHECK(SlipNamesLots());
			World.SwitchParts({{"group_stock_production_lot", false}});
			CHECK(!SlipNamesLots());
			World.SwitchParts({{"group_stock_production_lot", true}, {"group_lot_on_delivery_slip", false}});
			CHECK(!SlipNamesLots());
		});
	}
} // namespace

extern const FArea AppsStockSwitchTests;
constinit const FArea AppsStockSwitchTests("stock switches", {}, AppsStockSwitchTestsEach);
