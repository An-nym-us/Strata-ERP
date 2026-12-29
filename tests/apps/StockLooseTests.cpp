// Goods that lie in a package while packages are switched off: counted, scrapped, sent, packed and picked as if they lay
// loose at their place, and never more of them than there is.
#include "StockBatchWorld.h"
#include "Harness.h"
#include "StockCountWorld.h"
#include "StockPackageWorld.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockCorrect.h"
#include "worlds/LoginWorld.h"
#include "worlds/StockWorld.h"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <stock/StockScrap.h>

using namespace Strata;
using namespace StockBatchWorld;
using namespace StockCountWorld;
using namespace StockPackageWorld;

namespace
{
	// Lamps on the shelf, loose and in a box, packages switched off since.
	struct FLooseWorld : FPackageWorld
	{
		st_id Box = 0;

		explicit FLooseWorld(double Unboxed, double Boxed, bool bPackages = false)
		{
			if (Unboxed > 0)
			{
				Receive(Unboxed);
			}
			AsSal([&](FEnv& Env)
			{ Box = MakeFull(Env, Boxed); });
			SwitchPackages(bPackages);
		}
		FLooseWorld(const FLooseWorld&) = delete;
		FLooseWorld& operator=(const FLooseWorld&) = delete;
		FLooseWorld(FLooseWorld&&) = delete;
		FLooseWorld& operator=(FLooseWorld&&) = delete;
		~FLooseWorld() = default;
		void SwitchPackages(bool bOn) const
		{
			SwitchParts({{"group_tracking_lot", bOn}});
		}
		// The lamps on the shelf: those that are loose, and those in the box.
		[[nodiscard]] std::pair<double, double> LooseAndBoxed() const
		{
			std::pair<double, double> Found;
			AsSystem([&](FEnv& Env)
			{
				Found = {Held(Env, 0, Shelf, Product), Held(Env, Box, Shelf, Product)};
				CheckPlaces(Env);
			});
			FCountWorld::StockAddsUp();
			return Found;
		}
		// Sal scraps lamps from the shelf: the refusal, or nothing.
		[[nodiscard]] std::string Scrap(double Quantity) const
		{
			return RefusalOf([&]
			{ AsSal(ScrapOf(Quantity)); });
		}
		[[nodiscard]] std::function<void(FEnv&)> ScrapOf(double Quantity) const
		{
			return [this, Quantity](FEnv& Env)
			{ Base::Create(Env["stock.scrap"], Env.Vals({{"product_id", FValue::Ref(Product)}, {"scrap_qty", FValue(Quantity)}, {"location_id", FValue::Ref(Shelf)}})).Call(Stock::ValidateScrap); };
		}
		// A confirmed delivery of lamps, holding back what is free.
		st_id Deliver(double Quantity) const
		{
			st_id Made = 0;
			AsSystem([&](FEnv& Env)
			{
				Made = MakeTransfer(Env, {{Product, Quantity}});
				Env["stock.picking"].Browse({Made}).Call(ConfirmTransfer);
				Env.Commit();
			});
			return Made;
		}
		static std::string PressTransfer(const Server::FHeaders& Who, st_id Transfer, const char* Button)
		{
			return FCountWorld::Press(Who, "stock.picking", Transfer, Button);
		}
		// A started count of the warehouse, and its lines of the lamp.
		[[nodiscard]] st_id Count() const
		{
			const st_id Made = FCountWorld::Create(AsClerk, "stock.count", {{"warehouse_id", Warehouse}});
			CHECK_EQ(FCountWorld::Press(AsClerk, "stock.count", Made, "action_start"), std::string());
			return Made;
		}
		[[nodiscard]] std::vector<st_id> LampLines(st_id Count) const
		{
			std::vector<st_id> Lines;
			AsSystem([&](FEnv& Env)
			{ Lines = Base::Search(Env["stock.count.line"], FDomain{{.Field = "count_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Count)}, {.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Product)}}).Ids(); });
			return Lines;
		}
		// Counts so many lamps on the shelf, by one line, and posts it.
		void CountTo(double Quantity) const
		{
			const st_id Made = Count();
			const std::vector<st_id> Lines = LampLines(Made);
			CHECK_EQ(Lines.size(), size_t(1));
			CHECK_EQ(FCountWorld::Type(AsClerk, Lines.front(), Quantity), std::string());
			CHECK_EQ(FCountWorld::Press(AsAdmin, "stock.count", Made, "action_finish"), std::string());
			if (FCountWorld::State(Made) == "to_approve")
			{
				CHECK_EQ(FCountWorld::Press(AsAdmin, "stock.count", Made, "action_approve"), std::string());
			}
			CHECK_EQ(FCountWorld::State(Made), "posted");
		}
	};

	void CountTests()
	{
		Run("stock loose: with packages off a count has one line for goods loose and boxed, expects them together, and posts to both", []
		{
			const FLooseWorld World(5, 10);
			const st_id Count = World.Count();
			const std::vector<st_id> Lines = World.LampLines(Count);
			CHECK_EQ(Lines.size(), size_t(1));
			CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.count.line", Lines.front(), "qty_expected"), FJsonDoc(15.0));
			const FRemote Added = On(World.AsClerk, "stock.count.line", "create", FJsonDoc{{"values", {{"count_id", Count}, {"product_id", World.Product}, {"location_id", World.Shelf}}}});
			CHECK(Has(Added.Body.dump(), "has a line for that already"));
			FCountWorld::CancelCounts();
			World.CountTo(15);
			CHECK(World.LooseAndBoxed() == std::make_pair(5.0, 10.0)); // all there: nothing is moved
			World.CountTo(12);
			CHECK(World.LooseAndBoxed() == std::make_pair(2.0, 10.0)); // the loose ones go first
			World.CountTo(7);
			CHECK(World.LooseAndBoxed() == std::make_pair(0.0, 7.0));
			World.CountTo(11);
			CHECK(World.LooseAndBoxed() == std::make_pair(4.0, 7.0)); // what is found lies loose
		});

		Run("stock loose: a correction of boxed goods finds the count that saw them, open or posted, while packages are off", []
		{
			for (const bool bPosted : {false, true})
			{
				const FLooseWorld World(0, 10);
				const st_id Transfer = World.Deliver(3);
				CHECK_EQ(FLooseWorld::PressTransfer(World.AsClerk, Transfer, "button_validate"), std::string());
				const auto Total = [&]
				{ const auto [Unboxed, Boxed] = World.LooseAndBoxed(); return Unboxed + Boxed; };
				if (bPosted) // only one had left: two more are there than stock says
				{
					World.CountTo(9);
					// Asked in a window which of the two answers it is.
					CHECK(Has(FCountWorld::Said(World.AsAdmin, "stock.correction", FCountWorld::BeginCorrection(Transfer, 1), "action_validate"), "act_window"));
					FCountWorld::Correct(Transfer, 1, Stock::ValidateAsCounted);
				}
				else
				{
					const st_id Count = World.Count();
					const st_id Line = World.LampLines(Count).front();
					CHECK_EQ(FCountWorld::Type(World.AsClerk, Line, 9), std::string());
					FCountWorld::Correct(Transfer, 1);
					CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.count.line", Line, "qty_difference"), FJsonDoc(0.0));
				}
				CHECK_EQ(Total(), 9.0);
			}
		});

		Run("stock loose: packages are not switched, on or off, while stock is being counted", []
		{
			const FLooseWorld World(5, 10);
			const auto Switch = [&](bool bOn)
			{ return On(World.AsAdmin, "res.config.settings", "call/set_values", FJsonDoc{{"args", FJsonDoc::array({FJsonDoc{{"group_tracking_lot", bOn}}})}}); };
			for (const bool bOn : {true, false})
			{
				std::ignore = World.Count();
				const FRemote Answer = Switch(bOn);
				CHECK(Answer.Status != 200 && Has(Answer.Body.dump(), "while stock is being counted"));
				CHECK_EQ(Has(FLocationWorld::Screen(World.AsClerk, "stock.picking", "form"), "result_package_id"), !bOn); // as it was
				FCountWorld::CancelCounts();
				CHECK_EQ(Switch(bOn).Status, 200);
			}
		});
	}

	void TakingTests()
	{
		Run("stock loose: with packages off boxed goods are scrapped, the loose ones first, and never more than there are", []
		{
			const FLooseWorld World(5, 10);
			CHECK_EQ(World.Scrap(2), "");
			CHECK(World.LooseAndBoxed() == std::make_pair(3.0, 10.0));
			CHECK_EQ(World.Scrap(7), "");
			CHECK(World.LooseAndBoxed() == std::make_pair(0.0, 6.0));
			CHECK(Has(World.Scrap(6.5), "There is not enough stock of Lamp"));
			CHECK(World.LooseAndBoxed() == std::make_pair(0.0, 6.0));
			CHECK_EQ(World.Scrap(6), "");
			CHECK(World.LooseAndBoxed() == std::make_pair(0.0, 0.0));
		});

		Run("stock loose: with packages on boxed goods are taken only by who names the package", []
		{
			const FLooseWorld World(0, 10, true);
			CHECK(Has(World.Scrap(2), "There is not enough stock of Lamp"));
			CHECK(World.LooseAndBoxed() == std::make_pair(0.0, 10.0));
		});

		Run("stock loose: goods held back for an order are the last a scrap takes", []
		{
			const FLooseWorld World(0, 10);
			const st_id Order = World.Deliver(10);
			World.Receive(1);
			CHECK_EQ(World.Scrap(1), "");
			CHECK(World.LooseAndBoxed() == std::make_pair(0.0, 10.0));
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(StateOf(Env["stock.picking"].Browse({Order})), "assigned"); });
			CHECK_EQ(World.Scrap(4), "");
			AsSystem([&](FEnv& Env)
			{ CHECK(World.OnShelf(Env) == std::make_pair(6.0, 6.0)); });
		});

		Run("stock loose: a delivery line added by hand sends boxed goods, and the box stays with the rest", []
		{
			const FLooseWorld World(1, 10);
			const st_id Transfer = World.Deliver(3);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Move = Env["stock.picking"].Browse({Transfer}).Related("move_ids");
				Base::Unlink(Move.Related("move_line_ids"));
				FEngineWorld::MakeLine(Env, Move, World.Shelf, 3);
				Env.Commit();
			});
			CHECK_EQ(FLooseWorld::PressTransfer(World.AsClerk, Transfer, "button_validate"), std::string());
			CHECK(World.LooseAndBoxed() == std::make_pair(0.0, 8.0));
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Lines = Env["stock.picking"].Browse({Transfer}).Related("move_line_ids");
				CHECK_EQ(Lines.Num(), 2U); // one loose, two out of the box
				CHECK(Lines.Mapped("result_package_id").IsEmpty());
				CHECK_EQ(FPackageWorld::PlaceOf(Env, World.Box), World.Shelf);
			});
		});

