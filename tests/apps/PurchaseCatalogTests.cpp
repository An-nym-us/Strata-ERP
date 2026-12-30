// The catalogue of a purchase order: what a vendor charges on its cards, and what a number typed on one does to the lines.
#include "Harness.h"
#include "PurchaseWorld.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <string>

using namespace Strata;
using namespace PurchaseWorld;

namespace
{
	FJsonDoc CardIn(const FRemote& Said, st_id Product)
	{
		CHECK_EQ(Said.Status, 200);
		const FJsonDoc Cards = Said.Status == 200 ? FJsonDoc::parse(Said.Body.at("result").get<std::string>()) : FJsonDoc::object();
		return Cards.value(std::to_string(Product), FJsonDoc());
	}
	FRemote Put(const Server::FHeaders& Who, st_id Order, st_id Product, double Quantity)
	{
		return On(Who, "purchase.order", "call/catalog_put", FJsonDoc{{"ids", {Order}}, {"args", {Product, Quantity}}});
	}
	FRemote Cards(const Server::FHeaders& Who, st_id Order, st_id Product)
	{
		return On(Who, "purchase.order", "call/catalog_cards", FJsonDoc{{"ids", {Order}}, {"args", FJsonDoc::array({FJsonDoc::array({Product})})}});
	}

	void AppsPurchaseCatalogTestsEach()
	{
		Run("purchase catalogue: a card says what this vendor charges for one, or for as few as they sell", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 10, {{"discount", 10.0}});
			FPurchaseWorld::Charges(World.Bolt, World.Product, 1);
			FPurchaseWorld::Charges(World.Acme, World.Desk, 70, {{"min_qty", 12.0}});
			FPurchaseWorld::Charges(World.Acme, World.Desk, 80, {{"min_qty", 5.0}});
			const st_id Order = World.KeptRequest({});
			CHECK_EQ(CardIn(Cards(World.AsBuyer, Order, World.Product), World.Product).at("price"), FJsonDoc(9.0));
			CHECK_EQ(CardIn(Cards(World.AsBuyer, Order, World.Desk), World.Desk).at("price"), FJsonDoc(80.0));
			CHECK_EQ(CardIn(Put(World.AsBuyer, Order, World.Product, 2), World.Product).at("price"), FJsonDoc(9.0)); // the line has it too
			CHECK(Cards(World.AsOutsider, Order, World.Product).Status != 200);
			CHECK(Put(World.AsOutsider, Order, World.Product, 5).Status != 200);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(LinesOf(OrderIn(Env, Order)).Get("product_qty").AsFloat(), 2.0); });
		});
		Run("purchase catalogue: none of a product takes its line off a request, and keeps it with nothing asked for once the order is placed", []
		{
			const FPurchaseWorld World;
			const st_id Order = World.KeptRequest({{.Product = World.Product, .Quantity = 3, .Price = 4}});
			CHECK_EQ(Put(World.AsBuyer, Order, World.Desk, 1).Status, 200);
			CHECK_EQ(Put(World.AsBuyer, Order, World.Desk, 0).Status, 200);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(LinesOf(OrderIn(Env, Order)).Num(), 1U); });
			CHECK_EQ(Press(World.AsBuyer, "button_confirm", Order).Status, 200);
			CHECK_EQ(Put(World.AsBuyer, Order, World.Product, 0).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(LinesOf(OrderIn(Env, Order)).Num(), 1U);
				CHECK_EQ(LinesOf(OrderIn(Env, Order)).Get("product_qty").AsFloat(), 0.0);
			});
			CHECK_EQ(Press(World.AsBuyer, "button_cancel", Order).Status, 200);
			CHECK_EQ(Put(World.AsBuyer, Order, World.Product, 1).Status, 422);
		});
	}
} // namespace

extern const FArea AppsPurchaseCatalogTests;
constinit const FArea AppsPurchaseCatalogTests("purchase catalogue", {}, AppsPurchaseCatalogTestsEach);
