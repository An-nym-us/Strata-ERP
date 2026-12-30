// Counts and corrections of the same goods (apps/stock/StockCountCorrected.cpp): whichever comes first, and both at once,
// the difference is taken off stock once; whoever approves sees what will be posted; a person says whether a posted count
// saw already what a transfer is corrected for.
#include "StockCountWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockCorrect.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <string>
#include <utility>

using namespace StockCountWorld;

namespace
{
	std::string NotesOf(const char* Model, st_id Id)
	{
		std::string All;
		AsSystem([&](FEnv& Env)
		{
			for (const FRecordset&& Note : Env[Model].Browse({Id}).Related("message_ids"))
			{
				All += std::string(Note.Get("body").AsStr()) + "\n";
			}
		});
		return All;
	}
	// What a correction begun now would say of counts, to an administrator.
	std::string NoticeOf(const FCountWorld& World, st_id Correction)
	{
		return FCountWorld::Read(World.AsAdmin, "stock.correction", Correction, "count_notice").dump();
	}

	// Twenty lamps came, and a transfer says that ten of them left.
	struct FDeliveredWorld : FCountWorld
	{
		st_id Delivery = 0;

		FDeliveredWorld() noexcept(false) : Delivery(FirstDelivery())
		{
		}
		FDeliveredWorld(const FDeliveredWorld&) = delete;
		FDeliveredWorld& operator=(const FDeliveredWorld&) = delete;
		FDeliveredWorld(FDeliveredWorld&&) = delete;
		FDeliveredWorld& operator=(FDeliveredWorld&&) = delete;
		~FDeliveredWorld() = default;
		// Twenty come, ten leave.
		[[nodiscard]] st_id FirstDelivery() const
		{
			Receive(20);
			return Deliver(10);
		}
		// Finishes a count that differs and has it approved.
		void Post(st_id Count) const
		{
			CHECK_EQ(Press(AsClerk, "stock.count", Count, "action_finish"), std::string());
			CHECK_EQ(Press(AsAdmin, "stock.count", Count, "action_approve"), std::string());
			CHECK_EQ(State(Count), "posted");
		}
		// A posted count of the lamps on the shelf.
		st_id PostCounted(double Found) const
		{
			const st_id Made = Count(AsClerk);
			CHECK_EQ(Type(AsClerk, Line(Made), Found), std::string());
			Post(Made);
			CHECK_EQ(Stock(), Found);
			return Made;
		}
	};

