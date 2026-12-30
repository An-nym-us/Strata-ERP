// What another app may say of its own products when they are ordered (apps/stock/Stock.h: _name_on_papers, _priced_as and
// _check_may_be_ordered): what lines call them, whose prices are theirs too, and which nobody orders as they are. The app here
// has products of a kind: "Lamp (red)" is of the kind "Lamp".
#include "Harness.h"
#include "PurchaseWorld.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "worlds/LoginWorld.h"

#include <purchase/Purchase.h>
#include <sale/Sale.h>

#include <string>
#include <string_view>

using namespace Strata;
using namespace PurchaseWorld;

#define LOCTEXT_NAMESPACE "ProductOrderedTests"

struct FTKindProduct : TModel<FTKindProduct>
{
	STRATA_MODEL_CLASS(FTKindProduct)
	static constexpr auto _inherit = "product.product";

	FMany2one TKindId = Many2one("t_kind_id", "product.product").String("Kind");
	FChar TColor = Char("t_color").String("Color");
	FBoolean TIsKind = Boolean("t_is_kind").String("Is a Kind");

	STRATA_METHOD("_name_on_papers", NameOnPapers)
	std::string NameOnPapers_Implementation(FSuper Super, std::string_view Called)
	{
		const std::string Name(Super(Called));
		return Get("t_color").IsNull() ? Name : Name + " (" + std::string(Get("t_color").AsStr()) + ")";
	}
	STRATA_METHOD("_priced_as", PricedAs)
	FRecordset PricedAs_Implementation(FSuper Super)
	{
		const FRecordset Before = Super();
		return Before | Related("t_kind_id");
	}
	STRATA_METHOD("_check_may_be_ordered", CheckMayBeOrdered)
	void CheckMayBeOrdered_Implementation(FSuper Super)
	{
		Super();
		if (Get("t_is_kind").AsBool())
		{
			throw FUserError(LOCTEXT("OnlyAKind", "This is only a kind of product."));
		}
	}
};

STRATA_STATIC_APP(AppTkinds, "tkinds", "1.0", "stock")
{
	App.Register<FTKindProduct>();
}

namespace
{
	// The purchase world with Sales and the app of kinds: the lamp is a kind, and Red one lamp of it.
	struct FKindWorld : FPurchaseWorld
	{
		st_id Red = 0;