		Run("stock loose: two who scrap boxed goods at once never take more than there are", []
		{
			const FLooseWorld World(0, 10);
			CHECK(Has(AtOnce(World.ScrapOf(8), World.ScrapOf(8)), "There is not enough stock of Lamp"));
			CHECK(World.LooseAndBoxed() == std::make_pair(0.0, 2.0));
		});
	}

	void PackAndPickTests()
	{
		Run("stock loose: a part of an unseen box leaves a step that wants everything packed, in the package made for it", []
		{
			const FLooseWorld World(0, 10);
			st_id Transfer = 0;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.picking.type"].Browse({World.Deliveries}), Env.Vals({{"package_required", true}}));
				Env.Commit();
			});
			Transfer = World.Deliver(10);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.picking"].Browse({Transfer}).Related("move_line_ids"), Env.Vals({{"quantity", FValue(6.0)}}));
				Env.Commit();
			});
			CHECK(Has(FLooseWorld::PressTransfer(World.AsClerk, Transfer, "button_validate"), "into a package"));
			CHECK_EQ(FLooseWorld::PressTransfer(World.AsClerk, Transfer, "action_put_in_pack"), std::string());
			CHECK_EQ(FLooseWorld::PressTransfer(World.AsClerk, Transfer, "button_validate"), std::string());
			CHECK(World.LooseAndBoxed() == std::make_pair(0.0, 4.0));
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Sent = Env["stock.picking"].Browse({Transfer}).Related("move_line_ids").Related("result_package_id");
				CHECK_EQ(Sent.Num(), 1U);
				CHECK(Sent.Id() != World.Box);
				CHECK_EQ(FPackageWorld::ContainerOf(Env, World.Box), 0);
			});
		});

		Run("stock loose: a pick round has one stop for goods loose and boxed while packages are off, and one for each when they are on", []
		{
			const FLooseWorld World(5, 10);
			World.SwitchParts({{"group_stock_picking_batch", true}});
			const st_id Batch = FBatchWorld::Batch({World.Deliver(15)});
			const auto Asked = [&]
			{
				std::vector<double> Quantities;
				AsSystem([&](FEnv& Env)
				{
					for (const FRecordset&& Row : RowsOf(Env, Batch))
					{
						Quantities.push_back(Row.Get("quantity").AsFloat());
					}
				});
				std::ranges::stable_sort(Quantities);
				return Quantities;
			};
			CHECK(Asked() == std::vector<double>{15});
			World.SwitchPackages(true);
			CHECK(Asked() == (std::vector<double>{5, 10}));
			World.SwitchPackages(false);
			CHECK(Asked() == std::vector<double>{15});
			AsSystem([&](FEnv& Env)
			{
				Pick(Env, RowsOf(Env, Batch), 12);
				CHECK_EQ(RowsOf(Env, Batch).Get("quantity_picked").AsFloat(), 12.0);
				FinishBatch(Env, Batch);
				Env.Commit();
			});
			const auto [Unboxed, Boxed] = World.LooseAndBoxed();
			CHECK_EQ(Unboxed + Boxed, 3.0);
		});
	}

	void AppsStockLooseTestsEach()
	{
		CountTests();
		TakingTests();
		PackAndPickTests();
	}
} // namespace

extern const FArea AppsStockLooseTests;
constinit const FArea AppsStockLooseTests("stock loose goods", {}, AppsStockLooseTestsEach);