	void OpenTests()
	{
		Run("counts and corrections: whoever approves sees what will be posted, also of a line that did not differ", []
		{
			const FDeliveredWorld World;
			World.Receive(4, World.Desk);
			const st_id Count = World.Count(World.AsClerk);
			const st_id Lamps = World.Line(Count);
			CHECK_EQ(FCountWorld::Type(World.AsClerk, Lamps, 10), std::string());
			CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Count, World.Desk), 3), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
			const auto Shows = [&](const char* Model, st_id Id, const char* Field)
			{ return FCountWorld::Read(World.AsAdmin, Model, Id, Field); };
			CHECK_EQ(Shows("stock.count.line", Lamps, "qty_difference"), FJsonDoc(0.0));
			CHECK_EQ(Shows("stock.count", Count, "difference_count"), FJsonDoc(1));
			const st_id Correction = FCountWorld::BeginCorrection(World.Delivery, 12);
			CHECK_EQ(NoticeOf(World, Correction), "null"); // nothing is posted yet, so nothing is asked
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.correction", Correction, "action_validate"), std::string());
			CHECK_EQ(Shows("stock.count.line", Lamps, "qty_expected"), FJsonDoc(8.0));
			CHECK_EQ(Shows("stock.count.line", Lamps, "qty_difference"), FJsonDoc(2.0));
			CHECK_EQ(Shows("stock.count", Count, "difference_count"), FJsonDoc(2));
			CHECK(Has(NotesOf("stock.count", Count), "was corrected since"));
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count", Count, "action_approve"), std::string());
			CHECK_EQ(World.Stock(), 10.0);
			FCountWorld::StockAddsUp();
		});

		Run("counts and corrections: goods that left after they were counted are not taken into what stock said", []
		{
			const FDeliveredWorld World;
			const st_id Count = World.Count(World.AsClerk);
			const st_id Line = World.Line(Count);
			CHECK_EQ(FCountWorld::Type(World.AsClerk, Line, 9), std::string());
			CHECK(Becomes([Before = Now().ToString()]
			{ return Now().ToString() > Before; }));
			FCountWorld::Correct(World.Deliver(5), 4);
			CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.count.line", Line, "qty_difference"), FJsonDoc(-1.0));
			World.Post(Count);
			CHECK_EQ(World.Stock(), 5.0); // 10 less the one missing, less the four that left
			FCountWorld::StockAddsUp();
		});
	}

	void PostedTests()
	{
		Run("counts and corrections: a posted count is named before the same goods are taken again, and a person says what is right", []
		{
			const FDeliveredWorld World;
			const st_id Count = World.PostCounted(8);
			const st_id Correction = FCountWorld::BeginCorrection(World.Delivery, 12);
			const std::string Number = FCountWorld::Read(World.AsAdmin, "stock.count", Count, "name").get<std::string>();
			const std::string Told = NoticeOf(World, Correction);
			CHECK(Has(Told, "Lamp at"));
			CHECK(Has(Told, Number));
			CHECK(Has(Told, "8 were there. Stock says 8 now, and would say 6"));
			// Asked in a window: the correction itself, in the form that has a button for each answer.
			const FJsonDoc Asked = ParseJson(FCountWorld::Said(World.AsAdmin, "stock.correction", Correction, "action_validate").c_str()).at("result");
			CHECK(Asked.at("res_model") == "stock.correction" && Asked.at("res_id") == Correction && Asked.at("target") == "new");
			AsSystem([&](const FEnv& Env)
			{ CHECK_EQ(Asked.at("views").at(0).at(0).get<st_id>(), Env.Ref("stock.view_stock_correction_counted_form").Id()); });
			CHECK_EQ(Has(FCountWorld::Screen(World.AsAdmin, "stock.correction", "form"), "action_validate_as_counted"), false); // not the form it opens in
			CHECK_EQ(World.Stock(), 8.0);
			CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.correction", Correction, "state"), FJsonDoc("draft"));
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.correction", Correction, "action_validate_as_counted"), std::string());
			CHECK_EQ(World.Stock(), 8.0);
			CHECK_EQ(NoticeOf(World, Correction), "null");
			CHECK(Has(NotesOf("stock.picking", World.Delivery), "stock stayed as it was counted"));
			// The transfer moved twelve now, whatever kept stock as it was.
			const st_id Next = FCountWorld::BeginCorrection(World.Delivery, 13);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env["stock.correction"].Browse({Next}).Related("line_ids").Get("quantity_done").AsFloat(), 12.0); });
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.correction", Next, "action_validate_with_stock"), std::string());
			CHECK_EQ(World.Stock(), 7.0);
			CHECK(Has(NotesOf("stock.picking", World.Delivery), "stock was put right too"));
			FCountWorld::StockAddsUp();
		});

		Run("counts and corrections: stock stays as counted whether more or less was moved, down to an empty shelf", []
		{
			struct FCase
			{
				double Found, Corrected;
			};
			for (const FCase& One : {FCase{.Found = 8, .Corrected = 12}, FCase{.Found = 12, .Corrected = 8}, FCase{.Found = 0, .Corrected = 20}})
			{
				const FDeliveredWorld World;
				const st_id Count = World.PostCounted(One.Found);
				FCountWorld::Correct(World.Delivery, One.Corrected, Stock::ValidateAsCounted);
				CHECK_EQ(World.Stock(), One.Found);
				CHECK_EQ(FCountWorld::Adjustments(Count), size_t(2)); // what the count did, and what took it back
				AsSystem([&](FEnv& Env)
				{
					const st_id Losses = Env["res.company"].Browse({World.Company}).Related("inventory_loss_location_id").Id();
					double Lost = 0;
					for (const FRecordset&& Line : Base::Search(Env["stock.move.line"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}}))
					{
						const double Quantity = Line.Get("quantity_product_uom").AsFloat();
						if (Line.Related("location_dest_id").Id() == Losses)
						{
							Lost += Quantity;
						}
						else if (Line.Related("location_id").Id() == Losses)
						{
							Lost -= Quantity;
						}
					}
					CHECK_EQ(Lost, 0.0); // nothing was lost or found: the transfer was wrong
				});
				FCountWorld::StockAddsUp();
			}
		});

		Run("counts and corrections: nothing is asked of a count before the transfer, of other goods, or of one that is cancelled", []
		{
			const FDeliveredWorld World;
			World.Receive(4, World.Desk);
			World.PostCounted(8);
			CHECK(Becomes([Before = Now().ToString()]
			{ return Now().ToString() > Before; }));
			const st_id Later = World.Deliver(3);
			const st_id Desks = World.Count(World.AsClerk, {{"product_ids", {World.Desk}}});
			const st_id Dropped = World.Count(World.AsAdmin, {{"product_ids", {World.Product}}});
			CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Desks, World.Desk), 3), std::string());
			World.Post(Desks);
			CHECK_EQ(FCountWorld::Type(World.AsAdmin, World.Line(Dropped), 1), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count", Dropped, "action_cancel"), std::string());
			const st_id Correction = FCountWorld::BeginCorrection(Later, 2);
			CHECK_EQ(NoticeOf(World, Correction), "null");
			CHECK(Has(FCountWorld::Press(World.AsAdmin, "stock.correction", Correction, "action_validate_as_counted"), "No posted count has these goods"));
			CHECK_EQ(World.Stock(), 5.0);
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.correction", Correction, "action_validate"), std::string());
			CHECK_EQ(World.Stock(), 6.0);
			FCountWorld::StockAddsUp();
		});

		Run("counts and corrections: a serial number a count found stays there once when its delivery is corrected away", []
		{
			const FCountWorld World;
			st_id Serial = 0;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"store_by", "serial"}}));
				Serial = Base::Create(Env["stock.lot"], Env.Vals({{"name", "S-1"}, {"product_id", FValue::Ref(World.Product)}, {"company_id", FValue::Ref(World.Company)}})).Id();
				const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 1)});
				Base::Write(FEngineWorld::MakeLine(Env, In, World.Vendors, 1), Env.Vals({{"lot_id", FValue::Ref(Serial)}}));
				In.Call(Stock::FinishMoves, false);
				Env.Commit();
			});
			const st_id Delivery = World.Deliver(1);
			const st_id Count = World.Count(World.AsClerk);
			FCountWorld::Create(World.AsClerk, "stock.count.line", {{"count_id", Count}, {"product_id", World.Product}, {"location_id", World.Shelf}, {"lot_id", Serial}, {"qty_counted", 1}});
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count", Count, "action_approve"), std::string());
			CHECK(Has(NoticeOf(World, FCountWorld::BeginCorrection(Delivery, 0)), "Lamp (S-1) at"));
			FCountWorld::Correct(Delivery, 0, Stock::ValidateAsCounted);
			CHECK_EQ(World.Stock(), 1.0);
			FCountWorld::StockAddsUp();
		});

		Run("counts and corrections: goods counted between two steps stay as counted, and the next step asks for what was received", []
		{
			const FCountWorld World;
			st_id Input = 0;
			st_id Received = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Hub = Env["stock.warehouse"].Browse({World.Warehouse});
				Base::Write(Hub, Env.Vals({{"reception_steps", "two_steps"}}));
				Input = Hub.Related("wh_input_stock_loc_id").Id();
				Received = World.MakeMove(Env, World.Vendors, Input, World.Receipts, 10);
				Env["stock.move"].Browse({Received}).Call(Stock::ConfirmMoves);
				Env["stock.move"].Browse({Received}).Call(Stock::FinishMoves, false);
				Env.Commit();
			});
			const st_id Count = World.Count(World.AsClerk);
			CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Count, 0, Input), 8), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count", Count, "action_approve"), std::string());
			st_id Receipt = 0;
			AsSystem([&](FEnv& Env)
			{ Receipt = Env["stock.move"].Browse({Received}).Related("picking_id").Id(); });
			FCountWorld::Correct(Receipt, 8, Stock::ValidateAsCounted);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Storage = Env["stock.move"].Browse({Received}).Related("move_dest_ids");
				CHECK_EQ(Storage.Get("product_uom_qty").AsFloat(), 8.0);
				CHECK_EQ(Storage.Get("quantity").AsFloat(), 8.0);
				CHECK(FEngineWorld::OnShelf(Env, Input, World.Product) == std::make_pair(8.0, 8.0));
			});
			FCountWorld::StockAddsUp();
		});
	}

	void AtOnceTests()
	{
		Run("counts and corrections: a count approved while a transfer is corrected takes the difference once, whoever is first", []
		{
			for (const bool bCorrectionFirst : {true, false})
			{
				const FDeliveredWorld World;
				const st_id Count = World.Count(World.AsClerk);
				CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Count), 8), std::string());
				CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
				const st_id Correction = FCountWorld::BeginCorrection(World.Delivery, 12);
				const auto Correct = FCountWorld::PressOn("stock.correction", Correction, "action_validate");
				const auto Approve = FCountWorld::PressOn("stock.count", Count, "action_approve");
				const std::string Refused = bCorrectionFirst ? AtOnce(Correct, Approve) : AtOnce(Approve, Correct);
				CHECK_EQ(Refused, "");
				CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.correction", Correction, "state"), FJsonDoc(bCorrectionFirst ? "done" : "draft")); // asked about, it stays open
				CHECK_EQ(World.Stock(), 8.0);
				CHECK_EQ(FCountWorld::Adjustments(Count), size_t(bCorrectionFirst ? 0 : 1));
				FCountWorld::StockAddsUp();
			}
		});

		Run("counts and corrections: a count without a difference is waited for too, though it changes no stock", []
		{
			const FDeliveredWorld World;
			const st_id Count = World.Count(World.AsClerk);
			CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Count), 10), std::string());
			const st_id Correction = FCountWorld::BeginCorrection(World.Delivery, 12);
			CHECK_EQ(AtOnce(FCountWorld::PressOn("stock.count", Count, "action_finish"), FCountWorld::PressOn("stock.correction", Correction, "action_validate"), true, 0, World.Sal), "");
			CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.correction", Correction, "state"), FJsonDoc("draft")); // asked about
			CHECK_EQ(World.Stock(), 10.0);
		});

		Run("counts and corrections: a number written down while a transfer is corrected is compared with what stock says then", []
		{
			for (const bool bCorrectionFirst : {true, false})
			{
				const FDeliveredWorld World;
				const st_id Count = World.Count(World.AsClerk);
				const st_id Line = World.Line(Count);
				const auto Correct = FCountWorld::PressOn("stock.correction", FCountWorld::BeginCorrection(World.Delivery, 12), "action_validate");
				const auto Counting = FCountWorld::TypeOn(Line, 8);
				CHECK_EQ(bCorrectionFirst ? AtOnce(Correct, Counting, true, World.Sal) : AtOnce(Counting, Correct, true, 0, World.Sal), "");
				CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.count.line", Line, "qty_expected"), FJsonDoc(8.0));
				CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
				CHECK_EQ(FCountWorld::State(Count), "posted"); // nothing differs
				CHECK_EQ(World.Stock(), 8.0);
				FCountWorld::StockAddsUp();
			}
		});
	}

	void AppsStockCountCorrectedTestsEach()
	{
		OpenTests();
		PostedTests();
		AtOnceTests();
	}
} // namespace

extern const FArea AppsStockCountCorrectedTests;
constinit const FArea AppsStockCountCorrectedTests("counts and corrections", {}, AppsStockCountCorrectedTestsEach);
