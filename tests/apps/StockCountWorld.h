// The world the tests of counts start from (StockCountTests.cpp, StockCountSecrecyTests.cpp): the engine's, with counts
// made, counted and posted the way the browser asks for it.
#pragma once

#include "StockEngineWorld.h"

#include <stock/StockCompany.h>
#include <stock/StockCorrect.h>
#include <stock/StockCount.h>

namespace StockCountWorld
{
	using namespace Strata;
	using namespace StockEngineWorld;

	struct FCountWorld : FEngineWorld
	{
		FCountWorld() = default;
		FCountWorld(const FCountWorld&) = delete;
		FCountWorld& operator=(const FCountWorld&) = delete;
		FCountWorld(FCountWorld&&) = delete;
		FCountWorld& operator=(FCountWorld&&) = delete;
		~FCountWorld() = default;

		// What a request answered: its refusal, or nothing.
		static std::string Refusal(const FRemote& Answer)
		{
			return Answer.Status == 200 ? std::string() : Answer.Body.dump();
		}
		// A record made by a request, which must be allowed.
		static st_id Create(const Server::FHeaders& Who, const char* Model, const FJsonDoc& Values)
		{
			const FRemote Answer = On(Who, Model, "create", FJsonDoc{{"values", Values}});
			CHECK_EQ(Refusal(Answer), std::string());
			return Answer.Body.value("id", st_id{0});
		}
		// A count of the whole warehouse, with what is said beside it, started unless told otherwise.
		[[nodiscard]] st_id Count(const Server::FHeaders& Who, FJsonDoc Values = FJsonDoc::object(), bool bStart = true) const
		{
			Values["warehouse_id"] = Warehouse;
			const st_id Made = Create(Who, "stock.count", Values);
			if (bStart)
			{
				CHECK_EQ(Press(Who, "stock.count", Made, "action_start"), std::string());
			}
			return Made;
		}
		static std::string Press(const Server::FHeaders& Who, const char* Model, st_id Id, const char* Button)
		{
			return Refusal(On(Who, Model, std::string("call/") + Button, FJsonDoc{{"ids", {Id}}}));
		}
		// What a button said, for one that is allowed.
		static std::string Said(const Server::FHeaders& Who, const char* Model, st_id Id, const char* Button)
		{
			const FRemote Answer = On(Who, Model, std::string("call/") + Button, FJsonDoc{{"ids", {Id}}});
			CHECK_EQ(Refusal(Answer), std::string());
			return Answer.Body.dump();
		}
		static std::string Write(const Server::FHeaders& Who, const char* Model, st_id Id, const FJsonDoc& Values)
		{
			return Refusal(On(Who, Model, "write", FJsonDoc{{"ids", {Id}}, {"values", Values}}));
		}
		// Writes down a number on a line, as typing it does.
		static std::string Type(const Server::FHeaders& Who, st_id Line, double Quantity)
		{
			return Write(Who, "stock.count.line", Line, {{"qty_counted", Quantity}});
		}
		static FJsonDoc Read(const Server::FHeaders& Who, const char* Model, st_id Id, const char* Field)
		{
			const FRemote Answer = On(Who, Model, "read", FJsonDoc{{"ids", {Id}}, {"fields", {Field}}});
			return Answer.Status == 200 && !Answer.Body["records"].empty() ? Answer.Body["records"][0].value(Field, FJsonDoc()) : FJsonDoc("refused");
		}
		// The line of a count for a product at a place (the lamp and the shelf when none); 0 when there is none.
		[[nodiscard]] st_id Line(st_id Count, st_id Item = 0, st_id Place = 0) const
		{
			st_id Found = 0;
			AsSystem([&](FEnv& Env)
			{ Found = Base::Search(Env["stock.count.line"], FDomain{{.Field = "count_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Count)}, {.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Item ? Item : Product)}, {.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Place ? Place : Shelf)}}).Id(); });
			return Found;
		}
		static std::string State(st_id Count)
		{
			std::string Is;
			AsSystem([&](FEnv& Env)
			{ Is = StateOf(Env["stock.count"].Browse({Count})); });
			return Is;
		}
		// Every count that is still open is cancelled: packages are not switched while something is counted.
		static void CancelCounts()
		{
			AsSystem([&](FEnv& Env)
			{
				for (const FRecordset&& Count : Base::Search(Env["stock.count"], FDomain::In("state", {"in_progress", "to_approve"})))
				{
					CHECK(!Count.CallDynamic("action_cancel").IsNull());
				}
				Env.Commit();
			});
		}
		// On hand of a product at a place (the lamp on the shelf when none), as the quants say.
		[[nodiscard]] double Stock(st_id Item = 0, st_id Place = 0) const
		{
			double OnHand = 0;
			AsSystem([&](FEnv& Env)
			{ OnHand = OnShelf(Env, Place ? Place : Shelf, Item ? Item : Product).first; });
			return OnHand;
		}
		// Takes `Quantity` of the lamp off the shelf to a customer, done.
		void Send(double Quantity) const
		{
			AsSystem([&](FEnv& Env)
			{
				Env["stock.move"].Browse({MakeMove(Env, Shelf, Customers, Deliveries, Quantity)}).Call(Stock::FinishMoves, false);
				Env.Commit();
			});
		}
		// A transfer of `Quantity` of the lamp from the shelf to a customer, done: one that can be corrected.
		st_id Deliver(double Quantity) const
		{
			st_id Made = 0;
			AsSystem([&](FEnv& Env)
			{
				Made = MakeTransfer(Env, {{Product, Quantity}});
				Env["stock.picking"].Browse({Made}).Call(Stock::ValidateTransfer);
				Env.Commit();
			});
			return Made;
		}
		// A correction, not made yet, of what a done transfer of one product says it moved.
		static st_id BeginCorrection(st_id Transfer, double Quantity)
		{
			st_id Made = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Correction = Base::Create(Env["stock.correction"], Env.Vals({{"picking_id", FValue::Ref(Transfer)}, {"reason", "Written down wrong"}}));
				Base::Write(Correction.Related("line_ids"), Env.Vals({{"quantity", FValue(Quantity)}}));
				Made = Correction.Id();
				Env.Commit();
			});
			return Made;
		}
		// Corrects it, with an answer when its goods were counted since.
		template <class ButtonType = TMethod<FVals()>>
		static void Correct(st_id Transfer, double Quantity, const ButtonType& How = Stock::ValidateCorrection)
		{
			const st_id Correction = BeginCorrection(Transfer, Quantity);
			AsSystem([&](FEnv& Env)
			{
				Env["stock.correction"].Browse({Correction}).Call(How);
				Env.Commit();
			});
		}
		// Changes records as the system, kept.
		static void Set(const char* Model, st_id Id, FStockValues Values)
		{
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env[Model].Browse({Id}), Env.Vals(Values));
				Env.Commit();
			});
		}
		// A step on one record, to be done at once with another (AtOnce): a button, and a number typed on a line.
		static std::function<void(FEnv&)> PressOn(const char* Model, st_id Id, const char* Button)
		{
			return [Model, Id, Button](FEnv& Env)
			{
				Env[Model].Browse({Id}).CallDynamic(Button);
			};
		}
		static std::function<void(FEnv&)> TypeOn(st_id Line, double Quantity)
		{
			return [Line, Quantity](FEnv& Env)
			{
				Base::Write(Env["stock.count.line"].Browse({Line}), Env.Vals({{"qty_counted", FValue(Quantity)}}));
			};
		}
		// The moves that adjusted stock for a count.
		static size_t Adjustments(st_id Count)
		{
			size_t Moves = 0;
			AsSystem([&](FEnv& Env)
			{ Moves = Base::Search(Env["stock.move"], FDomain{{.Field = "origin_model", .OperatorCode = ST_EQ, .Value = "stock.count"}, {.Field = "origin_id", .OperatorCode = ST_EQ, .Value = Count}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}}).Num(); });
			return Moves;
		}
		// What must hold of all stock after every step, worked out from what is stored alone: nothing holds back more than it
		// has, nothing is below zero, and each quant is the sum of the lines done.
		static void StockAddsUp()
		{
			AsSystem([&](FEnv& Env)
			{
				std::map<std::pair<st_id, st_id>, double> Moved;
				for (const FRecordset&& Line : Base::Search(Env["stock.move.line"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}}))
				{
					const st_id Item = Line.Related("product_id").Id();
					Moved[{Item, Line.Related("location_id").Id()}] -= Line.Get("quantity_product_uom").AsFloat();
					Moved[{Item, Line.Related("location_dest_id").Id()}] += Line.Get("quantity_product_uom").AsFloat();
				}
				std::map<std::pair<st_id, st_id>, double> OnHand;
				for (const FRecordset&& Quant : Base::Search(Env["stock.quant"], FDomain()))
				{
					const double Quantity = Quant.Get("quantity").AsFloat();
					CHECK(Quantity >= 0);
					CHECK(Quant.Get("reserved_quantity").AsFloat() <= Quantity);
					OnHand[{Quant.Related("product_id").Id(), Quant.Related("location_id").Id()}] += Quantity;
				}
				for (const auto& [Key, Quantity] : OnHand)
				{
					CHECK(std::abs(Quantity - Moved[Key]) < 0.00001);
				}
			});
		}
	};
} // namespace StockCountWorld
