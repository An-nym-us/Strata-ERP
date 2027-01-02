// The trade_demo app, whole in one file: vendors with their prices, goods, orders to vendors, customers and orders of theirs in
// every state, with the transfers, packages, lots and backorders that come of them. Made once, when it is set up.
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <stock/StockMoves.h>
#include <stock/StockPackages.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;

namespace
{
	struct FSomeone
	{
		const char* Name = nullptr;
		const char* City = nullptr;
	};
	constexpr std::array<FSomeone, 8> VendorNames{{{.Name = "Alder Timber Supply", .City = "Portland"}, {.Name = "Brightline Electronics", .City = "Austin"}, {.Name = "Copper Ridge Tools", .City = "Denver"}, {.Name = "Delta Packaging", .City = "Memphis"}, {.Name = "Eastgate Office Furniture", .City = "Grand Rapids"}, {.Name = "Fairhaven Textiles", .City = "Charlotte"}, {.Name = "Granite Peak Hardware", .City = "Boise"}, {.Name = "Harbor Lighting", .City = "Seattle"}}};
	constexpr std::array<FSomeone, 8> CustomerNames{{{.Name = "Ironwood Builders", .City = "Chicago"}, {.Name = "Juniper Cafe", .City = "Portland"}, {.Name = "Kestrel Logistics", .City = "Dallas"}, {.Name = "Lakeside School District", .City = "Madison"}, {.Name = "Maple Street Books", .City = "Boston"}, {.Name = "Northwind Clinic", .City = "Denver"}, {.Name = "Orchard Hotels", .City = "Miami"}, {.Name = "Pinecrest Studio", .City = "Nashville"}}};

	struct FGoods
	{
		const char* Name = nullptr;
		double Price = 0;
	};
	// Five of each vendor, in the order of the vendors.
	constexpr std::array<FGoods, 40> GoodsNames{{{.Name = "Oak Board 2 m", .Price = 24}, {.Name = "Pine Shelf 80 cm", .Price = 14.5}, {.Name = "Birch Plywood Sheet", .Price = 38}, {.Name = "Walnut Table Top", .Price = 210}, {.Name = "Cedar Post", .Price = 19}, {.Name = "Desk Fan", .Price = 32}, {.Name = "USB Hub 7 Ports", .Price = 27.5}, {.Name = "Wireless Keyboard", .Price = 45}, {.Name = "Monitor 27 Inch", .Price = 249}, {.Name = "Extension Cord 5 m", .Price = 12}, {.Name = "Claw Hammer", .Price = 18}, {.Name = "Screwdriver Set", .Price = 29}, {.Name = "Tape Measure 8 m", .Price = 9.5}, {.Name = "Work Gloves", .Price = 7}, {.Name = "Step Ladder", .Price = 89}, {.Name = "Shipping Box Large", .Price = 2.4}, {.Name = "Shipping Box Small", .Price = 1.1}, {.Name = "Bubble Wrap Roll", .Price = 16}, {.Name = "Packing Tape", .Price = 3.2}, {.Name = "Pallet Wrap", .Price = 11}, {.Name = "Office Chair", .Price = 159}, {.Name = "Standing Desk", .Price = 429}, {.Name = "Filing Cabinet", .Price = 139}, {.Name = "Desk Lamp", .Price = 39}, {.Name = "Whiteboard 120 cm", .Price = 74}, {.Name = "Canvas Tote Bag", .Price = 8}, {.Name = "Wool Blanket", .Price = 54}, {.Name = "Cotton Towel", .Price = 9}, {.Name = "Curtain Panel", .Price = 31}, {.Name = "Seat Cushion", .Price = 17}, {.Name = "Door Hinge", .Price = 4.2}, {.Name = "Cabinet Handle", .Price = 5.6}, {.Name = "Wall Anchor Pack", .Price = 6.3}, {.Name = "Steel Bracket", .Price = 3.8}, {.Name = "Padlock", .Price = 13}, {.Name = "Ceiling Light", .Price = 68}, {.Name = "LED Bulb 9 W", .Price = 4.9}, {.Name = "Floor Lamp", .Price = 82}, {.Name = "Light Strip 3 m", .Price = 22}, {.Name = "Motion Sensor", .Price = 26}}};
	constexpr size_t GoodsOfVendor = 5;

