// The screens of a product and a category beside their stock (StockProductScreen.h): found by reference and barcode, the
// routes that may be chosen, tags, notes in the panel below the messages, the words a transfer takes over from its product,
// and what the buttons lead to and count.
#include "StockChainWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "worlds/LoginWorld.h"
#include "worlds/StockWorld.h"

#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace StockChainWorld;

namespace
{
	// The ids a name search gives one user, in its order.
	std::vector<st_id> Named(const Server::FHeaders& Who, const char* Typed, int Limit = 0, const FJsonDoc& Domain = FJsonDoc::array())
	{
		std::vector<st_id> Ids;
		const FRemote Answer = On(Who, "product.product", "name_search", FJsonDoc{{"name", Typed}, {"limit", Limit}, {"domain", Domain}});
		CHECK_EQ(Answer.Status, 200);
		for (const FJsonDoc& Pair : Answer.Body["result"])
		{
			Ids.push_back(Pair[0].get<st_id>());
		}
		return Ids;
	}
	// The ids a search gives one user, or the refusal.
	std::string Found(const Server::FHeaders& Who, const char* Model, const FJsonDoc& Domain)
	{
		const FRemote Answer = On(Who, Model, "search", FJsonDoc{{"domain", Domain}});
		return Answer.Status == 200 ? Answer.Body["ids"].dump() : Answer.Body.dump();
	}
	std::string ListOf(std::initializer_list<st_id> Ids)
	{
		return FJsonDoc(std::vector<st_id>(Ids)).dump();
	}
	// One field of one record as one user reads it.
	FJsonDoc ReadOne(const Server::FHeaders& Who, const char* Model, st_id Id, const char* Field)
	{
		const FRemote Answer = On(Who, Model, "read", FJsonDoc{{"ids", {Id}}, {"fields", {Field}}});
		CHECK_EQ(Answer.Status, 200);
		return Answer.Status == 200 && !Answer.Body["records"].empty() ? Answer.Body["records"][0].value(Field, FJsonDoc()) : FJsonDoc();
	}

	void FindingTests()
	{
		Run("stock product screen: a product is found by its reference and its barcode, the one meant exactly first", []
		{
			const FLocationWorld World;
			const st_id Holder = FLocationWorld::Make("product.product", {{"name", "A holder for REF-1"}});
			const st_id Lamp = FLocationWorld::Make("product.product", {{"name", "Lamp"}, {"default_code", "REF-1"}, {"barcode", "5901234123457"}});
			const st_id Longer = FLocationWorld::Make("product.product", {{"name", "Desk"}, {"default_code", "ref-12"}});
			const st_id Theirs = FLocationWorld::Make("product.product", {{"name", "Southern"}, {"default_code", "REF-1"}, {"company_id", FValue::Ref(World.South)}});
			const st_id Gone = FLocationWorld::Make("product.product", {{"name", "Old"}, {"default_code", "REF-1"}, {"active", false}});

			CHECK_EQ(Named(World.AsClerk, "REF-1"), (std::vector<st_id>{Lamp, Holder, Longer})); // the exact one, then by name
			CHECK_EQ(Named(World.AsClerk, "REF-1", 1), std::vector<st_id>{Lamp});
			CHECK_EQ(Named(World.AsClerk, "REF-1", 2), (std::vector<st_id>{Lamp, Holder}));
			CHECK_EQ(Named(World.AsClerk, "5901234123457", 7), std::vector<st_id>{Lamp});
			CHECK_EQ(Named(World.AsClerk, "4123"), std::vector<st_id>{Lamp});
			CHECK_EQ(Named(World.AsClerk, "lam"), std::vector<st_id>{Lamp});
			CHECK_EQ(Named(World.AsClerk, "REF-9"), std::vector<st_id>{});
			CHECK_EQ(Named(World.AsClerk, ""), (std::vector<st_id>{Holder, Longer, Lamp})); // nothing typed: all, by name
			CHECK_EQ(Named(World.AsClerk, "", 2), (std::vector<st_id>{Holder, Longer}));
			CHECK_EQ(Named(World.AsClerk, "REF-1", 0, {{"id", "!=", Lamp}}), (std::vector<st_id>{Holder, Longer})); // what the field asks beside it holds for all of them
			CHECK_EQ(Named(World.AsClerk, "REF-1", 0, {{"id", "=", Theirs}}), std::vector<st_id>{});
			CHECK_EQ(Named(World.AsClerk, "REF-1", 0, {{"active", "=", false}}), std::vector<st_id>{Gone});
			CHECK(On(World.AsNobody, "product.product", "name_search", FJsonDoc{{"name", "REF-1"}}).Status != 200);

			// What is typed above the list looks in the same three.
			const std::string Search = FLocationWorld::Screen(World.AsClerk, "product.product", "search");
			for (const char* Part : {"name=\"name\"", "name=\"default_code\"", "name=\"barcode\"", "name=\"goods\"", "name=\"services\"", "name=\"to_sell\"", "name=\"to_purchase\"", "name=\"in_stock\"", "name=\"below_zero\""})
			{
				CHECK(Has(Search, Part));
			}
			CHECK(!Has(Search, "name=\"numbered\"")); // lots are switched off
		});

		Run("stock product screen: products in stock and below zero are found by what the reader may see of it", []
		{
			const FEngineWorld World;
			const FJsonDoc InStock{{"stock_quant_ids", "any", {{"location_id.warehouse_id", "!=", false}, {"quantity", ">", 0}}}};
			const FJsonDoc BelowZero{{"stock_quant_ids", "any", {{"location_id.warehouse_id", "!=", false}, {"quantity", "<", 0}}}};
			CHECK_EQ(Found(World.AsClerk, "product.product", InStock), "[]");
			World.Receive(3);
			const st_id Away = FEngineWorld::MakeOtherWarehouse(World.South);
			AsSystem([&](FEnv& Env)
			{
				World.SendBelowZero(Env, Away, 2, 0, World.South);
				World.SendBelowZero(Env, World.Output, 4, World.Desk);
				Env.Commit();
			});
			CHECK_EQ(Found(World.AsClerk, "product.product", InStock), ListOf({World.Product}));
			CHECK(Has(FEngineWorld::Screen(World.AsClerk, "product.product", "search"), "name=\"numbered\""));
			CHECK_EQ(Found(World.AsClerk, "product.product", BelowZero), ListOf({World.Desk})); // not the lamp the other company is short of
		});
	}

