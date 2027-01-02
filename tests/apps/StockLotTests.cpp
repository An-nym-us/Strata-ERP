// Lots and serial numbers through the stock engine: how a product is stored, what a validation asks of its lines, the
// numbers and dates lots get, which stock goes out first, whose stock is taken, and where a lot came from and went.
#include "StockEngineWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"
#include "worlds/StockWorld.h"

#include <stock/StockLots.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngineWorld;

namespace
{
	// The engine's world with a product stored by lot (Milk) and one by serial number (Phone).
	struct FLotWorld : FEngineWorld
	{
		st_id Milk = 0, Phone = 0;

		FLotWorld() noexcept(false)
		{
			AsSystem([&](FEnv& Env)
			{
				Milk = Base::Create(Env["product.product"], Env.Vals({{"name", "Milk"}, {"store_by", "lot"}})).Id();
				Phone = Base::Create(Env["product.product"], Env.Vals({{"name", "Phone"}, {"store_by", "serial"}})).Id();
				Env.Commit();
			});
		}
		FLotWorld(const FLotWorld&) = delete;
		FLotWorld& operator=(const FLotWorld&) = delete;
		FLotWorld(FLotWorld&&) = delete;
		FLotWorld& operator=(FLotWorld&&) = delete;
		~FLotWorld() = default;
		st_id MakeLot(const FEnv& Env, st_id Item, std::string_view Name) const
		{
			return Base::Create(Env["stock.lot"], Env.Vals({{"name", Name}, {"product_id", FValue::Ref(Item)}, {"company_id", FValue::Ref(Company)}})).Id();
		}
		// Brings `Quantity` in a lot onto a place (the shelf when none), done, `DaysAgo` days ago by its incoming date, and of
		// `Owner` when given. Gives the quant.
		FRecordset Bring(const FEnv& Env, st_id Item, st_id Lot, double Quantity, st_id Place = 0, int DaysAgo = 0, st_id Owner = 0) const
		{
			const FRecordset In = Env["stock.move"].Browse({MakeMove(Env, Vendors, (Place != 0) ? Place : Shelf, 0, Quantity, 0, Item)});
			In.Call(Stock::ConfirmMoves);
			Base::Write(In.Related("move_line_ids"), Env.Vals({{"lot_id", (Lot != 0) ? FValue::Ref(Lot) : FValue()}, {"owner_id", (Owner != 0) ? FValue::Ref(Owner) : FValue()}}));
			In.Call(Stock::FinishMoves, false);
			const FRecordset Quant = Base::Search(Env["stock.quant"], FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Item)}, {.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref((Place != 0) ? Place : Shelf)}, {.Field = "lot_id", .OperatorCode = ST_EQ, .Value = (Lot != 0) ? FValue::Ref(Lot) : FValue()}, {.Field = "owner_id", .OperatorCode = ST_EQ, .Value = (Owner != 0) ? FValue::Ref(Owner) : FValue()}});
			Base::Write(Quant, Env.Vals({{"in_date", FValue(Now().AddDays(-DaysAgo))}}));
			return Quant;
		}
		// A confirmed delivery of `Quantity` from the shelf, reserved as far as there is stock.
		FRecordset Deliver(const FEnv& Env, st_id Item, double Quantity) const
		{
			const FRecordset Out = Env["stock.move"].Browse({MakeMove(Env, Shelf, Customers, 0, Quantity, 0, Item)});
			Out.Call(Stock::ConfirmMoves);
			return Out;
		}
	};

	// What the move's lines take, by the name of what `Link` leads to: "A:2 B:1".
	std::string Taken(const FRecordset& Move, std::string_view Link)
	{
		std::vector<std::string> Parts;
		for (const FRecordset&& Line : Move.Related("move_line_ids"))
		{
			const FRecordset From = Line.Related(Link);
			Parts.push_back((From.IsEmpty() ? std::string("none") : std::string(From.Get("name").AsStr())) + ":" + std::to_string(static_cast<int>(Line.Get("quantity_product_uom").AsFloat())));
		}
		std::ranges::stable_sort(Parts);
		std::string All;
		for (const std::string& Part : Parts)
		{
			All += (All.empty() ? "" : " ") + Part;
		}
		return All;
	}
	double OnHandOf(const FEnv& Env, std::string_view Field, st_id Id)
	{
		double Sum = 0;
		for (const FRecordset&& Quant : Base::Search(Env["stock.quant"], FDomain{{.Field = Field, .OperatorCode = ST_EQ, .Value = FValue::Ref(Id)}}))
		{
			Sum += Quant.Get("quantity").AsFloat();
		}
		return Sum;
	}
	std::string DayOf(const FRecordset& One, std::string_view Field)
	{
		return One.Get(Field).IsNull() ? std::string("none") : One.Get(Field).AsDatetime().ToString().substr(0, 10);
	}

	void StoringTests()
	{
		Run("stock lots: a product not counted moves without stock, and is always all there", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Screws = Base::Create(Env["product.product"], Env.Vals({{"name", "Screws"}, {"store_by", "untracked"}})).Id();
				const FRecordset Out = World.Deliver(Env, Screws, 7);
				CHECK_EQ(StateOf(Out), "assigned");
				CHECK_EQ(Out.Related("move_line_ids").Get("quantity_held").AsFloat(), 0.0);
				Out.Call(Stock::FinishMoves, false);
				CHECK_EQ(StateOf(Out), "done");
				CHECK(Base::Search(Env["stock.quant"], FDomain{{"product_id", ST_EQ, FValue::Ref(Screws)}}).IsEmpty());
				// After others, it moves what they brought.
				const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Output, 0, 5, 0, Screws)});
				const FRecordset On = Env["stock.move"].Browse({World.MakeMove(Env, World.Output, World.Shelf, 0, 5, 0, Screws)});
				Base::Write(On, Env.Vals({{"procure_method", "make_to_order"}, {"move_orig_ids", FValue::Ids(std::vector<st_id>{In.Id()})}}));
				On.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(On), "waiting");
				In.Call(Stock::FinishMoves, false);
				CHECK_EQ(StateOf(On), "assigned");
			});
		});

		Run("stock lots: how a product is stored stays while there is some, or work under way, and once moved it stays counted", []
		{
			const FLotWorld World;
			World.Receive(2);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Lamp = Env["product.product"].Browse({World.Product});
				const FRecordset Milk = Env["product.product"].Browse({World.Milk});
				CHECK_ERROR("How Lamp is stored cannot be changed", Base::Write(Lamp, Env.Vals({{"store_by", "lot"}})));
				CHECK_EQ(std::string(Lamp.Get("store_by").AsStr()), "quantity");
				World.Deliver(Env, World.Product, 2).Call(Stock::FinishMoves, false);
				Base::Write(Lamp, Env.Vals({{"store_by", "lot"}})); // nothing left, nothing under way
				CHECK_ERROR("How Lamp is stored cannot be changed", Base::Write(Lamp, Env.Vals({{"store_by", "untracked"}})));
				CHECK_ERROR("How Lamp is stored cannot be changed", Base::Write(Lamp, Env.Vals({{"type", "service"}})));
				Base::Write(Milk, Env.Vals({{"use_expiration_date", true}}));
				Base::Write(Milk, Env.Vals({{"store_by", "quantity"}}));
				CHECK(!Milk.Get("use_expiration_date").AsBool());
			});
		});
	}

	void ValidationTests()
	{
		Run("stock lots: a validation asks a lot of every line, finds it by its name or makes it", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto Received = [&](st_id Operation)
				{
					const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, Operation, 4, 0, World.Milk)});
					In.Call(Stock::ConfirmMoves);
					return In;
				};
				const FRecordset First = Received(World.Receipts);
				CHECK_ERROR("is needed for:\nMilk", First.Call(Stock::FinishMoves, false));
				Base::Write(First.Related("move_line_ids"), Env.Vals({{"lot_name", " M1 "}}));
				First.Call(Stock::FinishMoves, false);
				const FRecordset Lot = First.Related("move_line_ids").Related("lot_id");
				CHECK_EQ(std::string(Lot.Get("name").AsStr()), "M1");
				CHECK_EQ(Lot.Related("company_id").Id(), World.Company);
				CHECK_EQ(Lot.Get("product_qty").AsFloat(), 4.0);
				const FRecordset Second = Received(World.Receipts); // the same name: the same lot
				Base::Write(Second.Related("move_line_ids"), Env.Vals({{"lot_name", "M1"}}));
				Second.Call(Stock::FinishMoves, false);
				CHECK_EQ(Second.Related("move_line_ids").Related("lot_id").Id(), Lot.Id());
				CHECK_EQ(OnHandOf(Env, "lot_id", Lot.Id()), 8.0);
				// An operation that makes no lots takes one that is there, and refuses a name that is not.
				Base::Write(Env["stock.picking.type"].Browse({World.Receipts}), Env.Vals({{"use_create_lots", false}}));
				const FRecordset Third = Received(World.Receipts);
				Base::Write(Third.Related("move_line_ids"), Env.Vals({{"lot_name", "M2"}}));
				CHECK_ERROR("is needed for:\nMilk", Third.Call(Stock::FinishMoves, false));
				CHECK(Base::Search(Env["stock.lot"], FDomain{{"name", ST_EQ, "M2"}}).IsEmpty());
				// One that neither makes nor uses lots asks for none.
				Base::Write(Env["stock.picking.type"].Browse({World.Receipts}), Env.Vals({{"use_existing_lots", false}}));
				Base::Write(Third.Related("move_line_ids"), Env.Vals({{"lot_name", FValue()}}));
				Third.Call(Stock::FinishMoves, false);
				CHECK_EQ(StateOf(Third), "done");
			});
		});

		Run("stock lots: a lot of another product is refused on a line and on a move", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FValue PhoneLot = FValue::Ref(World.MakeLot(Env, World.Phone, "P1"));
				const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, 0, 1, 0, World.Milk)});
				Base::Write(In, Env.Vals({{"restrict_lot_ids", FValue::Ids(std::vector<st_id>{PhoneLot.AsInt()})}}));
				CHECK_ERROR("is of another product", In.Call(Stock::ConfirmMoves));
				Base::Write(In, Env.Vals({{"restrict_lot_ids", FValue::Ids(std::vector<st_id>{})}}));
				In.Call(Stock::ConfirmMoves);
				CHECK_ERROR("is of another product", Base::Write(In.Related("move_line_ids"), Env.Vals({{"lot_id", PhoneLot}})));
			});
		});

		Run("stock lots: a lot of one company's own product is that company's, not another's and not everybody's", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id South = Base::Create(Env["res.company"], Env.Vals({{"name", "South"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				const st_id Own = Base::Create(Env["product.product"], Env.Vals({{"name", "Theirs"}, {"store_by", "lot"}, {"company_id", FValue::Ref(South)}})).Id();
				const auto Make = [&](st_id Item, const FValue& Of)
				{ return Base::Create(Env["stock.lot"], Env.Vals({{"name", "L"}, {"product_id", FValue::Ref(Item)}, {"company_id", Of}})); };
				CHECK_ERROR("company inconsistencies", Env.Atomic([&]
				{ Make(Own, FValue::Ref(World.Company)); }));
				CHECK_ERROR("company inconsistencies", Env.Atomic([&]
				{ Make(Own, FValue()); }));
				const FRecordset Lot = Make(Own, FValue::Ref(South));
				CHECK_ERROR("company inconsistencies", Env.Atomic([&]
				{ Base::Write(Lot, Env.Vals({{"company_id", FValue()}})); }));
				CHECK_EQ(Make(World.Milk, FValue::Ref(South)).Num(), size_t(1)); // a product of every company's
			});
		});
		Run("stock lots: a serial is one piece on a line of its own, and never in stock twice", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Serial = World.MakeLot(Env, World.Phone, "P1");
				const FRecordset Two = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, 0, 2, 0, World.Phone)});
				Two.Call(Stock::ConfirmMoves);
				CHECK_EQ(Two.Related("move_line_ids").Num(), 2U); // a line for each piece
				Base::Write(Two.Related("move_line_ids"), Env.Vals({{"lot_id", FValue::Ref(Serial)}}));
				CHECK_ERROR("cannot be in stock twice. These are in stock already:\nP1", Two.Call(Stock::FinishMoves, false));
			});
			AsSystem([&](FEnv& Env)
			{
				const st_id Serial = World.MakeLot(Env, World.Phone, "P2");
				World.Bring(Env, World.Phone, Serial, 1);
				CHECK_ERROR("cannot be in stock twice", World.Bring(Env, World.Phone, Serial, 1, World.Output));
			});
			AsSystem([&](FEnv& Env)
			{
				const st_id Serial = World.MakeLot(Env, World.Phone, "P3");
				const FRecordset One = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, 0, 1, 0, World.Phone)});
				One.Call(Stock::ConfirmMoves);
				Base::Write(One.Related("move_line_ids"), Env.Vals({{"lot_id", FValue::Ref(Serial)}, {"quantity", 2.0}}));
				CHECK_ERROR("Each serial number is one piece", One.Call(Stock::FinishMoves, false));
			});
			AsSystem([&](FEnv& Env)
			{
				// Sold and sent back, moved from shelf to shelf: one place at a time.
				const st_id Serial = World.MakeLot(Env, World.Phone, "P4");
				World.Bring(Env, World.Phone, Serial, 1);
				const FRecordset Out = World.Deliver(Env, World.Phone, 1);
				CHECK_EQ(Taken(Out, "lot_id"), "P4:1");
				Out.Call(Stock::FinishMoves, false);
				World.Bring(Env, World.Phone, Serial, 1, World.Output);
				CHECK_EQ(OnHandOf(Env, "lot_id", Serial), 1.0);
			});
		});

		Run("stock lots: two who bring the same serial in at once: one does, the other is refused", []
		{
			const FLotWorld World;
			st_id Mine = 0;
			st_id Theirs = 0;
			st_id Serial = 0;
			AsSystem([&](FEnv& Env)
			{
				Serial = World.MakeLot(Env, World.Phone, "P1");
				const auto Bringing = [&](st_id Place)
				{
					const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, Place, 0, 1, 0, World.Phone)});
					In.Call(Stock::ConfirmMoves);
					Base::Write(In.Related("move_line_ids"), Env.Vals({{"lot_id", FValue::Ref(Serial)}}));
					return In.Id();
				};
				Mine = Bringing(World.Shelf);
				Theirs = Bringing(World.Output); // another place, so another quant: only the serial is common to both
				Env.Commit();
			});
			CHECK(Has(AtOnce(FinishOne(Mine), FinishOne(Theirs)), "cannot be in stock twice"));
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(OnHandOf(Env, "lot_id", Serial), 1.0); });
		});
	}

	void NumberTests()
	{
		Run("stock lots: many serials are numbered at once, by the product's format or from a first number", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({World.Phone}), Env.Vals({{"serial_prefix_format", "PH-"}}));
				World.MakeLot(Env, World.Phone, "PH-0000002"); // typed by hand before: passed over
				const auto Numbers = [&](const FRecordset& Move)
				{
					std::string All;
					for (const FRecordset&& Line : Move.Related("move_line_ids").Sorted([](const FRecordset& Each)
					{ return Each.Id(); }))
					{
						All += std::string(Line.Get("lot_name").AsStr()) + " ";
					}
					return All;
				};
				const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 3, 0, World.Phone)});
				In.Call(Stock::ConfirmMoves);
				In.Call(Stock::NumberLines);
				CHECK_EQ(Numbers(In), "PH-0000001 PH-0000003 PH-0000004 ");
				In.Call(Stock::NumberLines); // those numbered keep their numbers
				CHECK_EQ(Numbers(In), "PH-0000001 PH-0000003 PH-0000004 ");
				In.Call(Stock::FinishMoves, false);
				CHECK_EQ(OnHandOf(Env, "product_id", World.Phone), 3.0);

				const FRecordset From = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 3, 0, World.Phone)});
				Base::Write(From, Env.Vals({{"first_number", "A98/x"}}));
				From.Call(Stock::ConfirmMoves);
				From.Call(Stock::NumberLines);
				CHECK_EQ(Numbers(From), "A98/x A99/x A100/x ");
				// One line of three pieces, made by hand, becomes three.
				const FRecordset Whole = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, 0, 3, 0, World.Phone)});
				FEngineWorld::MakeLine(Env, Whole, World.Vendors, 3);
				Whole.Call(Stock::NumberLines);
				CHECK_EQ(Whole.Related("move_line_ids").Num(), 3U);
				CHECK_EQ(Whole.Related("move_line_ids").Filtered([](const FRecordset& Line)
				{ return Detail::IsExactly(Line.Get("quantity").AsFloat(), 1.0); })
				             .Num(),
				         3U);
				// Counted up again from the same number, those on the lines already are not given twice, nor those in stock.
				Base::Write(From.Related("move_line_ids").Browse({From.Related("move_line_ids").Ids().back()}), Env.Vals({{"lot_name", FValue()}}));
				From.Call(Stock::NumberLines);
				CHECK_EQ(Numbers(From), "A98/x A99/x A100/x ");
				const FRecordset Again = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 2, 0, World.Phone)});
				Base::Write(Again, Env.Vals({{"first_number", "PH-0000003"}})); // it and the next came in above
				Again.Call(Stock::ConfirmMoves);
				Again.Call(Stock::NumberLines);
				CHECK_EQ(Numbers(Again), "PH-0000005 PH-0000006 ");
				Base::Write(From, Env.Vals({{"first_number", "none"}}));
				Base::Write(From.Related("move_line_ids"), Env.Vals({{"lot_name", FValue()}}));
				CHECK_ERROR("has no digits to count up from", From.Call(Stock::NumberLines));
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK_ERROR("it can be year", Base::Write(Env["product.product"].Browse({World.Phone}), Env.Vals({{"serial_prefix_format", "%(moon)s"}})));
			});
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.picking.type"].Browse({World.Receipts}), Env.Vals({{"use_create_lots", false}}));
				const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 1, 0, World.Phone)});
				In.Call(Stock::ConfirmMoves);
				CHECK_ERROR("makes no lots", In.Call(Stock::NumberLines));
			});
		});
	}

	void NumberDateTests()
	{
		Run("stock lots: a line cut into single pieces to be numbered keeps the expiration date typed on it for each", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({World.Phone}), Env.Vals({{"use_expiration_date", true}, {"expiration_time", 10}}));
				const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 2.5, 0, World.Phone)});
				const FValue Typed = FValue(Now().AddDays(400));
				Base::Write(FEngineWorld::MakeLine(Env, In, World.Vendors, 2.5), Env.Vals({{"expiration_date", Typed}}));
				In.Call(Stock::NumberLines);
				const FRecordset Lines = In.Related("move_line_ids");
				CHECK_EQ(Lines.Num(), 3U); // two pieces, and the half that is refused later
				for (const FRecordset&& Line : Lines)
				{
					CHECK_EQ(DayOf(Line, "expiration_date"), Typed.AsDatetime().ToString().substr(0, 10));
				}
			});
		});
	}

	void AskedForTests()
	{
		Run("stock lots: a line says whether its product has numbers and dates, and a date typed for goods without any is not kept", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto MakesLotOf = [&](st_id Product, std::string_view Name)
				{
					const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 1, 0, Product)});
					const FRecordset Line = Env["stock.move.line"].Browse({FEngineWorld::MakeLine(Env, In, World.Vendors, 1).Id()});
					Base::Write(Line, Env.Vals({{"lot_name", FValue(Name)}, {"expiration_date", FValue(Now().AddDays(400))}}));
					In.Call(Stock::FinishMoves, false);
					return Line;
				};
				const FRecordset Undated = MakesLotOf(World.Milk, "U1");
				CHECK(Undated.Get("has_lots").AsBool());
				CHECK(!Undated.Get("use_expiration_date").AsBool());
				CHECK(Undated.Related("lot_id").Get("expiration_date").IsNull());
				Base::Write(Env["product.product"].Browse({World.Milk}), Env.Vals({{"use_expiration_date", true}}));
				const FRecordset Dated = MakesLotOf(World.Milk, "D1");
				CHECK(Dated.Get("use_expiration_date").AsBool());
				CHECK(!Dated.Related("lot_id").Get("expiration_date").IsNull());
				const FRecordset Plain = Env["product.product"].Browse({World.Product});
				CHECK(!Plain.Get("has_lots").AsBool());
			});
		});
	}

	void DateTests()
	{
		Run("stock lots: a lot gets its dates from its product, they move with its expiration date, and a used lot keeps its product", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto InDays = [](int Days)
				{ return Now().AddDays(Days).ToString().substr(0, 10); };
				Base::Write(Env["product.product"].Browse({World.Milk}), Env.Vals({{"use_expiration_date", true}, {"expiration_time", 30}, {"use_time", 10}, {"removal_time", 5}, {"alert_time", 7}}));
				const FRecordset Lot = Env["stock.lot"].Browse({World.MakeLot(Env, World.Milk, "M1")});
				CHECK_EQ(DayOf(Lot, "expiration_date") + DayOf(Lot, "use_date") + DayOf(Lot, "removal_date") + DayOf(Lot, "alert_date"), InDays(30) + InDays(20) + InDays(25) + InDays(23));
				const FRecordset Quant = World.Bring(Env, World.Milk, Lot.Id(), 2);
				CHECK_EQ(DayOf(Quant, "removal_date"), InDays(25));
				Base::Write(Lot, Env.Vals({{"expiration_date", FValue(Lot.Get("expiration_date").AsDatetime().AddDays(4))}}));
				CHECK_EQ(DayOf(Lot, "use_date") + DayOf(Lot, "removal_date") + DayOf(Lot, "alert_date"), InDays(24) + InDays(29) + InDays(27));
				CHECK_EQ(DayOf(Quant, "removal_date"), InDays(29)); // kept beside the stock
				Base::Write(Lot, Env.Vals({{"expiration_date", FValue()}}));
				CHECK_EQ(DayOf(Lot, "removal_date") + DayOf(Quant, "removal_date"), "nonenone");
				CHECK_ERROR("keeps its product and its company", Base::Write(Lot, Env.Vals({{"product_id", FValue::Ref(World.Phone)}})));
				const FRecordset Unused = Env["stock.lot"].Browse({World.MakeLot(Env, World.Milk, "M2")});
				Base::Write(Unused, Env.Vals({{"product_id", FValue::Ref(World.Phone)}}));
				CHECK_EQ(Unused.Related("product_id").Id(), World.Phone);
			});
		});

		Run("stock lots: the daily job tells the person responsible of a lot on hand whose alert date came, once", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({World.Milk}), Env.Vals({{"responsible_id", FValue::Ref(World.Sal)}}));
				const auto MakeDue = [&](std::string_view Name, int Days)
				{
					const FRecordset Lot = Env["stock.lot"].Browse({World.MakeLot(Env, World.Milk, Name)});
					Base::Write(Lot, Env.Vals({{"alert_date", FValue(Now().AddDays(Days))}}));
					return Lot;
				};
				const FRecordset Due = MakeDue("Due", -1);
				const FRecordset Later = MakeDue("Later", 1);
				const FRecordset Gone = MakeDue("Gone", -1);
				World.Bring(Env, World.Milk, Due.Id(), 1);
				World.Bring(Env, World.Milk, Later.Id(), 1);
				const auto Told = [&](const FRecordset& Lot)
				{ return Base::Search(Env["stock.lot.activity"], FDomain{{.Field = "res_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Lot.Id())}, {.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Sal)}}).Num(); };
				Env["stock.lot"].Call(Stock::AlertExpiry);
				Env["stock.lot"].Call(Stock::AlertExpiry);
				CHECK_EQ(Told(Due), 1U);
				CHECK_EQ(Told(Later) + Told(Gone), 0U);                                  // not yet, and none on hand
				Base::Write(Due, Env.Vals({{"alert_date", FValue(Now().AddDays(-2))}})); // another date is told of again
				Env["stock.lot"].Call(Stock::AlertExpiry);
				CHECK_EQ(Told(Due), 2U);
			});
		});
	}

	void RemovalTests()
	{
		Run("stock lots: which stock goes first is the category's strategy, else the nearest place's above, else first in first out", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id A = World.MakeLot(Env, World.Milk, "A");
				const st_id B = World.MakeLot(Env, World.Milk, "B");
				const st_id C = World.MakeLot(Env, World.Milk, "C");
				Base::Write(Env["stock.lot"].Browse({C}), Env.Vals({{"removal_date", FValue(Now().AddDays(9))}}));
				Base::Write(Env["stock.lot"].Browse({B}), Env.Vals({{"removal_date", FValue(Now().AddDays(20))}}));
				World.Bring(Env, World.Milk, A, 1, 0, 3); // the oldest, without a date
				World.Bring(Env, World.Milk, B, 1, 0, 1); // the newest
				World.Bring(Env, World.Milk, C, 1, 0, 2);
				const auto First = [&]
				{
					const FRecordset Out = World.Deliver(Env, World.Milk, 1);
					const std::string Took = Taken(Out, "lot_id");
					Out.Call(Stock::CancelMoves);
					return Took;
				};
				const auto Force = [&](const FRecordset& Where, const char* Strategy)
				{ Base::Write(Where, Env.Vals({{"removal_strategy_id", Strategy ? FValue::Ref(Env.Ref(Strategy).Id()) : FValue()}})); };
				const FRecordset Shelf = Env["stock.location"].Browse({World.Shelf});
				const FRecordset Above = Shelf.Related("location_id");
				const FRecordset Category = Env["product.product"].Browse({World.Milk}).Related("categ_id");
				CHECK_EQ(First(), "A:1");
				Force(Above, "stock.removal_lifo");
				CHECK_EQ(First(), "B:1");
				Force(Shelf, "stock.removal_fefo");
				CHECK_EQ(First(), "C:1"); // the earliest date; without one last
				Force(Category, "stock.removal_fifo");
				CHECK_EQ(First(), "A:1");
				Force(Category, "stock.removal_fefo");
				CHECK_EQ(Taken(World.Deliver(Env, World.Milk, 3), "lot_id"), "A:1 B:1 C:1");
			});
		});

		Run("stock lots: the closest place goes first, and the fewest packages are opened", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Shelf = Env["stock.location"].Browse({World.Shelf});
				const st_id Far = World.MakePlace(Env, "Row 2");
				const st_id Near = World.MakePlace(Env, "Row 1");
				World.Bring(Env, World.Product, 0, 2, Far, 5);
				World.Bring(Env, World.Product, 0, 2, Near, 1);
				Base::Write(Shelf, Env.Vals({{"removal_strategy_id", FValue::Ref(Env.Ref("stock.removal_closest").Id())}}));
				CHECK_EQ(Taken(World.Deliver(Env, World.Product, 3), "location_id"), "Row 1:2 Row 2:1");

				const auto InBox = [&](const char* Name, double Quantity)
				{
					const FValue Box = FValue::Ref(Base::Create(Env["stock.package"], Env.Vals({{"name", Name}, {"company_id", FValue::Ref(World.Company)}})).Id());
					const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, 0, Quantity, 0, World.Desk)});
					In.Call(Stock::ConfirmMoves);
					Base::Write(In.Related("move_line_ids"), Env.Vals({{"result_package_id", Box}}));
					In.Call(Stock::FinishMoves, false);
				};
				InBox("Two", 2);
				InBox("Six", 6);
				InBox("Three", 3);
				InBox("Ten", 10);
				World.Bring(Env, World.Desk, 0, 4);
				Base::Write(Shelf, Env.Vals({{"removal_strategy_id", FValue::Ref(Env.Ref("stock.removal_least_packages").Id())}}));
				const auto Opened = [&](double Quantity)
				{
					const FRecordset Out = World.Deliver(Env, World.Desk, Quantity);
					const std::string Took = Taken(Out, "package_id");
					Out.Call(Stock::CancelMoves);
					return Took;
				};
				CHECK_EQ(Opened(3), "Three:3");                            // the smallest that holds enough
				CHECK_EQ(Opened(12), "Ten:10 Two:2");                      // two packages, nothing left over
				CHECK_EQ(Opened(23), "Six:6 Ten:10 Three:3 Two:2 none:2"); // loose stock last
				CHECK_EQ(Opened(1), "none:1");                             // no package is opened for what lies there loose (889)
				CHECK_EQ(Opened(14), "Ten:10 none:4");
				CHECK_EQ(Opened(5), "Six:5"); // four loose ones are not enough
			});
		});

		Run("stock lots: stock past its removal date is passed over, unless its lot is asked for or it goes to a vendor", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Old = World.MakeLot(Env, World.Milk, "Old");
				Base::Write(Env["stock.lot"].Browse({Old}), Env.Vals({{"removal_date", FValue(Now().AddDays(-1))}}));
				World.Bring(Env, World.Milk, Old, 3);
				const FRecordset Out = World.Deliver(Env, World.Milk, 1);
				CHECK_EQ(StateOf(Out), "confirmed");
				Base::Write(Out, Env.Vals({{"restrict_lot_ids", FValue::Ids(std::vector<st_id>{Old})}}));
				Out.Call(Stock::ReserveMoves);
				CHECK_EQ(StateOf(Out), "assigned");
				const FRecordset Back = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Vendors, 0, 1, 0, World.Milk)});
				Back.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(Back), "assigned");
			});
		});

		Run("stock lots: of moves that reserve in one step only those that may take stock past its removal date do", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Old = World.MakeLot(Env, World.Milk, "Old");
				const st_id Fresh = World.MakeLot(Env, World.Milk, "Fresh");
				Base::Write(Env["stock.lot"].Browse({Old}), Env.Vals({{"removal_date", FValue(Now().AddDays(-1))}}));
				World.Bring(Env, World.Milk, Old, 3);
				World.Bring(Env, World.Milk, Fresh, 2);
				const FRecordset Moves = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 3, 0, World.Milk), World.MakeMove(Env, World.Shelf, World.Vendors, 0, 2, 0, World.Milk)});
				Moves.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(Moves[0]), "partially_available");
				CHECK_EQ(Taken(Moves[0], "lot_id"), "Fresh:2");
				CHECK_EQ(Taken(Moves[1], "lot_id"), "Old:2");
			});
		});

		Run("stock lots: a move takes only the lots it asks for, from stock and from a customer; its rest asks for those left", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				const std::vector<st_id> Serials{World.MakeLot(Env, World.Phone, "P1"), World.MakeLot(Env, World.Phone, "P2"), World.MakeLot(Env, World.Phone, "P3")};
				for (const st_id Serial : Serials)
				{
					World.Bring(Env, World.Phone, Serial, 1);
				}
				const auto Asking = [&](st_id From, st_id To, const std::vector<st_id>& Lots, double Quantity)
				{
					const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, From, To, World.Deliveries, Quantity, 0, World.Phone)});
					Base::Write(Move, Env.Vals({{"restrict_lot_ids", FValue::Ids(Lots)}}));
					return Move;
				};
				CHECK_ERROR("asks for more pieces than it names", Asking(World.Shelf, World.Customers, {Serials.at(0)}, 2).Call(Stock::ConfirmMoves));
				const FRecordset Out = Asking(World.Shelf, World.Customers, {Serials.at(1), Serials.at(2)}, 2);
				Out.Call(Stock::ConfirmMoves);
				CHECK_EQ(Taken(Out, "lot_id"), "P2:1 P3:1");
				Out.Call(Stock::FinishMoves, false);
				const FRecordset Back = Asking(World.Customers, World.Shelf, {Serials.at(1), Serials.at(2)}, 2);
				Back.Call(Stock::ConfirmMoves);
				CHECK_EQ(Taken(Back, "lot_id"), "P2:1 P3:1");
				Base::Write(Back.Related("move_line_ids").Filtered([](const FRecordset& Line)
				{ return Line.Related("lot_id").Get("name").AsStr() == "P2"; }),
				            Env.Vals({{"picked", true}}));
				Back.Call(Stock::FinishMoves, false);
				const FRecordset Rest = Base::Search(Env["stock.move"], FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Customers)}, {.Field = "state", .OperatorCode = ST_NE, .Value = "done"}});
				CHECK_EQ(Taken(Rest, "lot_id"), "P3:1");
			});
		});

		Run("stock lots: stock moved inside the company keeps the day it came in", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				const std::string Day = Now().AddDays(-8).ToString().substr(0, 10);
				World.Bring(Env, World.Product, 0, 2, 0, 8);
				const st_id Bin = World.MakePlace(Env, "Bin");
				const auto MoveOne = [&]
				{ Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, Bin, 0, 1)}).Call(Stock::ConfirmMoves); };
				MoveOne();
				Base::Search(Env["stock.move"], FDomain{{.Field = "location_dest_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Bin)}}).Call(Stock::FinishMoves, false);
				const FRecordset InBin = Base::Search(Env["stock.quant"], FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Bin)}});
				CHECK_EQ(DayOf(InBin, "in_date"), Day);
				World.Bring(Env, World.Desk, 0, 1, Bin, 1);
				Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, Bin, 0, 1)}).Call(Stock::FinishMoves, false);
				CHECK_EQ(DayOf(InBin, "in_date"), Day); // as old as the oldest of it
				Env["stock.move"].Browse({World.MakeMove(Env, Bin, World.Customers, 0, 2)}).Call(Stock::FinishMoves, false);
				Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, Bin, 0, 1)}).Call(Stock::FinishMoves, false);
				CHECK_EQ(DayOf(InBin, "in_date"), Now().ToString().substr(0, 10)); // empty in between
			});
		});

		Run("stock lots: two who reserve the last serials at once get one each, and never the same", []
		{
			const FLotWorld World;
			st_id Mine = 0;
			st_id Theirs = 0;
			AsSystem([&](FEnv& Env)
			{
				for (const char* Name : {"P1", "P2"})
				{
					World.Bring(Env, World.Phone, World.MakeLot(Env, World.Phone, Name), 1);
				}
				Mine = World.MakeMove(Env, World.Shelf, World.Customers, 0, 1, 0, World.Phone);
				Theirs = World.MakeMove(Env, World.Shelf, World.Customers, 0, 1, 0, World.Phone);
				Env.Commit();
			});
			CHECK_EQ(AtOnce(StepOn(Stock::ConfirmMoves, Mine), StepOn(Stock::ConfirmMoves, Theirs), false), ""); // nobody waits: there is another
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Taken(Env["stock.move"].Browse({Mine}), "lot_id"), "P1:1");
				CHECK_EQ(Taken(Env["stock.move"].Browse({Theirs}), "lot_id"), "P2:1");
			});
		});
	}

	// Where an owner is said: a view and a word of it.
	struct FOwnerSaid
	{
		const char* Model;
		const char* Kind;
		const char* Word;
	};
	constexpr std::array<FOwnerSaid, 5> OwnersSaid{{
		{.Model = "stock.picking", .Kind = "form", .Word = "\"owner_id\""},
		{.Model = "stock.quant", .Kind = "list", .Word = "\"owner_id\""},
		{.Model = "stock.quant", .Kind = "search", .Word = "Owned by Others"},
		{.Model = "stock.scrap", .Kind = "form", .Word = "\"owner_id\""},
		{.Model = "res.partner", .Kind = "form", .Word = "consignment_vendor"},
	}};

	void OwnerSwitchTests()
	{
		Run("stock owners: with Consignment on a clerk says and sees whose goods these are, and it stays on while any of them lie here", []
		{
			const FLotWorld World;
			const auto Switch = [&](bool bOn)
			{ return On(World.AsAdmin, "res.config.settings", "call/set_values", FJsonDoc{{"args", FJsonDoc::array({FJsonDoc{{"group_stock_tracking_owner", bOn}}})}}); };
			const auto SaysOwners = [&]
			{
				std::string Told;
				for (const auto& [Model, Kind, Word] : OwnersSaid)
				{
					Told += Has(FLocationWorld::Screen(World.AsClerk, Model, Kind), Word) ? "1" : "0";
				}
				return Told + (Has(AskAs(World.AsClerk, "GET", "/api/menus").Body.dump(), "Consignment Used") ? "1" : "0");
			};
			CHECK_EQ(SaysOwners(), "000000");
			CHECK_EQ(Switch(true).Status, 200);
			CHECK_EQ(SaysOwners(), "111111");
			CHECK_EQ(Switch(false).Status, 200); // nothing of anybody else is here
			CHECK_EQ(SaysOwners(), "000000");

			st_id Keeper = 0;
			AsSystem([&](FEnv& Env)
			{
				Keeper = Base::Create(Env["res.partner"], Env.Vals({{"name", "Keeper"}})).Id();
				World.Bring(Env, World.Product, 0, 2, 0, 0, Keeper);
				Env.Commit();
			});
			const auto Upgrade = []
			{
				AsSystem([&](FEnv& Env)
				{
					Env["stock.quant"].CallDynamic("_show_owners_in_use");
					Env.Commit();
				});
			};
			Upgrade();
			CHECK_EQ(SaysOwners(), "111111"); // the version before showed them without a switch
			const auto Refuses = [&]
			{
				const FRemote Answer = Switch(false);
				return Answer.Status == 422 && Has(Answer.Body.dump(), "Consignment cannot be switched off");
			};
			CHECK(Refuses());
			CHECK_EQ(SaysOwners(), "111111");
			const auto Send = [&](st_id From, st_id To)
			{
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, From, To, 0, 2)});
					Base::Write(Move, Env.Vals({{"restrict_partner_id", FValue::Ref(Keeper)}}));
					Move.Call(Stock::ConfirmMoves);
					Move.Call(Stock::FinishMoves, false);
					Env.Commit();
				});
			};
			st_id Lorry = 0;
			AsSystem([&](FEnv& Env)
			{
				Lorry = Base::Create(Env["stock.location"], Env.Vals({{"name", "Lorry"}, {"usage", "transit"}})).Id();
				Env.Commit();
			});
			Send(World.Shelf, Lorry);
			CHECK(Refuses()); // on their way they are kept by us still
			Send(Lorry, World.Customers);
			CHECK_EQ(Switch(false).Status, 200); // at a customer's they are no stock of ours
			Upgrade();
			CHECK_EQ(SaysOwners(), "000000");
		});
	}

	void ConsignmentTests()
	{
		Run("stock lots: the company's own stock goes first, then a consignment vendor's, another owner's only when asked", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Vendor = Base::Create(Env["res.partner"], Env.Vals({{"name", "Consigner"}, {"consignment_vendor", true}})).Id();
				const st_id Customer = Base::Create(Env["res.partner"], Env.Vals({{"name", "Keeper"}})).Id();
				World.Bring(Env, World.Product, 0, 2, 0, 9, Customer);
				World.Bring(Env, World.Product, 0, 2, 0, 5, Vendor);
				World.Bring(Env, World.Product, 0, 2, 0, 1);
				const FRecordset Out = World.Deliver(Env, World.Product, 9);
				CHECK_EQ(Taken(Out, "owner_id"), "Consigner:2 none:2");
				const FRecordset Theirs = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 1)});
				Base::Write(Theirs, Env.Vals({{"restrict_partner_id", FValue::Ref(Customer)}}));
				Theirs.Call(Stock::ConfirmMoves);
				CHECK_EQ(Taken(Theirs, "owner_id"), "Keeper:1");
				Theirs.Call(Stock::FinishMoves, false);
				Out.Call(Stock::FinishMoves, true); // nothing is left waiting, which would take what comes in below
				const auto Used = [&]
				{
					double Sum = 0;
					for (const FRecordset&& Line : Base::Search(Env["stock.move.line"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}}))
					{
						Sum += Line.Get("consigned_quantity").AsFloat();
					}
					return Sum;
				};
				CHECK_EQ(Used(), 2.0); // neither the company's own nor the customer's, nor what came in
				const FRecordset Back = Env["stock.move"].Browse({World.MakeMove(Env, World.Customers, World.Shelf, 0, 1)});
				Base::Write(Back, Env.Vals({{"restrict_partner_id", FValue::Ref(Vendor)}}));
				Back.Call(Stock::FinishMoves, false);
				CHECK_EQ(Used(), 1.0);
				World.Bring(Env, World.Product, 0, 1, 0, 0, Vendor);
				const FRecordset Returned = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Vendors, 0, 1)});
				Returned.Call(Stock::FinishMoves, false);
				CHECK_EQ(Used(), 1.0); // sent back to its vendor: not used
			});
		});

		Run("stock lots: a contact whose goods lie here, and a lot that moved, are not deleted from under them", []
		{
			const FLotWorld World;
			st_id Vendor = 0;
			st_id Lot = 0;
			AsSystem([&](FEnv& Env)
			{
				Vendor = Base::Create(Env["res.partner"], Env.Vals({{"name", "Consigner"}, {"consignment_vendor", true}})).Id();
				Lot = World.MakeLot(Env, World.Milk, "M1");
				World.Bring(Env, World.Milk, Lot, 2, 0, 0, Vendor);
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK_ERROR("still refer", Env.Atomic([&]
				{ Base::Unlink(Env["res.partner"].Browse({Vendor})); })); // their goods would be the company's
				const FRecordset Back = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Vendors, 0, 2, 0, World.Milk)});
				Base::Write(Back, Env.Vals({{"restrict_partner_id", FValue::Ref(Vendor)}}));
				Back.Call(Stock::FinishMoves, false);
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK_ERROR("still refer", Env.Atomic([&]
				{ Base::Unlink(Env["stock.lot"].Browse({Lot})); })); // all gone, and still in the history
				CHECK_ERROR("still refer", Env.Atomic([&]
				{ Base::Unlink(Env["res.partner"].Browse({Vendor})); }));
				Base::Unlink(Base::Search(Env["stock.quant"], FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Milk)}}));
				CHECK_ERROR("Stock Move Line", Env.Atomic([&]
				{ Base::Unlink(Env["stock.lot"].Browse({Lot})); })); // with no stock left to name it, the history still does
			});
		});

		Run("stock lots: a contact is kept while a document names them as the owner of its goods", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				// What is made for an owner, who can be deleted only once it is gone.
				const auto Kept = [&](const char* By, const std::function<FRecordset(const FValue&)>& MadeFor)
				{
					const FRecordset Owner = Base::Create(Env["res.partner"], Env.Vals({{"name", "Consigner"}}));
					const FRecordset Made = MadeFor(FValue::Ref(Owner.Id()));
					CHECK_ERROR(By, Env.Atomic([&]
					{ Base::Unlink(Owner); }));
					Base::Unlink(Made);
					Base::Unlink(Owner);
				};
				Kept("Stock Move record", [&](const FValue& Owner)
				{
					const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 2, 0, World.Milk)});
					Base::Write(Move, Env.Vals({{"restrict_partner_id", Owner}}));
					return Move;
				});
				Kept("Transfer record", [&](const FValue& Owner)
				{ return Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Receipts)}, {"owner_id", Owner}})); });
				Kept("Scrap record", [&](const FValue& Owner)
				{ return Base::Create(Env["stock.scrap"], Env.Vals({{"product_id", FValue::Ref(World.Milk)}, {"location_id", FValue::Ref(World.Shelf)}, {"owner_id", Owner}})); });
			});
		});
	}

	void TraceTests()
	{
		Run("stock lots: a delivery is traced up to the receipt of its lot and a receipt down to its deliveries", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Lot = World.MakeLot(Env, World.Milk, "M1");
				const st_id Other = World.MakeLot(Env, World.Milk, "M2");
				World.Bring(Env, World.Milk, Lot, 2);
				World.Bring(Env, World.Milk, Other, 2);
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 1, 0, World.Milk)});
				Base::Write(Out, Env.Vals({{"restrict_lot_ids", FValue::Ids(std::vector<st_id>{Lot})}}));
				Out.Call(Stock::FinishMoves, false);
				const FRecordset Went = Out.Related("move_line_ids");
				const FRecordset Came = Went.Related("came_from_line_ids");
				CHECK_EQ(Came.Num(), 1U);
				CHECK_EQ(Came.Related("lot_id").Id(), Lot);
				CHECK_EQ(Came.Related("location_id").Id(), World.Vendors);
				CHECK_EQ(Came.Related("went_to_line_ids").Id(), Went.Id());
				CHECK(Came.Related("came_from_line_ids").IsEmpty() && Went.Related("went_to_line_ids").IsEmpty());
			});
		});
	}

	void CompanyTests()
	{
		Run("stock lots: a lot every company shares is the only one of its number for its product", []
		{
			const FLotWorld World;
			const auto Make = [&](FEnv& Env, const char* Name, st_id OfCompany, st_id Item)
			{ return Base::Create(Env["stock.lot"], Env.Vals({{"name", Name}, {"product_id", FValue::Ref(Item)}, {"company_id", OfCompany ? FValue::Ref(OfCompany) : FValue()}})).Id(); };
			const auto Refused = [&](FEnv& Env, const char* Name, st_id OfCompany, st_id Item)
			{
				const std::string Why = RefusalOf([&]
				{ Env.Atomic([&]
				  { Make(Env, Name, OfCompany, Item); }); });
				return Has(Why, "is taken for this product") || Has(Why, "is there already for this product");
			};
			AsSystem([&](FEnv& Env)
			{
				Make(Env, "A", World.Company, World.Milk);
				Make(Env, "A", World.South, World.Milk); // each company has its own
				Make(Env, "A", 0, World.Phone);          // another product's
				CHECK(Refused(Env, "A", 0, World.Milk));
				CHECK(Refused(Env, "A", World.South, World.Phone));
				CHECK(Refused(Env, "A", 0, World.Phone));
				const st_id Shared = Make(Env, "B", 0, World.Milk);
				CHECK(Refused(Env, "B", World.Company, World.Milk));
				CHECK_ERROR("is taken for this product", Base::Write(Env["stock.lot"].Browse({Shared}), Env.Vals({{"name", "A"}})));
				Base::Write(Env["stock.lot"].Browse({Shared}), Env.Vals({{"name", "C"}, {"ref", "free"}}));
				Env.Commit();
			});
			// At once: the later finds the first's.
			CHECK(Has(AtOnce([&](FEnv& Env)
			{ Make(Env, "D", 0, World.Milk); }, [&](FEnv& Env)
			{ Make(Env, "D", World.Company, World.Milk); }),
			          "is taken for this product"));
		});

		Run("stock lots: a user of one company neither reads, makes, asks for nor learns of another company's lots", []
		{
			const FLotWorld World;
			st_id Theirs = 0;
			AsSystem([&](FEnv& Env)
			{
				Theirs = Base::Create(Env["stock.lot"], Env.Vals({{"name", "South 1"}, {"product_id", FValue::Ref(World.Milk)}, {"company_id", FValue::Ref(World.South)}})).Id();
				Env.Commit();
			});
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
			FEnv Env(Handle.get());
			CHECK(Base::Search(Env["stock.lot"], FDomain{{"name", ST_EQ, "South 1"}}).IsEmpty());
			const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 1, 0, World.Milk)});
			CHECK_EQ(RefusalOf([&]
			{ Base::Write(In, Env.Vals({{"restrict_lot_ids", FValue::Ids(std::vector<st_id>{Theirs})}})); }),
			         OutOfReach);
			In.Call(Stock::ConfirmMoves);
			CHECK_EQ(RefusalOf([&]
			{ Base::Write(In.Related("move_line_ids"), Env.Vals({{"lot_id", FValue::Ref(Theirs)}})); }),
			         OutOfReach);
			CHECK_EQ(RefusalOf([&]
			{ Base::Create(Env["stock.lot"], Env.Vals({{"name", "Mine"}, {"product_id", FValue::Ref(World.Milk)}, {"company_id", FValue::Ref(World.South)}})); }),
			         OutOfReach);
			// Their lot's name, received here, makes a lot of this company's own.
			Base::Write(In.Related("move_line_ids"), Env.Vals({{"lot_name", "South 1"}}));
			In.Call(Stock::FinishMoves, false);
			const FRecordset Own = In.Related("move_line_ids").Related("lot_id");
			CHECK(Own.Id() != Theirs);
			CHECK_EQ(Own.Related("company_id").Id(), World.Company);
		});
	}

	void SwitchTests()
	{
		Run("stock lots: lots and serial numbers are off by default, are shown while switched on, and stay on while a product uses them", []
		{
			const FLocationWorld World;
			const auto Save = [&](const Server::FHeaders& Who, bool bOn)
			{
				return On(Who, "res.config.settings", "call/set_values", FJsonDoc{{"args", FJsonDoc::array({FJsonDoc{{"group_stock_production_lot", bOn}}})}});
			};
			const auto IsShown = [&](bool bOn)
			{
				const std::string Form = FLocationWorld::Screen(World.AsClerk, "product.product", "form");
				CHECK_EQ(On(World.AsAdmin, "res.config.settings", "default_get").Body.at("values").at("group_stock_production_lot").get<bool>(), bOn);
				CHECK_EQ(HasMenu(AskAs(World.AsClerk, "GET", "/api/menus").Body, {"Inventory", "Products", "Lots/Serial Numbers"}), bOn);
				for (const char* Field : {"store_by", "serial_prefix_format", "use_expiration_date", "expiration_time", "use_time", "removal_time", "alert_time", "responsible_id"})
				{
					CHECK_EQ(Has(Form, "name=\"" + std::string(Field) + "\""), bOn);
				}
				CHECK_EQ(Has(Form, "name=\"is_storable\""), !bOn); // asked in place of the four ways to store
				CHECK_EQ(Has(FLocationWorld::Screen(World.AsClerk, "stock.at.date", "form"), "name=\"lot_id\""), bOn);
			};
			CHECK(Has(FLocationWorld::Screen(World.AsAdmin, "res.config.settings", "form"), "name=\"group_stock_production_lot\""));
			IsShown(false);
			CHECK(Save(World.AsClerk, true).Status >= 400); // only whoever may change settings
			IsShown(false);
			CHECK_EQ(Save(World.AsAdmin, true).Status, 200);
			IsShown(true);
			for (const char* Way : {"lot", "serial"})
			{
				const st_id Numbered = FLocationWorld::Make("product.product", {{"name", "Numbered"}, {"store_by", Way}});
				const FRemote Refused = Save(World.AsAdmin, false);
				CHECK(Refused.Status >= 400 && Refused.Status < 500 && Has(Refused.Body.dump(), "while products are stored by them"));
				IsShown(true);
				CHECK_EQ(On(World.AsAdmin, "product.product", "write", FJsonDoc{{"ids", {Numbered}}, {"values", {{"store_by", "quantity"}}}}).Status, 200);
			}
			// Archived, a product may still have stock of its lots, and may come back.
			const st_id Archived = FLocationWorld::Make("product.product", {{"name", "Once numbered"}, {"store_by", "lot"}, {"active", false}});
			CHECK(Has(Save(World.AsAdmin, false).Body.dump(), "archived products too"));
			CHECK_EQ(On(World.AsAdmin, "product.product", "write", FJsonDoc{{"ids", {Archived}}, {"values", {{"store_by", "quantity"}}}}).Status, 200);
			CHECK_EQ(Save(World.AsAdmin, false).Status, 200);
			IsShown(false);
		});

		Run("stock lots: the button that numbers lines says how many it made, or why it made none, and is shown while one lacks a number", []
		{
			const FLotWorld World;
			st_id Id = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset In = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Receipts)}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(World.Shelf)}}));
				Id = In.Id();
				const auto Add = [&](st_id Item, double Quantity)
				{ Base::Write(Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, Quantity, 0, Item)}), Env.Vals({{"picking_id", FValue::Ref(In.Id())}})); };
				Add(World.Product, 2);
				CHECK_EQ(std::string(In.Call(Stock::NumberLines)), "Nothing open here is stored by lot or serial number.");
				Add(World.Milk, 8);
				CHECK_EQ(std::string(In.Call(Stock::NumberLines)), "There are no goods on the lines yet to give numbers to.");
				Add(World.Phone, 5);
				Env.Commit();
			});
			const auto Lacks = [&](FEnv& Env)
			{ return Env["stock.picking"].Browse({Id}).Get("lacks_numbers").AsBool(); };
			AsSystem([&](FEnv& Env)
			{
				CHECK(!Lacks(Env)); // nothing is on its lines yet
				Env["stock.picking"].Browse({Id}).Call(Stock::ReserveTransfer);
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK(Lacks(Env));
				CHECK_EQ(std::string(Env["stock.picking"].Browse({Id}).Call(Stock::NumberLines)), "1 number created for Milk. 5 numbers created for Phone.");
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK(!Lacks(Env));
				CHECK_EQ(std::string(Env["stock.picking"].Browse({Id}).Call(Stock::NumberLines)), "Every line has its number already.");
			});
		});

		Run("stock lots: the button that numbers lines is there only where lots are made, and nowhere while lots are off", []
		{
			const FEngineWorld World;
			const auto Button = [&]
			{
				const std::string Form = FLocationWorld::Screen(World.AsClerk, "stock.picking", "form");
				const size_t At = Form.find("<button name=\"action_number_lines\"");
				return At == std::string::npos ? std::string() : Form.substr(At, Form.find('>', At) - At);
			};
			const auto MakesLots = [&](st_id Transfer)
			{
				const FRemote Told = On(World.AsClerk, "stock.picking", "read", FJsonDoc{{"ids", {Transfer}}, {"fields", {"use_create_lots"}}});
				CHECK_EQ(Told.Status, 200);
				return Told.Body["records"][0].value("use_create_lots", FJsonDoc());
			};
			st_id In = 0;
			st_id Out = 0;
			AsSystem([&](FEnv& Env)
			{
				Out = World.MakeTransfer(Env, {{World.Product, 1}});
				In = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Receipts)}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(World.Shelf)}})).Id();
				Env.Commit();
			});
			CHECK(Has(Button(), "invisible=\"not use_create_lots or not lacks_numbers or"));
			CHECK_EQ(MakesLots(In), FJsonDoc(true));
			CHECK_EQ(MakesLots(Out), FJsonDoc(false));
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.picking.type"].Browse({World.Receipts}), Env.Vals({{"use_create_lots", false}}));
				Env.Commit();
			});
			CHECK_EQ(MakesLots(In), FJsonDoc(false)); // one that only uses the lots there are
			World.SwitchParts({{"group_stock_production_lot", false}});
			CHECK_EQ(Button(), "");
		});

		Run("stock lots: products are found by whether they are counted, however they are stored", []
		{
			const FLotWorld World;
			const st_id Screws = FLocationWorld::Make("product.product", {{"name", "Screws"}, {"store_by", "untracked"}});
			const auto Finds = [&](const char* Compared, bool bCounted, st_id Product)
			{
				const FRemote Found = On(World.AsClerk, "product.product", "search", FJsonDoc{{"domain", {{"is_storable", Compared, bCounted}}}});
				CHECK_EQ(Found.Status, 200);
				return std::ranges::count(Found.Body["ids"], FJsonDoc(Product)) == 1;
			};
			for (const auto& [Compared, bAsked] : {std::pair{"=", true}, {"!=", false}})
			{
				CHECK(Finds(Compared, bAsked, World.Product) && Finds(Compared, bAsked, World.Milk) && !Finds(Compared, bAsked, Screws));
				CHECK(!Finds(Compared, !bAsked, World.Product) && !Finds(Compared, !bAsked, World.Milk) && Finds(Compared, !bAsked, Screws));
			}
			CHECK(On(World.AsClerk, "product.product", "search", FJsonDoc{{"domain", {{"is_storable", ">", true}}}}).Status != 200);
			CHECK(Has(FLocationWorld::Screen(World.AsClerk, "stock.count.line", "form"), "('is_storable', '=', True)"));
		});

		Run("stock lots: with lots switched off a product is asked whether it is counted", []
		{
			const FLotWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto StoredBy = [](const FRecordset& Product)
				{ return std::string(Product.Get("store_by").AsStr()); };
				const FRecordset Screws = Base::Create(Env["product.product"], Env.Vals({{"name", "Screws"}, {"is_storable", false}}));
				CHECK_EQ(StoredBy(Screws), "untracked");
				Base::Write(Screws, Env.Vals({{"is_storable", true}}));
				CHECK_EQ(StoredBy(Screws), "quantity");
				Base::Write(Screws, Env.Vals({{"is_storable", false}}));
				CHECK_EQ(StoredBy(Screws), "untracked");
				// Counted by lot stays so.
				const FRecordset Milk = Env["product.product"].Browse({World.Milk});
				CHECK(Milk.Get("is_storable").AsBool());
				Base::Write(Milk, Env.Vals({{"is_storable", true}}));
				CHECK_EQ(StoredBy(Milk), "lot");
			});
			// What is in stock stays counted, asked this way too.
			World.Receive(2);
			AsSystem([&](FEnv& Env)
			{
				CHECK_ERROR("How Lamp is stored cannot be changed", Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"is_storable", false}})));
			});
		});
	}

	void AppsStockLotTestsEach()
	{
		SwitchTests();
		StoringTests();
		ValidationTests();
		NumberTests();
		NumberDateTests();
		AskedForTests();
		DateTests();
		RemovalTests();
		OwnerSwitchTests();
		ConsignmentTests();
		TraceTests();
		CompanyTests();
	}
} // namespace

extern const FArea AppsStockLotTests;
constinit const FArea AppsStockLotTests("stock lots", {}, AppsStockLotTestsEach);