	struct FNumbered
	{
		const char* Name = nullptr;
		const char* StoreBy = nullptr;
		double Price = 0;
	};
	constexpr std::array<FNumbered, 6> NumberedNames{{{.Name = "Wood Glue 1 L", .StoreBy = "lot", .Price = 8.9}, {.Name = "Contact Cement 500 ml", .StoreBy = "lot", .Price = 12.4}, {.Name = "Two-Part Epoxy", .StoreBy = "lot", .Price = 21}, {.Name = "Cordless Drill 18 V", .StoreBy = "serial", .Price = 149}, {.Name = "Laser Level", .StoreBy = "serial", .Price = 229}, {.Name = "Label Printer", .StoreBy = "serial", .Price = 189}}};

	constexpr TMethod<bool(FVals)> SetValues{"set_values"};

	// Makes all of it, always the same.
	class FSampleMaker
	{
	public:
		explicit FSampleMaker(const FEnv& InEnv) noexcept
			: Env(InEnv)
		{
		}

		void MakeAll()
		{
			// What the samples show is switched on.
			Env["res.config.settings"].Call(SetValues, Env.Vals({{"group_uom", true}, {"group_stock_multi_locations", true}, {"group_stock_production_lot", true}, {"group_tracking_lot", true}, {"group_stock_picking_batch", true}}));
			Vendors = People(VendorNames, 0);
			Customers = People(CustomerNames, 250000);
			MakeGoods();
			for (uint32_t Vendor = 0; Vendor < Vendors.size(); ++Vendor)
			{
				const FRecordset Order = Buy(Vendor, 18);
				for (uint32_t At = 0; At < GoodsOfVendor; ++At)
				{
					AddBought(Order, Goods.at((Vendor * GoodsOfVendor) + At), 60 + (At * 20));
				}
				Confirm(Order);
				Receive(Order, 1);
			}
			BuyInEveryState();
			BuyNumbered();
			MakeReorderingRules();
			SellInEveryState();
		}

	private:
		template <size_t Count>
		std::vector<st_id> People(const std::array<FSomeone, Count>& From, double CreditLimit) const
		{
			std::vector<st_id> Made;
			Made.reserve(Count);
			for (const FSomeone& One : From)
			{
				Made.push_back(Base::Create(Env["res.partner"], Env.Vals({{"name", One.Name}, {"city", One.City}, {"credit_limit", CreditLimit}})).Id());
			}
			return Made;
		}
		// Goods with what their vendor charges for them, every third also with a lower price for many.
		void MakeGoods()
		{
			for (uint32_t At = 0; At < GoodsNames.size(); ++At)
			{
				const FGoods& One = GoodsNames.at(At);
				const st_id Product = Base::Create(Env["product.product"], Env.Vals({{"name", One.Name}, {"default_code", Code("DEMO-", 100 + At)}, {"list_price", One.Price}, {"store_by", "quantity"}})).Id();
				Goods.push_back(Product);
				Charge(Vendors.at(At / GoodsOfVendor), Product, One.Price * 0.55, 1);
				if (At % 3 == 0)
				{
					Charge(Vendors.at(At / GoodsOfVendor), Product, One.Price * 0.5, 50);
				}
			}
		}
		void Charge(st_id Vendor, st_id Product, double Price, double From) const
		{
			Base::Create(Env["product.supplierinfo"], Env.Vals({{"partner_id", FValue::Ref(Vendor)}, {"product_id", FValue::Ref(Product)}, {"price", Price}, {"min_qty", From}, {"delay", int64_t{5}}}));
		}
		static std::string Code(const char* Before, uint32_t Number)
		{
			return std::string(Before) + std::to_string(Number);
		}
		static FDatetimeValue DaysAgo(uint32_t Days) noexcept
		{
			return FDatetimeValue::Now().AddSeconds(-86400.0 * Days);
		}

