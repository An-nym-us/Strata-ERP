// The world the stock engine's tests start from (StockEngineTests.cpp, StockEngineRulesTests.cpp): a warehouse, two
// products, moves of them made as the system, and two who work at once.
#pragma once

#include "basics/WithoutThrowing.h"
#include "worlds/StockWorld.h"

#include <stock/StockMoves.h>

#include <libpq-fe.h>

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace StockEngineWorld
{
	using namespace Strata;

	// A warehouse and a product, and moves of it made as the system. Lots and packages are switched on.
	struct FEngineWorld : FLocationWorld
	{
		st_id Warehouse = 0, Shelf = 0, Output = 0, Vendors = 0, Customers = 0, Receipts = 0, Deliveries = 0, Product = 0, Desk = 0, Units = 0;

		FEngineWorld() noexcept(false)
		{
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Made = Base::Search(Env["stock.warehouse"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Env.Ref("base.main_company").Id())}}); // the one it has from the start
				Base::Write(Made, Env.Vals({{"name", "Hub"}, {"code", "HUB"}}));
				Warehouse = Made.Id();
				Company = Made.Related("company_id").Id();
				Shelf = Made.Related("lot_stock_id").Id();
				Receipts = Made.Related("in_type_id").Id();
				Deliveries = Made.Related("out_type_id").Id();
				Vendors = Env.Ref("stock.stock_location_suppliers").Id();
				Customers = Env.Ref("stock.stock_location_customers").Id();
				Product = Base::Create(Env["product.product"], Env.Vals({{"name", "Lamp"}})).Id();
				Desk = Base::Create(Env["product.product"], Env.Vals({{"name", "Desk"}})).Id();
				Units = Env["product.product"].Browse({Product}).Related("uom_id").Id();
				Output = Base::Create(Env["stock.location"], Env.Vals({{"name", "Output"}, {"usage", "internal"}, {"company_id", FValue::Ref(Company)}, {"location_id", FValue::Ref(Made.Related("view_location_id").Id())}})).Id();
				Env.Commit();
			});
			SwitchParts({{"group_stock_production_lot", true}, {"group_tracking_lot", true}});
		}
		FEngineWorld(const FEngineWorld&) = delete;
		FEngineWorld& operator=(const FEngineWorld&) = delete;
		FEngineWorld(FEngineWorld&&) = delete;
		FEngineWorld& operator=(FEngineWorld&&) = delete;
		~FEngineWorld() = default;
		// A move of `Quantity` of a product (the lamp when none; in `Unit`, the product's own when none) between two places,
		// by an operation (none: 0), of a company (the user's when none).
		st_id MakeMove(const FEnv& Env, st_id From, st_id To, st_id Operation, double Quantity, st_id Unit = 0, st_id Item = 0, st_id OfCompany = 0) const
		{
			const FRecordset Made = Env["product.product"].Browse({(Item != 0) ? Item : Product});
			FVals Vals = Env.Vals({{"product_id", FValue::Ref(Made.Id())}, {"uom_id", FValue::Ref((Unit != 0) ? Unit : Made.Related("uom_id").Id())}, {"product_uom_qty", FValue(Quantity)}, {"location_id", FValue::Ref(From)}, {"location_dest_id", FValue::Ref(To)}, {"picking_type_id", (Operation != 0) ? FValue::Ref(Operation) : FValue()}, {"date", FValue(Now())}});
			if (OfCompany != 0)
			{
				Vals.Set("company_id", FValue::Ref(OfCompany));
			}
			return Base::Create(Env["stock.move"], Vals).Id();
		}
		// A move of the other company, South, between two places, by no operation.
		[[nodiscard]] st_id MakeSouthMove(const FEnv& Env, st_id From, st_id To, double Quantity) const
		{
			return MakeMove(Env, From, To, 0, Quantity, 0, 0, South);
		}
		// Brings `Quantity` of a product (the lamp when none) from a vendor onto a place (the shelf when none), done in
		// one step from draft, and committed.
		void Receive(double Quantity, st_id Item = 0, st_id Place = 0) const
		{
			AsSystem([&](FEnv& Env)
			{
				Env["stock.move"].Browse({MakeMove(Env, Vendors, Place ? Place : Shelf, Receipts, Quantity, 0, Item)}).Call(Stock::FinishMoves, false);
				Env.Commit();
			});
		}
		// A transfer made by hand, with draft moves of `Quantity` of each product, from the shelf to the customers.
		[[nodiscard]] st_id MakeTransfer(const FEnv& Env, std::initializer_list<std::pair<st_id, double>> Lines, std::string_view Name = "/") const
		{
			const st_id Made = Base::Create(Env["stock.picking"], Env.Vals({{"name", Name}, {"picking_type_id", FValue::Ref(Deliveries)}, {"location_id", FValue::Ref(Shelf)}, {"location_dest_id", FValue::Ref(Customers)}})).Id();
			for (const auto& [Item, Quantity] : Lines)
			{
				Base::Write(Env["stock.move"].Browse({MakeMove(Env, Shelf, Customers, Deliveries, Quantity, 0, Item)}), Env.Vals({{"picking_id", FValue::Ref(Made)}}));
			}
			return Made;
		}
		// A line of a move made by hand, taking `Quantity` of its product from a place.
		static FRecordset MakeLine(const FEnv& Env, const FRecordset& Move, st_id Place, double Quantity)
		{
			return Base::Create(Env["stock.move.line"], Env.Vals({{"move_id", FValue::Ref(Move.Id())}, {"picking_id", Move.Get("picking_id")}, {"company_id", Move.Get("company_id")}, {"product_id", Move.Get("product_id")}, {"uom_id", FValue::Ref(Move.Related("product_id").Related("uom_id").Id())}, {"quantity", FValue(Quantity)}, {"location_id", FValue::Ref(Place)}, {"location_dest_id", Move.Get("location_dest_id")}}));
		}
		// Another warehouse, of this company (Far) or of `OfCompany`: its stock place.
		[[nodiscard]] static st_id MakeOtherWarehouse(st_id OfCompany = 0)
		{
			st_id Stock = 0;
			AsSystem([&](FEnv& Env)
			{
				FVals Vals = Env.Vals({{"name", OfCompany ? "Away" : "Far"}, {"code", OfCompany ? "AWAY" : "FAR"}});
				if (OfCompany)
				{
					Vals.Set("company_id", FValue::Ref(OfCompany));
				}
				Stock = Base::Create(Env["stock.warehouse"], Vals).Related("lot_stock_id").Id();
				Env.Commit();
			});
			return Stock;
		}
		// Brings `Quantity` of the lamp onto a place of the other company, South, done as the system, and committed.
		void ReceiveSouth(double Quantity, st_id Place) const
		{
			AsSystem([&](FEnv& Env)
			{
				Env["stock.move"].Browse({MakeSouthMove(Env, Vendors, Place, Quantity)}).Call(Stock::FinishMoves, false);
				Env.Commit();
			});
		}
		// A shelf of the warehouse's company under the main one.
		[[nodiscard]] st_id MakePlace(const FEnv& Env, std::string_view Name) const
		{
			return Base::Create(Env["stock.location"], Env.Vals({{"name", Name}, {"usage", "internal"}, {"company_id", FValue::Ref(Company)}, {"location_id", FValue::Ref(Shelf)}})).Id();
		}
		// Sends `Quantity` of a product from a place that has less of it to the customers: what is there goes below zero.
		void SendBelowZero(const FEnv& Env, st_id Place, double Quantity, st_id Item = 0, st_id OfCompany = 0) const
		{
			Base::Write(Env["stock.location"].Browse({Place}), Env.Vals({{"allow_negative", true}}));
			const FRecordset Move = Env["stock.move"].Browse({MakeMove(Env, Place, Customers, 0, Quantity, 0, Item, OfCompany)});
			Move.Call(Stock::ConfirmMoves);
			Base::Unlink(Move.Related("move_line_ids"));
			Base::Write(MakeLine(Env, Move, Place, Quantity), Env.Vals({{"picked", true}}));
			Move.Call(Stock::FinishMoves, false);
		}
		// The deliveries reserve only when asked (or at confirmation, as made).
		void ReserveDeliveriesByHand(const FEnv& Env) const
		{
			Base::Write(Env["stock.picking.type"].Browse({Deliveries}), Env.Vals({{"reservation_method", "manual"}}));
		}
		// On hand and held back on the shelf, as the quants say.
		static std::pair<double, double> OnShelf(const FEnv& Env, st_id Place, st_id Item)
		{
			double OnHand = 0;
			double Held = 0;
			for (const FRecordset&& Quant : Base::Search(Env["stock.quant"], FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Item)}, {.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Place)}}))
			{
				OnHand += Quant.Get("quantity").AsFloat();
				Held += Quant.Get("reserved_quantity").AsFloat();
			}
			return {OnHand, Held};
		}
		[[nodiscard]] std::pair<double, double> OnShelf(const FEnv& Env) const
		{
			return OnShelf(Env, Shelf, Product);
		}
	};

	// Runs `Step` in the engine as one user, past the server's checks; nothing of it is kept.
	inline void AsUser(st_id User, const std::function<void(FEnv&)>& Step)
	{
		const Host::FEnvPtr Handle = Host::NewEnvAs(User);
		FEnv Env(Handle.get());
		Step(Env);
		Env.Rollback();
	}

	inline std::string StateOf(const FRecordset& One)
	{
		return std::string(One.Get("state").AsStr());
	}
	// What the engine says when a step reaches a record the user may not read, naming none (RequireSeen).
	inline constexpr const char* OutOfReach = "This step works on records that do not exist, or that you may not read.";
	// The words a step was refused in, or nothing.
	inline std::string RefusalOf(const std::function<void()>& Step)
	{
		try
		{
			Step();
		}
		catch (const std::exception& Error)
		{
			return Error.what();
		}
		return "";
	}

	// Mine does its step and keeps it uncommitted while Theirs does its own. When Theirs is to wait for Mine, Mine commits
	// only once it is seen waiting (on PostgreSQL), however slow the computer, and a Theirs that ended without waiting
	// fails the test; else Theirs must end before Mine commits. The end must be the same as one after the other. Gives
	// what Theirs was refused, if anything. Each is the system's, or of the user given (`TheirsAs`, `MineAs`).
	inline std::string AtOnce(const std::function<void(FEnv&)>& MineStep, const std::function<void(FEnv&)>& TheirsStep, bool bTheirsWaits = true, st_id TheirsAs = 0, st_id MineAs = 0)
	{
		const Host::FEnvPtr MineHandle = (MineAs != 0) ? Host::NewEnvAs(MineAs) : Host::NewEnv();
		const Host::FEnvPtr TheirsHandle = (TheirsAs != 0) ? Host::NewEnvAs(TheirsAs) : Host::NewEnv();
		FEnv Mine(MineHandle.get());
		FEnv Theirs(TheirsHandle.get());
		MineStep(Mine);
		std::string Refused;
		std::atomic<bool> bTheirsDone = false;
		std::thread Later([&]
		{
			try
			{
				TheirsStep(Theirs);
				Theirs.Commit();
			}
			catch (const std::exception& Error)
			{
				Refused = Error.what();
				Theirs.Rollback();
			}
			bTheirsDone = true;
		});
		// In memory nobody is asked who waits (the engine agent is adding it): Mine commits at once, and only the end is
		// checked, as one after the other.
		if (OnPostgres() || !bTheirsWaits)
		{
			CHECK(Becomes([&]
			{ return bTheirsDone || (bTheirsWaits && SomeoneWaitsForALock(Program().Opened)); }));
			CHECK(!bTheirsWaits || !bTheirsDone);
		}
		Mine.Commit(); // let go even when a check failed, so that Theirs ends
		Later.join();
		return Refused;
	}

	// One who keeps rows of the test's tables on a PostgreSQL connection of its own, outside the engine, as a step of the
	// engine keeps them: a test stands between two of the engine's locks this way, without pausing it.
	class FRowKeeper
	{
	public:
		FRowKeeper() noexcept(false)
			: Connection(PQconnectdb(Program().Postgres.c_str()), &PQfinish)
		{
			const size_t From = Program().Opened.find('[');
			const size_t To = Program().Opened.find(']');
			const std::string Schema = Program().Opened.substr(From + 1, To - From - 1);
			CHECK(Ask("SELECT set_config('search_path', $1, false)", {Schema.c_str()}).empty());
			CHECK(Ask("BEGIN").empty());
		}
		~FRowKeeper()
		{
			Core::WithoutThrowing("giving up the kept rows", [this]
			{ Ask("ROLLBACK"); });
		}
		FRowKeeper(const FRowKeeper&) = delete;
		FRowKeeper(FRowKeeper&&) = delete;
		FRowKeeper& operator=(const FRowKeeper&) = delete;
		FRowKeeper& operator=(FRowKeeper&&) = delete;
		// Keeps the row of the table (one of the stock tables, named by the test), waiting for whoever has it. Gives what
		// PostgreSQL refused, if anything: a circle of waits it ended by refusing this one.
		std::string Keep(const char* Table, st_id Id)
		{
			// As LockForChange takes it. The stronger FOR UPDATE, which only a deletion takes, also waits for those who merely name the row.
			const std::string Asked = "SELECT id FROM " + std::string(Table) + " WHERE id = $1 FOR NO KEY UPDATE";
			const std::string Text = std::to_string(Id);
			return Ask(Asked.c_str(), {Text.c_str()});
		}
		void Commit()
		{
			CHECK(Ask("COMMIT").empty());
		}

	private:
		std::string Ask(const char* Question, const std::vector<const char*>& Values = {})
		{
			const std::unique_ptr<PGresult, decltype(&PQclear)> Answer(PQexecParams(Connection.get(), Question, NumberAs<int>(Values.size()), nullptr, Values.data(), nullptr, nullptr, 0), &PQclear);
			const ExecStatusType Status = PQresultStatus(Answer.get());
			return Status == PGRES_TUPLES_OK || Status == PGRES_COMMAND_OK ? std::string() : std::string(PQerrorMessage(Connection.get()));
		}
		std::unique_ptr<PGconn, decltype(&PQfinish)> Connection;
	};

	// On PostgreSQL: the keeper keeps the row `First`, Mine's step runs until it waits for it, then the keeper asks for
	// `Second`, as another step would that keeps the rows in that order. Two who keep one order never wait in a circle: the
	// keeper gets `Second` and both end. In memory, where nobody keeps rows, Mine's step runs alone. Gives what the keeper
	// was refused and what Mine was, if anything.
	inline std::pair<std::string, std::string> StandBetween(std::pair<const char*, st_id> First, const std::function<void(FEnv&)>& MineStep, std::pair<const char*, st_id> Second)
	{
		std::string Refused;
		std::atomic<bool> bMineDone = false;
		const auto RunMine = [&]
		{
			const Host::FEnvPtr Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			try
			{
				MineStep(Env);
				Env.Commit();
			}
			catch (const std::exception& Error)
			{
				Refused = Error.what();
				Env.Rollback();
			}
			bMineDone = true;
		};
		if (!OnPostgres())
		{
			RunMine();
			return {"", Refused};
		}
		FRowKeeper Keeper;
		CHECK(Keeper.Keep(First.first, First.second).empty());
		std::thread Mine(RunMine);
		CHECK(Becomes([&]
		{ return bMineDone || SomeoneWaitsForALock(Program().Opened); }));
		CHECK(!bMineDone); // Mine waited for the keeper
		const std::string KeeperRefused = Keeper.Keep(Second.first, Second.second);
		Keeper.Commit();
		Mine.join();
		return {KeeperRefused, Refused};
	}

	// A step of one move, for AtOnce.
	inline std::function<void(FEnv&)> StepOn(const TMethod<void()>& Method, st_id Move)
	{
		return [&Method, Move](FEnv& Env)
		{ Env["stock.move"].Browse({Move}).Call(Method); };
	}
	inline std::function<void(FEnv&)> FinishOne(st_id Move)
	{
		return [Move](FEnv& Env)
		{ Env["stock.move"].Browse({Move}).Call(Stock::FinishMoves, false); };
	}
	inline std::function<void(FEnv&)> ValidateThem(const std::vector<st_id>& Transfers)
	{
		return [Several = std::vector<st_id>(Transfers)](FEnv& Env)
		{ Env["stock.picking"].Browse(Several).Call(Stock::ValidateTransfer); };
	}
} // namespace StockEngineWorld