	void ChoiceTests()
	{
		Run("stock product screen: products and categories offer the routes that may be chosen on them", []
		{
			const FLocationWorld World;
			World.SwitchParts({{"group_stock_multi_locations", true}});
			const auto Offered = [&](const char* Model)
			{
				const FRemote Answer = On(World.AsAdmin, Model, "fields_get", FJsonDoc::object());
				CHECK_EQ(Answer.Status, 200);
				return Answer.Body.dump();
			};
			CHECK(Has(Offered("product.product"), "'product_selectable', '=', True"));
			CHECK(Has(Offered("product.category"), "'product_categ_selectable', '=', True"));
			// A route made by hand is for products until somebody says otherwise; one of a warehouse's own is not.
			const FRemote Made = On(World.AsAdmin, "stock.route", "create", FJsonDoc{{"values", {{"name", "By hand"}}}});
			CHECK_EQ(Made.Status, 200);
			const st_id Route = Made.Body["id"].get<st_id>();
			CHECK_EQ(ReadOne(World.AsAdmin, "stock.route", Route, "product_selectable"), FJsonDoc(true));
			CHECK_EQ(ReadOne(World.AsAdmin, "stock.route", Route, "product_categ_selectable"), FJsonDoc(nullptr));
			const st_id House = FLocationWorld::Make("stock.warehouse", {{"name", "Hub"}, {"code", "HUB"}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Hub = Env["stock.warehouse"].Browse({House});
				CHECK(!Hub.Related("reception_route_id").Get("product_selectable").AsBool());
				CHECK(!Hub.Related("delivery_route_id").Get("product_selectable").AsBool());
			});
		});

		Run("stock product screen: an administrator makes tags, each name once; a clerk reads them", []
		{
			const FLocationWorld World;
			const FRemote Made = On(World.AsAdmin, "product.tag", "create", FJsonDoc{{"values", {{"name", "Fragile"}}}});
			CHECK_EQ(Made.Status, 200);
			CHECK(Has(On(World.AsAdmin, "product.tag", "create", FJsonDoc{{"values", {{"name", "Fragile"}}}}).Error(), "There is a tag of this name already"));
			CHECK_EQ(On(World.AsClerk, "product.tag", "create", FJsonDoc{{"values", {{"name", "New"}}}}).Status, 403);
			const FRemote Lamp = On(World.AsAdmin, "product.product", "create", FJsonDoc{{"values", {{"name", "Lamp"}, {"product_tag_ids", {Made.Body["id"]}}}}});
			CHECK_EQ(Lamp.Status, 200);
			CHECK(Has(ReadOne(World.AsClerk, "product.product", Lamp.Body["id"].get<st_id>(), "product_tag_ids").dump(), Made.Body["id"].dump()));
			CHECK(HasMenu(AskAs(World.AsAdmin, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Product Tags"}));
			CHECK(!HasMenu(AskAs(World.AsClerk, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Product Tags"}));
		});
	}

	void NoteTests()
	{
		Run("stock product screen: notes about a product are kept in the panel below its messages, and those written before it stay in sight", []
		{
			const FLocationWorld World;
			const st_id Lamp = FLocationWorld::Make("product.product", {{"name", "Lamp"}});
			const st_id Theirs = FLocationWorld::Make("product.product", {{"name", "Southern"}, {"company_id", FValue::Ref(World.South)}});
			const std::string Form = FLocationWorld::Screen(World.AsClerk, "product.product", "form");
			CHECK(Has(Form, "<chatter"));
			// One written before there was that panel is shown for as long as it holds something, and only then.
			const size_t Page = Form.find("name=\"internal_note\"");
			CHECK(Page != std::string::npos && Has(Form.substr(Form.rfind('<', Page), 120), "invisible=\"not description\""));
			CHECK(Has(Form, "name=\"description\""));
			const auto Say = [&](const Server::FHeaders& Who, st_id Product)
			{ return On(Who, "product.product", "call/message_post", FJsonDoc{{"ids", {Product}}, {"args", {"The shade breaks easily", "note", FJsonDoc::array()}}}).Status; };
			CHECK_EQ(Say(World.AsClerk, Lamp), 200);
			CHECK_EQ(Say(World.AsAdmin, Lamp), 200);
			CHECK(Say(World.AsClerk, Theirs) != 200);
			CHECK(Say(World.AsNobody, Lamp) != 200);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env["product.product"].Browse({Lamp}).Related("message_ids").Num(), 2U); });
		});

		Run("stock product screen: a move takes over what its product says to whoever does that kind of work", []
		{
			const FChainWorld World("one_step", "pick_ship", EDeliverySteps::AllAtOnce);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"description_pickingin", "Look for broken glass"}, {"description_pickingout", "Wrap in two layers"}, {"description_picking", "Two people"}}));
				const auto Said = [&](st_id Move)
				{ return std::string(Env["stock.move"].Browse({Move}).Get("description_picking").AsStr()); };
				const st_id In = World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 1);
				Env.Commit();
				CHECK_EQ(Said(In), "Look for broken glass");
				CHECK_EQ(Said(World.Announce(Env, 2)), "Look for broken glass");
				// By no operation, and for a product that says nothing: nothing.
				const st_id Plain = World.MakeMove(Env, World.Shelf, World.Output, 0, 1);
				const st_id Quiet = World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 1, 0, World.Desk);
				Env.Commit();
				CHECK_EQ(Said(Plain), "");
				CHECK_EQ(Said(Quiet), "");
				// Words of its own stay, whatever else changes; another product brings its own.
				Base::Write(Env["stock.move"].Browse({Quiet}), Env.Vals({{"description_picking", "Ring twice"}, {"product_id", FValue::Ref(World.Product)}}));
				Base::Write(Env["stock.move"].Browse({In}), Env.Vals({{"product_id", FValue::Ref(World.Desk)}}));
				Env.Commit();
				CHECK_EQ(Said(Quiet), "Ring twice");
				CHECK_EQ(Said(In), "");
				// Cleared by hand it stays cleared.
				Base::Write(Env["stock.move"].Browse({In}), Env.Vals({{"product_id", FValue::Ref(World.Product)}}));
				Env.Commit();
				Base::Write(Env["stock.move"].Browse({In}), Env.Vals({{"description_picking", FValue()}}));
				Env.Commit();
				CHECK_EQ(Said(In), "");
				// The pick before a delivery is work inside: it does not say what the delivery says.
				const std::vector<st_id> Chain = FChainWorld::Answer(Env, World.MakeNeed(Env, 3));
				Env.Commit();
				CHECK_EQ(Chain.size(), size_t(2));
				CHECK_EQ(Said(Chain.front()), "Two people");
				CHECK_EQ(Said(Chain.back()), "Wrap in two layers");
			});
			CHECK(Has(On(World.AsAdmin, "product.product", "write", FJsonDoc{{"ids", {World.Product}}, {"values", {{"sale_delay", -1}}}}).Error(), "before the order"));
			CHECK_EQ(On(World.AsAdmin, "product.product", "write", FJsonDoc{{"ids", {World.Product}}, {"values", {{"sale_delay", 0}}}}).Status, 200);
		});
	}

	void ButtonTests()
	{
		Run("stock product screen: the buttons count and lead to the lots, putaway rules and products the reader may see", []
		{
			const FEngineWorld World;
			World.SwitchParts({{"group_stock_multi_locations", true}});
			const st_id Goods = FEngineWorld::Make("product.category", {{"name", "Goods"}});
			const st_id Lamps = FEngineWorld::Make("product.category", {{"name", "Lamps"}, {"parent_id", FValue::Ref(Goods)}});
			const st_id Other = FEngineWorld::Make("product.category", {{"name", "Other"}});
			const st_id Phone = FEngineWorld::Make("product.product", {{"name", "Phone"}, {"categ_id", FValue::Ref(Lamps)}, {"store_by", "lot"}});
			FEngineWorld::Make("product.product", {{"name", "Southern"}, {"categ_id", FValue::Ref(Lamps)}, {"company_id", FValue::Ref(World.South)}});
			FEngineWorld::Make("stock.lot", {{"name", "L1"}, {"product_id", FValue::Ref(Phone)}});
			const auto Rule = [&](const char* Field, st_id Id)
			{ return FEngineWorld::Make("stock.putaway.rule", {{"location_in_id", FValue::Ref(World.Shelf)}, {"location_out_id", FValue::Ref(World.Shelf)}, {Field, FValue::Ref(Id)}, {"company_id", FValue::Ref(World.Company)}}); };
			const st_id Own = Rule("product_id", Phone);
			const st_id Above = Rule("category_id", Goods);
			Rule("product_id", World.Desk);
			Rule("category_id", Other);

			const auto Lots = [&](st_id Product)
			{ return On(World.AsClerk, "product.product", "linked_counts", FJsonDoc{{"id", Product}, {"links", {"stock.lot.product_id"}}}).Body["counts"]["stock.lot.product_id"]["count"]; };
			CHECK_EQ(Lots(Phone), FJsonDoc(1));
			CHECK_EQ(Lots(World.Desk), FJsonDoc(0));
			CHECK_EQ(ReadOne(World.AsClerk, "product.product", Phone, "putaway_rule_count"), FJsonDoc(2));
			const FJsonDoc Opened = On(World.AsClerk, "product.product", "call/action_view_related_putaway_rules", FJsonDoc{{"ids", {Phone}}}).Body.at("result");
			CHECK_EQ(Opened.at("res_ids"), FJsonDoc({Own, Above}));
			CHECK_EQ(Opened.at("defaults"), FJsonDoc({{"default_product_id", Phone}}));
			CHECK_EQ(ReadOne(World.AsClerk, "product.category", Goods, "product_count"), FJsonDoc(1)); // the one below it, not the other company's
			CHECK_EQ(ReadOne(World.AsClerk, "product.category", Other, "product_count"), FJsonDoc(0));
			CHECK_EQ(ReadOne(World.AsClerk, "product.category", Goods, "putaway_rule_count"), FJsonDoc(1));

			const std::string Form = FEngineWorld::Screen(World.AsClerk, "product.product", "form");
			CHECK(Has(Form, "stock.lot.product_id") && Has(Form, "putaway_rule_count") && Has(Form, "description_pickingin") && Has(Form, "sale_delay"));
			CHECK(!Has(Form, "stock.move.line.product_id")); // one way to its moves
			World.SwitchParts({{"group_stock_multi_locations", false}});
			CHECK(!Has(FEngineWorld::Screen(World.AsClerk, "product.product", "form"), "putaway_rule_count"));
			CHECK(!Has(FEngineWorld::Screen(World.AsClerk, "product.category", "form"), "putaway_rule_count"));
		});
	}

	void AppsStockProductScreenTestsEach()
	{
		FindingTests();
		ChoiceTests();
		NoteTests();
		ButtonTests();
	}
} // namespace

extern const FArea AppsStockProductScreenTests;
constinit const FArea AppsStockProductScreenTests("stock product screen", {}, AppsStockProductScreenTestsEach);
