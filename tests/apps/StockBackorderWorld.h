// What the tests of the question before a validation share (StockBackorderTests.cpp, StockScreensTests.cpp, StockDateTests.cpp):
// pressing a button that may ask, reading what it asks and answering it, all as a browser does.
#pragma once

#include "Harness.h"
#include "StockBatchWorld.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <string>
#include <vector>

namespace StockBackorderWorld
{
	using namespace StockBatchWorld;

	inline constexpr const char* Question = "stock.backorder.confirmation";
	inline constexpr const char* WithBackorder = "process";
	inline constexpr const char* WithoutBackorder = "process_cancel_backorder";

	// What a button answered, which must be allowed: null when it did what it says, else what the client is to show.
	inline FJsonDoc Pressed(const Server::FHeaders& Who, const char* Model, const std::vector<st_id>& Ids, const char* Button)
	{
		const FRemote Answer = On(Who, Model, std::string("call/") + Button, FJsonDoc{{"ids", Ids}});
		CHECK_EQ(Answer.Status == 200 ? std::string() : Answer.Body.dump(), std::string());
		return Answer.Body.value("result", FJsonDoc());
	}
	// The question a button's answer asks in a window; 0 when it asks nothing.
	inline st_id AskedIn(const FJsonDoc& Result)
	{
		return Result.is_object() && Result.value("res_model", "") == Question ? Result.at("res_id").get<st_id>() : 0;
	}
	// Validates the transfers as the button does: the question it asks, 0 when it is done.
	inline st_id Ask(const Server::FHeaders& Who, const std::vector<st_id>& Transfers)
	{
		return AskedIn(Pressed(Who, "stock.picking", Transfers, "action_validate"));
	}
	// Answers a question with one of its buttons: what that was refused with, or nothing.
	inline std::string RefusedAnswer(const Server::FHeaders& Who, st_id Asked, const char* Button = WithBackorder)
	{
		const FRemote Answer = On(Who, Question, std::string("call/") + Button, FJsonDoc{{"ids", {Asked}}});
		return Answer.Status == 200 ? std::string() : Answer.Body.dump();
	}
	// Fields of records as somebody reads them.
	inline FJsonDoc Shown(const Server::FHeaders& Who, const char* Model, const FJsonDoc& Ids, const std::vector<std::string>& Fields)
	{
		return On(Who, Model, "read", FJsonDoc{{"ids", Ids}, {"fields", Fields}}).Body.value("records", FJsonDoc::array());
	}
	inline size_t BackordersOf(st_id Transfer)
	{
		size_t Count = 0;
		AsSystem([&](const FEnv& Env)
		{ Count = Base::Search(Env["stock.picking"], FDomain{{.Field = "backorder_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Transfer)}}).Ids().size(); });
		return Count;
	}
	inline std::string StateIs(st_id Transfer)
	{
		std::string State;
		AsSystem([&](const FEnv& Env)
		{ State = StateOf(Env["stock.picking"].Browse({Transfer})); });
		return State;
	}

	// A confirmed transfer of two lots of milk, one line each, the first lot's dates as given in days from now (0: none).
	struct FMilk
	{
		st_id Transfer = 0, Old = 0;
	};
	inline FMilk MilkFor(const FEnv& Env, const FEngineWorld& World, double Expires, double Removed, st_id To, const char* StoredBy = "lot", double Wanted = 2)
	{
		const st_id Milk = Base::Create(Env["product.product"], Env.Vals({{"name", "Milk"}, {"store_by", StoredBy}})).Id();
		FMilk Made;
		for (const char* Name : {"Old", "New"})
		{
			const st_id Lot = Base::Create(Env["stock.lot"], Env.Vals({{"name", Name}, {"product_id", FValue::Ref(Milk)}, {"company_id", FValue::Ref(World.Company)}})).Id();
			const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, 0, 1, 0, Milk)});
			In.Call(Stock::ConfirmMoves);
			Base::Write(In.Related("move_line_ids"), Env.Vals({{"lot_id", FValue::Ref(Lot)}}));
			In.Call(Stock::FinishMoves, false);
			Made.Old = (Made.Old != 0) ? Made.Old : Lot;
		}
		Made.Transfer = World.MakeTransfer(Env, {{Milk, Wanted}});
		const FRecordset Transfer = Env["stock.picking"].Browse({Made.Transfer});
		Base::Write(Transfer.Related("move_ids"), Env.Vals({{"location_dest_id", FValue::Ref(To)}}));
		Base::Write(Transfer, Env.Vals({{"location_dest_id", FValue::Ref(To)}}));
		Transfer.Related("move_ids").Call(Stock::ConfirmMoves);
		// Held back while the lot was good: its day came since.
		const auto Day = [](double Days)
		{ return IsSame(Days, 0) ? FValue() : FValue(Now().AddDays(Days)); };
		const FRecordset Old = Env["stock.lot"].Browse({Made.Old});
		Base::Write(Old, Env.Vals({{"expiration_date", Day(Expires)}}));
		Base::Write(Old, Env.Vals({{"removal_date", Day(Removed)}}));
		return Made;
	}
} // namespace StockBackorderWorld