		FRecordset Buy(uint32_t Vendor, uint32_t Days) const
		{
			return Base::Create(Env["purchase.order"], Env.Vals({{"partner_id", FValue::Ref(Vendors.at(Vendor))}, {"date_order", DaysAgo(Days)}, {"partner_ref", Code("SO-", 4100 + (Vendor * 20) + Days)}}));
		}
		void AddBought(const FRecordset& Order, st_id Product, uint32_t Quantity) const
		{
			Base::Create(Env["purchase.order.line"], Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref(Product)}, {"product_qty", static_cast<double>(Quantity)}}));
		}
		static void Confirm(const FRecordset& Order)
		{
			Order.CallDynamic("button_confirm");
		}
		// One part in so many of each move; what is left goes to a backorder. At a warehouse's packing table it goes into a package.
		static void Validate(const FRecordset& Transfer, uint32_t PartOf)
		{
			for (const FRecordset&& Move : Transfer.Related("move_ids"))
			{
				if (PartOf > 1)
				{
					const double Whole = Move.Get("product_uom_qty").AsFloat();
					Base::Write(Move, Move.Env().Vals({{"quantity", std::max(1.0, static_cast<double>(static_cast<int64_t>(Whole / PartOf)))}}));
				}
			}
			const FRecordset Step = Transfer.Related("picking_type_id");
			if (Step.Id() == Step.Related("warehouse_id").Related("pack_type_id").Id())
			{
				Transfer.Call(Stock::PutInPack);
			}
			Transfer.Call(Stock::ValidateTransfer);
		}
		static void Receive(const FRecordset& Order, uint32_t PartOf)
		{
			for (const FRecordset&& Transfer : Order.Related("picking_ids"))
			{
				Validate(Transfer, PartOf);
			}
		}

		// Requests, sent ones, orders on their way, received in part or whole, and cancelled ones.
		void BuyInEveryState() const
		{
			for (uint32_t Number = 0; Number < 36; ++Number)
			{
				const uint32_t Vendor = Number % NumberAs<uint32_t>(Vendors.size());
				const FRecordset Order = Buy(Vendor, Number % 15);
				for (size_t At = 0; At <= Number % 4; ++At)
				{
					AddBought(Order, Goods.at((NumberAs<size_t>(Vendor) * GoodsOfVendor) + ((Number + At) % GoodsOfVendor)), NumberAs<uint32_t>(5 + (((NumberAs<size_t>(Number) * 7) + (At * 11)) % 60)));
				}
				const uint32_t Kind = Number % 9;
				if (Kind == 2)
				{
					Order.CallDynamic("action_mark_sent");
				}
				else if (Kind == 3 && Number > 20)
				{
					Order.CallDynamic("button_cancel");
				}
				else if (Kind > 2)
				{
					Confirm(Order);
				}
				if (Kind > 5)
				{
					Receive(Order, Kind == 6 ? 2U : 1U);
				}
			}
		}
		// Goods with a lot, or each with a number of its own, received with them.
		void BuyNumbered() const
		{
			const FRecordset Order = Buy(2, 6);
			for (uint32_t At = 0; At < NumberedNames.size(); ++At)
			{
				const FNumbered& One = NumberedNames.at(At);
				const st_id Product = Base::Create(Env["product.product"], Env.Vals({{"name", One.Name}, {"default_code", Code("DEMO-", 200 + At)}, {"list_price", One.Price}, {"store_by", One.StoreBy}})).Id();
				Charge(Vendors.at(2), Product, One.Price * 0.6, 1);
				AddBought(Order, Product, std::string_view(One.StoreBy) == "lot" ? 48U : 6U);
			}
			Confirm(Order);
			uint32_t Number = 0;
			for (const FRecordset&& Line : Order.Related("picking_ids").Mapped("move_line_ids"))
			{
				const bool bLot = Line.Related("product_id").Get("store_by").AsStr() == "lot";
				Base::Write(Line, Env.Vals({{"lot_name", Code(bLot ? "LOT-" : "SN-", 7001 + Number)}}));
				++Number;
			}
			Receive(Order, 1);
		}
		// Every third asks for more than there is.
		void MakeReorderingRules() const
		{
			for (uint32_t At = 0; At < Goods.size(); At += 2)
			{
				const bool bShort = At % 3 == 0;
				Base::Create(Env["stock.warehouse.orderpoint"], Env.Vals({{"product_id", FValue::Ref(Goods.at(At))}, {"trigger", At % 8 == 0 ? "auto" : "manual"}, {"product_min_qty", bShort ? 400.0 : 20.0}, {"product_max_qty", bShort ? 600.0 : 120.0}}));
			}
		}

		// Quotations, orders whose goods are to be picked, picked, delivered, or delivered in part.
		void SellInEveryState() const
		{
			for (size_t Number = 0; Number < 35; ++Number)
			{
				const FRecordset Order = Base::Create(Env["sale.order"], Env.Vals({{"partner_id", FValue::Ref(Customers.at(((Number * 5) + 3) % Customers.size()))}, {"date_order", DaysAgo(NumberAs<uint32_t>(Number % 25))}}));
				for (size_t At = 0; At <= Number % 4; ++At)
				{
					const size_t Which = ((Number * 17) + (At * 11)) % Goods.size();
					Base::Create(Env["sale.order.line"], Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref(Goods.at(Which))}, {"name", GoodsNames.at(Which).Name}, {"product_uom_qty", static_cast<double>(2 + ((Number + At) % 6))}, {"price", GoodsNames.at(Which).Price}}));
				}
				const size_t Kind = Number % 5;
				if (Kind != 0)
				{
					Order.CallDynamic("confirm");
				}
				if (Kind > 1)
				{
					Deliver(Order, Kind == 2 ? 1U : 4U, Kind == 4 ? 2U : 1U);
				}
			}
		}
		// A warehouse picks, packs and ships in one step or in several: whatever is ready goes on, as many steps as said, the
		// first of them with one part in so many. What was left then stays for somebody to pick.
		void Deliver(const FRecordset& Order, uint32_t Steps, uint32_t PartOf) const
		{
			for (uint32_t Step = 0; Step < Steps; ++Step)
			{
				const FRecordset Ready = Base::Search(Env["stock.picking"], FDomain{{.Field = "origin", .OperatorCode = ST_EQ, .Value = Order.Get("name")}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "assigned"}, {.Field = "backorder_id", .OperatorCode = ST_EQ, .Value = FValue()}});
				for (const FRecordset&& Transfer : Ready)
				{
					Validate(Transfer, Step == 0 ? PartOf : 1);
				}
			}
		}

		FEnv Env;
		std::vector<st_id> Vendors, Customers, Goods;
	};
} // namespace

// class Warehouse(models.Model):
//     _inherit = 'stock.warehouse'
struct FDemoWarehouse : TModel<FDemoWarehouse>
{
	STRATA_MODEL_CLASS(FDemoWarehouse)
	static constexpr auto _inherit = "stock.warehouse";

	// Nothing where there are orders to vendors already.
	STRATA_METHOD("_make_samples", MakeSamples)
	void MakeSamples_Implementation()
	{
		if (Base::SearchCount(Env()["purchase.order"], FDomain()) == 0)
		{
			const auto Silent = Env().WithContext({{"tracking_disable", true}}); // nobody is told of what is made up
			FSampleMaker(Env()).MakeAll();
		}
	}
};

STRATA_APP()
{
	App.Register<FDemoWarehouse>();
	// Once, and not from a data file, whose functions run at every upgrade: samples somebody deleted stay deleted.
	App.OnInstall([](FEnv Env)
	{ Env["stock.warehouse"].CallDynamic("_make_samples"); });
}