		FKindWorld() noexcept(false)
		{
			std::string Why;
			if (!Install({"sale", "purchase_requisition", "tkinds"}, &Why))
			{
				throw FError("The app of kinds could not be installed: " + Why);
			}
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({Product}), Env.Vals({{"t_is_kind", true}, {"list_price", 100.0}}));
				Red = Base::Create(Env["product.product"], Env.Vals({{"name", "Lamp"}, {"list_price", 110.0}, {"t_color", "red"}, {"t_kind_id", FValue::Ref(Product)}})).Id();
				Env.Commit();
			});
		}
		FKindWorld(const FKindWorld&) = delete;
		FKindWorld& operator=(const FKindWorld&) = delete;
		FKindWorld(FKindWorld&&) = delete;
		FKindWorld& operator=(FKindWorld&&) = delete;
		~FKindWorld() = default;
	};
	FRecordset SoldLine(const FEnv& Env, const FKindWorld& World, st_id Item, const FRecordset& List)
	{
		const FRecordset Order = Base::Create(Env["sale.order"], Env.Vals({{"partner_id", FValue::Ref(World.Acme)}, {"pricelist_id", List.IsEmpty() ? FValue() : FValue::Ref(List.Id())}}));
		return Base::Create(Env["sale.order.line"], Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref(Item)}, {"product_uom_qty", 1.0}}));
	}

	void SaleTests()
	{
		Run("ordered products: a line sold calls a product what its app calls it, and a rule for its kind prices it where none is its own", []
		{
			const FKindWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset List = Base::Create(Env["product.pricelist"], Env.Vals({{"name", "Kinds"}}));
				const auto AddRule = [&](st_id Item, double Price, double From)
				{ Base::Create(Env["product.pricelist.item"], Env.Vals({{"pricelist_id", FValue::Ref(List.Id())}, {"applied_on", "0_product_variant"}, {"product_id", FValue::Ref(Item)}, {"fixed_price", Price}, {"min_quantity", From}})); };
				const FRecordset Plain = SoldLine(Env, World, World.Red, List);
				CHECK_EQ(std::string(Plain.Get("name").AsStr()), "Lamp (red)");
				CHECK_EQ(Plain.Get(Sale::Price), 110.0);
				AddRule(World.Product, 80, 1);
				CHECK_EQ(SoldLine(Env, World, World.Red, List).Get(Sale::Price), 80.0);
				AddRule(World.Red, 90, 0); // its own goes first, also before one that is for more of the kind
				CHECK_EQ(SoldLine(Env, World, World.Red, List).Get(Sale::Price), 90.0);
				CHECK_EQ(SoldLine(Env, World, World.Product, List).Get(Sale::Price), 80.0); // and is nobody else's
			});
		});
		Run("ordered products: one that nobody orders as it is is refused on a quotation, a request and an agreement when the line is saved", []
		{
			const FKindWorld World;
			FKindWorld::Keep(World.Admin, [&](FEnv& Env)
			{
				CHECK_ERROR("only a kind of product", SoldLine(Env, World, World.Product, Env["product.pricelist"].Browse({})));
				CHECK_EQ(SoldLine(Env, World, World.Red, Env["product.pricelist"].Browse({})).Num(), 1U);
				CHECK_ERROR("only a kind of product", World.Request(Env, {{.Product = World.Product, .Quantity = 1, .Price = 5}}));
				const FRecordset Agreement = Base::Create(Env["purchase.requisition"], Env.Vals({{"vendor_id", FValue::Ref(World.Acme)}}));
				CHECK_ERROR("only a kind of product", Base::Create(Env["purchase.requisition.line"], Env.Vals({{"requisition_id", FValue::Ref(Agreement.Id())}, {"product_id", FValue::Ref(World.Product)}, {"product_qty", 1.0}, {"price_unit", 5.0}})));
			});
		});
	}

	void PurchaseTests()
	{
		Run("ordered products: what a vendor charges for a kind is what each of it costs, under the vendor's name for it, and is remembered once", []
		{
			const FKindWorld World;
			FKindWorld::Charges(World.Acme, World.Product, 50, {{"product_name", "Glow"}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {});
				const FRecordset Line = Base::Create(Env["purchase.order.line"], Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref(World.Red)}, {"product_qty", 1.0}}));
				CHECK_EQ(Line.Get("price_unit").AsFloat(), 50.0);
				CHECK_EQ(std::string(Line.Get("name").AsStr()), "Glow (red)");
				Order.Call(Purchase::ConfirmOrder);
				const auto PricesOf = [&](st_id Item)
				{ return Base::Search(Env["product.supplierinfo"], FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Item)}}).Num(); };
				CHECK_EQ(PricesOf(World.Red), 0U); // the vendor is known by the kind
				CHECK_EQ(PricesOf(World.Product), 1U);
				const FRecordset Other = Base::Create(Env["purchase.order"], Env.Vals({{"partner_id", FValue::Ref(World.Bolt)}, {"company_id", FValue::Ref(World.Company)}, {"picking_type_id", FValue::Ref(World.Receipts)}}));
				const FRecordset Unpriced = Base::Create(Env["purchase.order.line"], Env.Vals({{"order_id", FValue::Ref(Other.Id())}, {"product_id", FValue::Ref(World.Red)}, {"product_qty", 1.0}, {"price_unit", 45.0}}));
				CHECK_EQ(std::string(Unpriced.Get("name").AsStr()), "Lamp (red)");
				Other.Call(Purchase::ConfirmOrder);
				CHECK_EQ(PricesOf(World.Red), 1U); // one who was not known is remembered for the product bought
			});
		});
	}

	void AppsProductOrderedTestsEach()
	{
		SaleTests();
		PurchaseTests();
	}
} // namespace

extern const FArea AppsProductOrderedTests;
constinit const FArea AppsProductOrderedTests("ordered products", {&AppTkinds}, AppsProductOrderedTestsEach);

#undef LOCTEXT_NAMESPACE
