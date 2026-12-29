// Inventory's products: the All category and no sample data, product defaults and plain fields, the unit category
// rule, the category tree and complete names, archived products, company visibility, menus, screens and access.
#include "worlds/StockWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

using namespace Strata;

namespace
{
	using FValues = std::initializer_list<std::pair<std::string_view, FValue>>;

	// The login world with Inventory installed: Sal is an Inventory user, Nia has no Inventory role, and admin is an
	// Inventory administrator. The standard units and categories are looked up by their data ids.
	struct FProductWorld : FLoginWorld
	{
		Server::FHeaders AsAdmin{}, AsClerk{}, AsNobody{};
		st_id Units = 0, Dozens = 0, Kg = 0, G = 0, M = 0, All = 0, South = 0;

		FProductWorld() noexcept(false)
			: FLoginWorld(true, {"sale", "thide", "stock"})
		{
			AsSystem([&](FEnv& Env)
			{
				const st_id Role = Env.Ref("stock.group_stock_user").Id();
				Base::Write(Env["res.users"].Browse({Sal}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
				Units = Env.Ref("stock.uom_units").Id();
				Dozens = Env.Ref("stock.uom_dozens").Id();
				Kg = Env.Ref("stock.uom_kg").Id();
				G = Env.Ref("stock.uom_g").Id();
				M = Env.Ref("stock.uom_m").Id();
				All = Env.Ref("stock.product_category_all").Id();
				South = Base::Create(Env["res.company"], Env.Vals({{"name", "South"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				Env.Commit();
			});
			AsAdmin = LogIn("admin", AdminPw);
			AsClerk = LogIn("sal", SalPw);
			AsNobody = LogIn("nia", NiaPw);
			CHECK(!AsAdmin.empty() && !AsClerk.empty() && !AsNobody.empty());
		}
		FProductWorld(const FProductWorld&) = delete;
		FProductWorld& operator=(const FProductWorld&) = delete;
		FProductWorld(FProductWorld&&) = delete;
		FProductWorld& operator=(FProductWorld&&) = delete;
		~FProductWorld() = default;

		// A record made as the system, from the values given.
		static st_id Make(const char* Model, FValues Values)
		{
			st_id Out = 0;
			AsSystem([&](FEnv& Env)
			{
				Out = Base::Create(Env[Model], Env.Vals(Values)).Id();
				Env.Commit();
			});
			return Out;
		}

		// The screens of a model as one user is sent them.
		static std::string Screen(const Server::FHeaders& Who, const char* Model, const char* Kind)
		{
			const FRemote Got = On(Who, Model, "get_views", FJsonDoc{{"views", FJsonDoc::array({FJsonDoc::array({false, Kind})})}});
			CHECK_EQ(Got.Status, 200);
			if (!Got.Body["views"].is_object() || !Got.Body["views"].contains(Kind) || !Got.Body["views"][Kind].is_object())
			{
				Fail(__FILE__, __LINE__, std::string(Model) + " " + Kind + ": " + Got.Body.dump());
				return {};
			}
			return Got.Body["views"][Kind].value("arch", std::string());
		}
	};

	bool ContainsId(const FJsonDoc& Ids, st_id Id)
	{
		return std::ranges::any_of(Ids, [Id](const FJsonDoc& Each)
		{ return Each.get<st_id>() == Id; });
	}

	void ProductDataTests()
	{
		Run("stock: the All product category comes with Inventory and there are no sample products", []
		{
			const FProductWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset All = Env.Ref("stock.product_category_all");
				CHECK_EQ(std::string(All.Get("name").AsStr()), "All");
				CHECK(All.Related("parent_id").IsEmpty());
				CHECK_EQ(std::string(All.Get("complete_name").AsStr()), "All");
				CHECK_EQ(Base::Search(Env["product.category"], FDomain()).Num(), 1U);
				CHECK_EQ(Base::Search(Env["product.product"], FDomain()).Num(), 0U);
			});
			const FRemote Categories = On(World.AsClerk, "product.category", "search_read", FJsonDoc{{"fields", {"name", "complete_name"}}});
			CHECK(Categories.Status == 200 && Categories.Body["records"].size() == 1);
			CHECK_EQ(Categories.Body["records"][0]["complete_name"].get<std::string>(), "All");
			CHECK_EQ(On(World.AsClerk, "product.product", "search", FJsonDoc::object()).Body.at("ids").size(), size_t(0));
		});
	}

	void ProductFieldTests()
	{
		Run("stock: an administrator creates a product, an Inventory user only reads it; it starts in All with Units and has Goods defaults", []
		{
			const FProductWorld World;
			const FRemote Made = On(World.AsAdmin, "product.product", "create", FJsonDoc{{"values", {{"name", "Desk Lamp"}}}});
			CHECK_EQ(Made.Status, 200);
			const st_id Simple = Made.Body["id"].get<st_id>();
			const FRemote Seen = On(World.AsClerk, "product.product", "read", FJsonDoc{{"ids", {Simple}}, {"fields", {"name", "default_code", "type", "categ_id", "uom_id", "list_price", "active", "sale_ok", "purchase_ok", "description", "description_sale", "description_purchase", "image_1920", "company_id", "weight", "volume"}}});
			CHECK_EQ(Seen.Status, 200);
			const FJsonDoc& Basic = Seen.Body["records"][0];
			CHECK(Basic["name"] == "Desk Lamp" && Basic["type"] == "consu");
			CHECK(Basic["categ_id"]["id"] == World.All && Basic["uom_id"]["id"] == World.Units);
			CHECK_EQ(Basic["list_price"].get<double>(), 1.0);
			CHECK(Basic["active"] == true && Basic["sale_ok"] == true && Basic["purchase_ok"] == true);
			CHECK_EQ(Basic["weight"].get<double>(), 0.0);
			CHECK_EQ(Basic["volume"].get<double>(), 0.0);
			CHECK(Basic["company_id"].is_null() && Basic["image_1920"].is_null());

			// What every product needs: a name. A kind outside the three choices is refused too.
			const FRemote Nameless = On(World.AsAdmin, "product.product", "create", FJsonDoc{{"values", {{"default_code", "NO-NAME"}}}});
			CHECK_EQ(Nameless.Status, 422);
			CHECK(Has(Nameless.Body.dump(), "name"));
			CHECK_EQ(On(World.AsAdmin, "product.product", "create", FJsonDoc{{"values", {{"name", "Mystery"}, {"type", "storable"}}}}).Status, 422);

			// Every plain field keeps what it was given, including a category and a unit that are not the defaults.
			const st_id Retail = FProductWorld::Make("product.category", {{"name", "Retail"}});
			const FRemote Full = On(World.AsAdmin, "product.product", "create", FJsonDoc{{"values", {{"name", "Fitted Service"}, {"default_code", "SVC-42"}, {"type", "service"}, {"categ_id", Retail}, {"uom_id", World.Kg}, {"list_price", 49.95}, {"active", false}, {"description", "Internal words"}, {"description_sale", "Sales words"}, {"description_purchase", "Purchase words"}, {"sale_ok", false}, {"purchase_ok", false}, {"company_id", World.Company}, {"weight", 2.25}, {"volume", 0.5}}}});
			CHECK_EQ(Full.Status, 200);
			const st_id Detailed = Full.Body["id"].get<st_id>();
			const FRemote FullSeen = On(World.AsClerk, "product.product", "read", FJsonDoc{{"ids", {Detailed}}, {"fields", {"name", "default_code", "type", "categ_id", "uom_id", "list_price", "active", "description", "description_sale", "description_purchase", "sale_ok", "purchase_ok", "company_id", "weight", "volume"}}});
			CHECK_EQ(FullSeen.Status, 200);
			const FJsonDoc& Whole = FullSeen.Body["records"][0];
			CHECK(Whole["name"] == "Fitted Service" && Whole["default_code"] == "SVC-42" && Whole["type"] == "service");
			CHECK(Whole["categ_id"]["id"] == Retail && Whole["uom_id"]["id"] == World.Kg);
			CHECK_EQ(Whole["list_price"].get<double>(), 49.95);
			CHECK(Whole["active"] == false && Whole["sale_ok"] == false && Whole["purchase_ok"] == false);
			CHECK(Whole["description"] == "Internal words" && Whole["description_sale"] == "Sales words" && Whole["description_purchase"] == "Purchase words");
			CHECK(Whole["company_id"]["id"] == World.Company);
			CHECK_EQ(Whole["weight"].get<double>(), 2.25);
			CHECK_EQ(Whole["volume"].get<double>(), 0.5);

			// A combo is a kind of its own too.
			const FRemote Combo = On(World.AsAdmin, "product.product", "create", FJsonDoc{{"values", {{"name", "Gift Set"}, {"type", "combo"}}}});
			CHECK_EQ(Combo.Status, 200);
			CHECK_EQ(On(World.AsClerk, "product.product", "read", FJsonDoc{{"ids", {Combo.Body["id"]}}, {"fields", {"type"}}}).Body.at("records").at(0).at("type").get<std::string>(), "combo");
		});

		Run("stock: a product's unit changes within its category, but never to another category", []
		{
			const FProductWorld World;
			const FRemote Made = On(World.AsAdmin, "product.product", "create", FJsonDoc{{"values", {{"name", "Flour"}, {"uom_id", World.Kg}}}});
			CHECK_EQ(Made.Status, 200); // another unit than the default is fine when the product is made
			const st_id Product = Made.Body["id"].get<st_id>();
			CHECK_EQ(On(World.AsAdmin, "product.product", "write", FJsonDoc{{"ids", {Product}}, {"values", {{"uom_id", World.G}}}}).Status, 200);
			CHECK_EQ(On(World.AsClerk, "product.product", "read", FJsonDoc{{"ids", {Product}}, {"fields", {"uom_id"}}}).Body.at("records").at(0).at("uom_id").at("id"), World.G);
			const FRemote Refused = On(World.AsAdmin, "product.product", "write", FJsonDoc{{"ids", {Product}}, {"values", {{"uom_id", World.M}}}});
			CHECK_EQ(Refused.Status, 422);
			CHECK(Has(Refused.Body.dump(), "Cannot change the unit of measure"));
			CHECK(Has(Refused.Body.dump(), "same category"));
			CHECK(Has(Refused.Body.dump(), "g (Weight)"));
			CHECK(Has(Refused.Body.dump(), "m (Length)"));
			CHECK_EQ(On(World.AsClerk, "product.product", "read", FJsonDoc{{"ids", {Product}}, {"fields", {"uom_id"}}}).Body.at("records").at(0).at("uom_id").at("id"), World.G);
			// A write that leaves the unit alone is not refused, and the unit in the same category as the default is allowed.
			CHECK_EQ(On(World.AsAdmin, "product.product", "write", FJsonDoc{{"ids", {Product}}, {"values", {{"name", "Bread Flour"}}}}).Status, 200);
			const st_id InUnits = On(World.AsAdmin, "product.product", "create", FJsonDoc{{"values", {{"name", "Paper Bags"}}}}).Body.at("id").get<st_id>();
			CHECK_EQ(On(World.AsAdmin, "product.product", "write", FJsonDoc{{"ids", {InUnits}}, {"values", {{"uom_id", World.Dozens}}}}).Status, 200);
			CHECK_EQ(On(World.AsAdmin, "product.product", "write", FJsonDoc{{"ids", {InUnits}}, {"values", {{"uom_id", World.M}}}}).Status, 422);
		});
	}

	void CategoryTreeTests()
	{
		Run("stock: product categories form a tree whose complete_name follows a parent rename and a reparent", []
		{
			const FProductWorld World;
			const FRemote Goods = On(World.AsAdmin, "product.category", "create", FJsonDoc{{"values", {{"name", "Goods"}}}});
			CHECK_EQ(Goods.Status, 200);
			const st_id Top = Goods.Body["id"].get<st_id>();
			const FRemote Lamps = On(World.AsAdmin, "product.category", "create", FJsonDoc{{"values", {{"name", "Lamps"}, {"parent_id", Top}}}});
			CHECK_EQ(Lamps.Status, 200);
			const st_id Middle = Lamps.Body["id"].get<st_id>();
			const FRemote Desk = On(World.AsAdmin, "product.category", "create", FJsonDoc{{"values", {{"name", "Desk Lamps"}, {"parent_id", Middle}}}});
			CHECK_EQ(Desk.Status, 200);
			const st_id Leaf = Desk.Body["id"].get<st_id>();
			const auto CompleteName = [&](st_id Id)
			{ return On(World.AsAdmin, "product.category", "read", FJsonDoc{{"ids", {Id}}, {"fields", {"name", "complete_name", "parent_id"}}}).Body.at("records").at(0); };
			CHECK_EQ(CompleteName(Top)["complete_name"].get<std::string>(), "Goods");
			CHECK_EQ(CompleteName(Middle)["complete_name"].get<std::string>(), "Goods / Lamps");
			CHECK_EQ(CompleteName(Leaf)["complete_name"].get<std::string>(), "Goods / Lamps / Desk Lamps");

			// A rename at the top reaches every category below, and the tree can be searched by child_of.
			CHECK_EQ(On(World.AsAdmin, "product.category", "write", FJsonDoc{{"ids", {Top}}, {"values", {{"name", "Homeware"}}}}).Status, 200);
			CHECK_EQ(CompleteName(Middle)["complete_name"].get<std::string>(), "Homeware / Lamps");
			CHECK_EQ(CompleteName(Leaf)["complete_name"].get<std::string>(), "Homeware / Lamps / Desk Lamps");
			// Writing the same name again finds every complete name already right and leaves them as they are.
			CHECK_EQ(On(World.AsAdmin, "product.category", "write", FJsonDoc{{"ids", {Top}}, {"values", {{"name", "Homeware"}}}}).Status, 200);
			CHECK_EQ(CompleteName(Leaf)["complete_name"].get<std::string>(), "Homeware / Lamps / Desk Lamps");
			const FJsonDoc Added = ParseJsonWithIds(R"({"domain": [["id", "child_of", #]], "fields": ["complete_name"]})", {Top});
			const FRemote Below = On(World.AsAdmin, "product.category", "search_read", Added);
			CHECK_EQ(Below.Status, 200);
			CHECK_EQ(Below.Body["records"].size(), size_t(3));
			CHECK_EQ(On(World.AsAdmin, "product.product", "create", FJsonDoc{{"values", {{"name", "Reading Lamp"}, {"categ_id", Leaf}}}}).Status, 200);
			const FRemote Countable = On(World.AsAdmin, "product.category", "read", FJsonDoc{{"ids", {Leaf}}, {"fields", {"complete_name"}}});
			CHECK_EQ(Countable.Body["records"][0]["complete_name"].get<std::string>(), "Homeware / Lamps / Desk Lamps");

			// Moving the middle category changes the path of the leaf below it.
			CHECK_EQ(On(World.AsAdmin, "product.category", "write", FJsonDoc{{"ids", {Middle}}, {"values", {{"parent_id", World.All}}}}).Status, 200);
			CHECK_EQ(CompleteName(Middle)["complete_name"].get<std::string>(), "All / Lamps");
			CHECK_EQ(CompleteName(Leaf)["complete_name"].get<std::string>(), "All / Lamps / Desk Lamps");
			// A parent that goes takes its children with it, as Odoo's product category does.
			const st_id Branch = FProductWorld::Make("product.category", {{"name", "Throwaway"}});
			const st_id Twig = FProductWorld::Make("product.category", {{"name", "Twig"}, {"parent_id", FValue::Ref(Branch)}});
			CHECK_EQ(On(World.AsAdmin, "product.category", "unlink", FJsonDoc{{"ids", {Branch}}}).Status, 200);
			CHECK_EQ(On(World.AsAdmin, "product.category", "read", FJsonDoc{{"ids", {Twig}}, {"fields", {"name"}}}).Status, 404);
		});
	}

	void ArchiveTests()
	{
		Run("stock: archived products are left out of the default search and found by the Archived filter", []
		{
			const FProductWorld World;
			const auto Created = [&](const char* Name)
			{ return On(World.AsAdmin, "product.product", "create", FJsonDoc{{"values", {{"name", Name}}}}).Body.at("id").get<st_id>(); };
			const st_id Visible = Created("Shown on the shelf");
			const st_id Retired = Created("Retired lamp");
			const st_id Gone = Created("Long gone");
			CHECK_EQ(On(World.AsAdmin, "product.product", "write", FJsonDoc{{"ids", {Retired}}, {"values", {{"active", false}}}}).Status, 200);
			CHECK_EQ(On(World.AsAdmin, "product.product", "write", FJsonDoc{{"ids", {Gone}}, {"values", {{"active", false}}}}).Status, 200);
			const FRemote Default = On(World.AsClerk, "product.product", "search", FJsonDoc::object());
			CHECK_EQ(Default.Status, 200);
			CHECK_EQ(Default.Body["ids"].size(), size_t(1));
			CHECK(ContainsId(Default.Body["ids"], Visible) && !ContainsId(Default.Body["ids"], Retired) && !ContainsId(Default.Body["ids"], Gone));
			const FRemote Archived = On(World.AsClerk, "product.product", "search", ParseJson(R"({"domain": [["active", "=", false]]})"));
			CHECK_EQ(Archived.Status, 200);
			CHECK_EQ(Archived.Body["ids"].size(), size_t(2));
			CHECK(ContainsId(Archived.Body["ids"], Retired) && ContainsId(Archived.Body["ids"], Gone));
			const FRemote Every = On(World.AsClerk, "product.product", "search", ParseJson(R"({"context": {"active_test": false}})"));
			CHECK_EQ(Every.Status, 200);
			CHECK_EQ(Every.Body["ids"].size(), size_t(3));
			CHECK(ContainsId(Every.Body["ids"], Visible));
			const FRemote Named = On(World.AsClerk, "product.product", "name_search", ParseJson(R"({"name": "Retired"})"));
			CHECK_EQ(Named.Status, 200);
			CHECK(Named.Body["result"].empty());
		});
	}

	void MenuAndScreenTests()
	{
		Run("stock: Inventory users get the Products and Product Categories menus and all their screens", []
		{
			const FProductWorld World;
			const FJsonDoc Menus = AskAs(World.AsClerk, "GET", "/api/menus").Body;
			CHECK(HasMenu(Menus, {"Inventory", "Products", "Products"}));
			CHECK(HasMenu(Menus, {"Inventory", "Configuration", "Product Categories"}));
			const FJsonDoc Others = AskAs(World.AsNobody, "GET", "/api/menus").Body;
			CHECK(!HasMenu(Others, {"Inventory", "Products", "Products"}));
			CHECK(!HasMenu(Others, {"Inventory", "Configuration", "Product Categories"}));

			const std::string List = FProductWorld::Screen(World.AsClerk, "product.product", "list");
			CHECK(Has(List, "name=\"name\"") && Has(List, "name=\"default_code\"") && Has(List, "name=\"categ_id\"") && Has(List, "name=\"uom_id\"") && Has(List, "name=\"list_price\""));
			const std::string Form = FProductWorld::Screen(World.AsClerk, "product.product", "form");
			CHECK(Has(Form, "<sheet") && Has(Form, "name=\"description\"") && Has(Form, "name=\"description_sale\"") && Has(Form, "name=\"description_purchase\"") && Has(Form, "name=\"weight\"") && Has(Form, "name=\"volume\"") && Has(Form, "name=\"company_id\"") && Has(Form, "name=\"image_1920\""));
			const std::string Board = FProductWorld::Screen(World.AsClerk, "product.product", "kanban");
			CHECK(Has(Board, "name=\"image_1920\"") && Has(Board, "widget=\"avatar\"") && Has(Board, "name=\"name\"") && Has(Board, "name=\"list_price\""));
			const std::string Search = FProductWorld::Screen(World.AsClerk, "product.product", "search");
			CHECK(Has(Search, "name=\"name\"") && Has(Search, "name=\"default_code\"") && Has(Search, "name=\"categ_id\"") && Has(Search, "name=\"archived\""));

			const std::string CategoryList = FProductWorld::Screen(World.AsClerk, "product.category", "list");
			const std::string CategoryForm = FProductWorld::Screen(World.AsClerk, "product.category", "form");
			CHECK(Has(CategoryList, "name=\"complete_name\"") && Has(CategoryList, "name=\"parent_id\""));
			CHECK(Has(CategoryForm, "name=\"name\"") && Has(CategoryForm, "name=\"parent_id\"") && Has(CategoryForm, "name=\"complete_name\""));
		});
	}

	void AccessTests()
	{
		Run("stock: only Inventory administrators create, change and delete products; Inventory users read them, and plain users are refused", []
		{
			const FProductWorld World;
			const FRemote Made = On(World.AsAdmin, "product.product", "create", FJsonDoc{{"values", {{"name", "Lamp"}}}});
			CHECK_EQ(Made.Status, 200);
			const st_id Product = Made.Body["id"].get<st_id>();
			CHECK_EQ(On(World.AsAdmin, "product.product", "write", FJsonDoc{{"ids", {Product}}, {"values", {{"name", "Renamed lamp"}}}}).Status, 200);
			CHECK_EQ(On(World.AsClerk, "product.product", "create", FJsonDoc{{"values", {{"name", "Not allowed"}}}}).Status, 403);
			CHECK_EQ(On(World.AsClerk, "product.product", "write", FJsonDoc{{"ids", {Product}}, {"values", {{"name", "Changed"}}}}).Status, 403);
			CHECK_EQ(On(World.AsClerk, "product.product", "unlink", FJsonDoc{{"ids", {Product}}}).Status, 403);
			CHECK_EQ(On(World.AsAdmin, "product.product", "unlink", FJsonDoc{{"ids", {Product}}}).Status, 200);

			const st_id Category = FProductWorld::Make("product.category", {{"name", "Read only for users"}});
			CHECK_EQ(On(World.AsClerk, "product.category", "read", FJsonDoc{{"ids", {Category}}, {"fields", {"name", "complete_name"}}}).Status, 200);
			CHECK_EQ(On(World.AsClerk, "product.category", "create", FJsonDoc{{"values", {{"name", "Not allowed"}}}}).Status, 403);
			CHECK_EQ(On(World.AsClerk, "product.category", "write", FJsonDoc{{"ids", {Category}}, {"values", {{"name", "Changed"}}}}).Status, 403);
			CHECK_EQ(On(World.AsClerk, "product.category", "unlink", FJsonDoc{{"ids", {Category}}}).Status, 403);
			CHECK_EQ(On(World.AsAdmin, "product.category", "write", FJsonDoc{{"ids", {Category}}, {"values", {{"name", "Changed by an administrator"}}}}).Status, 200);
			CHECK_EQ(On(World.AsAdmin, "product.category", "unlink", FJsonDoc{{"ids", {Category}}}).Status, 200);

			// A person without Inventory sees no product model at all, whichever way they ask.
			const st_id Shared = FProductWorld::Make("product.product", {{"name", "Shared lamp"}});
			CHECK_EQ(On(World.AsNobody, "product.product", "search").Status, 404);
			CHECK_EQ(On(World.AsNobody, "product.product", "read", FJsonDoc{{"ids", {Shared}}, {"fields", {"name"}}}).Status, 404);
			CHECK_EQ(On(World.AsNobody, "product.product", "create", FJsonDoc{{"values", {{"name", "Mine"}}}}).Status, 404);
			CHECK_EQ(On(World.AsNobody, "product.product", "write", FJsonDoc{{"ids", {Shared}}, {"values", {{"name", "Mine"}}}}).Status, 404);
			CHECK_EQ(On(World.AsNobody, "product.product", "unlink", FJsonDoc{{"ids", {Shared}}}).Status, 404);
			CHECK_EQ(On(World.AsNobody, "product.category", "search").Status, 404);
		});
	}

	void CompanyWallTests()
	{
		Run("stock: a product of another company alone is hidden from an Inventory user of this company", []
		{
			const FProductWorld World;
			const st_id Shared = FProductWorld::Make("product.product", {{"name", "Shared lamp"}});
			const st_id Owned = FProductWorld::Make("product.product", {{"name", "Own lamp"}, {"company_id", FValue::Ref(World.Company)}});
			const st_id Theirs = FProductWorld::Make("product.product", {{"name", "South lamp"}, {"company_id", FValue::Ref(World.South)}});
			const FRemote Seen = On(World.AsClerk, "product.product", "search", FJsonDoc::object());
			CHECK_EQ(Seen.Status, 200);
			CHECK_EQ(Seen.Body["ids"].size(), size_t(2));
			CHECK(ContainsId(Seen.Body["ids"], Shared) && ContainsId(Seen.Body["ids"], Owned) && !ContainsId(Seen.Body["ids"], Theirs));
			CHECK_EQ(On(World.AsAdmin, "product.product", "search", FJsonDoc::object()).Body.at("ids").size(), size_t(2));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Base::Search(Env["product.product"], FDomain()).Num(), 3U);
			});
		});
	}

	void AppsStockProductTestsEach()
	{
		ProductDataTests();
		ProductFieldTests();
		CategoryTreeTests();
		ArchiveTests();
		MenuAndScreenTests();
		AccessTests();
		CompanyWallTests();
	}
} // namespace

extern const FArea AppsStockProductTests;
constinit const FArea AppsStockProductTests("stock products", {}, AppsStockProductTestsEach);
