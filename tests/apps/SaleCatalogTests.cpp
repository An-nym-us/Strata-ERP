// The catalogue of a sales order: what its cards say, and what a number typed on one does to the order's lines.
#include "Harness.h"
#include "SaleStockWorld.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "apps/StockChainWorld.h"
#include "sale/Sale.h"
#include "worlds/LoginWorld.h"

#include <string>

using namespace Strata;
using namespace SaleStockWorld;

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
		return On(Who, "sale.order", "call/catalog_put", FJsonDoc{{"ids", {Order}}, {"args", {Product, Quantity}}});
	}
	FRemote Cards(const Server::FHeaders& Who, st_id Order, const FJsonDoc& Products)
	{
		return On(Who, "sale.order", "call/catalog_cards", FJsonDoc{{"ids", {Order}}, {"args", FJsonDoc::array({Products})}});
	}
	st_id Drafted(const FSaleWorld& World)
	{
		st_id Order = 0;
		FSaleWorld::Keep(World.Sam, [&](FEnv& Env)
		{ Order = World.MakeOrder(Env).Id(); });
		return Order;
	}
	// The lines of an order as "Lamp 3 ", kept as they are now.
	std::string LinesIn(st_id Order)
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{
			for (const FRecordset&& Line : OrderOf(Env, Order).Related("line_ids"))
			{
				Out += std::string(Line.Related("product_id").Get("name").AsStr()) + " " + std::to_string(static_cast<int>(NumberOf(Line, "product_uom_qty"))) + " ";
			}
		});
		return Out;
	}

	void QuotationTests()
	{
		Run("sale catalogue: a number on a card makes, changes and takes away the line", []
		{
			const FSaleWorld World;
			const st_id Order = Drafted(World);
			const FJsonDoc Before = CardIn(Cards(World.AsSam, Order, {World.Product, World.Desk}), World.Product);
			CHECK_EQ(Before.at("quantity"), FJsonDoc(0.0));
			CHECK_EQ(Before.at("price"), FJsonDoc(2.5));
			CHECK_EQ(Before.at("fixed"), FJsonDoc(""));
			CHECK_EQ(LinesIn(Order), ""); // looking changes nothing
			CHECK_EQ(CardIn(Put(World.AsSam, Order, World.Product, 3), World.Product).at("quantity"), FJsonDoc(3.0));
			CHECK_EQ(LinesIn(Order), "Lamp 3 ");
			CHECK_EQ(Put(World.AsSam, Order, World.Product, 5).Status, 200);
			CHECK_EQ(LinesIn(Order), "Lamp 5 ");
			CHECK_EQ(CardIn(Put(World.AsSam, Order, World.Product, 0), World.Product).at("quantity"), FJsonDoc(0.0));
			CHECK_EQ(LinesIn(Order), "");
			CHECK_EQ(Put(World.AsSam, Order, World.Product, 0).Status, 200); // none of what is not there: nothing
			CHECK_EQ(LinesIn(Order), "");
			CHECK_EQ(Put(World.AsSam, Order, World.Product, -1).Status, 422);
		});
		Run("sale catalogue: the card says what the line costs, less its discount; of several lines it changes none", []
		{
			const FSaleWorld World;
			const st_id Order = Drafted(World);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(World.AddLine(OrderOf(Env, Order), 1), Env.Vals({{"price", 8.0}, {"discount", 25.0}}));
				Env.Commit();
			});
			CHECK_EQ(CardIn(Cards(World.AsSam, Order, {World.Product}), World.Product).at("price"), FJsonDoc(6.0));
			AsSystem([&](FEnv& Env)
			{
				World.AddLine(OrderOf(Env, Order), 2);
				Env.Commit();
			});
			const FJsonDoc Card = CardIn(Cards(World.AsSam, Order, {World.Product}), World.Product);
			CHECK_EQ(Card.at("quantity"), FJsonDoc(3.0));
			CHECK(Has(Card.at("fixed").get<std::string>(), "several lines"));
			CHECK_EQ(Put(World.AsSam, Order, World.Product, 9).Status, 422);
			CHECK_EQ(LinesIn(Order), "Lamp 1 Lamp 2 ");
		});
	}

	void ConfirmedTests()
	{
		Run("sale catalogue: on a confirmed order none asked for keeps the line and calls off its delivery; a locked or cancelled one is not changed", []
		{
			const FSaleWorld World;
			World.Receive(9);
			const st_id Order = World.Sold(4);
			CHECK_EQ(Put(World.AsSam, Order, World.Product, 6).Status, 200);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(OpenDemand(OrderOf(Env, Order)), 6.0); });
			CHECK_EQ(Put(World.AsSam, Order, World.Product, 0).Status, 200);
			CHECK_EQ(LinesIn(Order), "Lamp 0 ");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(OpenDemand(OrderOf(Env, Order)), 0.0);
				Sale::Lock(OrderOf(Env, Order));
				Env.Commit();
			});
			CHECK(Has(CardIn(Cards(World.AsSam, Order, {World.Product}), World.Product).at("fixed").get<std::string>(), "cannot be changed"));
			CHECK_EQ(Put(World.AsSam, Order, World.Product, 2).Status, 422);
			CHECK_EQ(LinesIn(Order), "Lamp 0 ");
		});
		Run("sale catalogue: who may not sell neither sees nor changes an order through it, and a product out of sight is left out", []
		{
			const FSaleWorld World;
			const st_id Order = Drafted(World);
			CHECK(Cards(World.AsNobody, Order, {World.Product}).Status != 200);
			CHECK(Put(World.AsNobody, Order, World.Product, 1).Status != 200);
			CHECK_EQ(LinesIn(Order), "");
			constexpr st_id NotThere = 999999;
			CHECK(CardIn(Cards(World.AsSam, Order, {World.Product, NotThere}), NotThere).is_null());
			CHECK(Put(World.AsSam, Order, NotThere, 1).Status != 200);
			CHECK_EQ(LinesIn(Order), "");
		});
	}

	void AppsSaleCatalogTestsEach()
	{
		QuotationTests();
		ConfirmedTests();
	}
} // namespace

extern const FArea AppsSaleCatalogTests;
constinit const FArea AppsSaleCatalogTests("sale catalogue", {}, AppsSaleCatalogTestsEach);
