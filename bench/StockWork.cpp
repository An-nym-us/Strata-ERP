// Strata's Inventory on a lot of work: goods received, deliveries made, confirmed, reserved and shipped, and what is on hand
// and forecasted read, as a warehouse does it all day, only thousands of times. bench/odoo/bench_stock.py does the same in Odoo.
//
//   strata_stockwork <folder with the apps> [products, or 5000] [deliveries, or 2000] [trade]
//
// With "trade" the goods come by purchase orders and go by sales orders: requests made and confirmed, their goods received,
// quotations made and confirmed, their deliveries shipped.
//
// The connection comes from the environment variable STRATA_TEST_POSTGRES. The rows go in a schema of their own, which is
// left behind for a look. Each line says how long a step took and how much of that this program worked itself: the rest is
// waiting for PostgreSQL.
#include "Load.h"
#include "Strata/Base.h"
#include "Timing.h"

#include <Strata/Host.h>
#include <Strata/Model.h>
#include <basics/ChildProcess.h>
#include <basics/Text.h>
#include <basics/WithoutThrowing.h>
#include <purchase/Purchase.h>
#include <sale/Sale.h>
#include <stock/StockMoves.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#	include "basics/WindowsNames.h"
#else
#	include <ctime>
#endif

using namespace Strata;

namespace
{
	// How long this program has worked itself until now, on all processors together: waiting for PostgreSQL is no work.
	double SecondsWorked()
	{
#ifdef _WIN32
		FILETIME Began{};
		FILETIME Ended{};
		FILETIME InSystem{};
		FILETIME InProgram{};
		if (GetProcessTimes(GetCurrentProcess(), &Began, &Ended, &InSystem, &InProgram) == 0)
		{
			throw FFault("Windows does not say how long this program has worked");
		}
		const auto InSeconds = [](const FILETIME& Time) noexcept
		{ return ((static_cast<double>(Time.dwHighDateTime) * 4294967296.0) + static_cast<double>(Time.dwLowDateTime)) / 1e7; };
		return InSeconds(InSystem) + InSeconds(InProgram);
#else
		return static_cast<double>(std::clock()) / CLOCKS_PER_SEC;
#endif
	}

	constexpr int64_t LinesEach = 5;  // products of a delivery
	constexpr double Received = 1000; // pieces of each product
	constexpr int64_t AtOnce = 100;   // transfers to a call, and to a transaction
	inline constexpr TMethod<bool()> ConfirmTransfer{"action_confirm"};

	// What the work is done with: ids alone, as every step has an environment of its own.
	struct FPlaces
	{
		st_id Receipts = 0, Deliveries = 0, Shelf = 0, Vendors = 0, Customers = 0;
	};

	// Runs a step and says how long it took, with the part this program worked itself, and how many things a second that is.
	void Timed(const char* What, int64_t Things, const std::function<void()>& Step)
	{
		const double Began = Seconds();
		const double Worked = SecondsWorked();
		Step();
		const double Took = Seconds() - Began;
		std::cout << std::format("{};{};{:.3f};{:.3f}\n", What, Things, Took, SecondsWorked() - Worked) << std::flush;
	}

	// An environment of the administrator, as a person who logged in has it: what they may do is asked at every step.
	Host::FEnvPtr AsPerson()
	{
		return Host::NewEnvAs(2);
	}

	// Gives the ids to the body, some at a time, each time in an environment and a transaction of its own.
	void InParts(const std::vector<st_id>& Ids, const char* Model, const std::function<void(const FRecordset&)>& Body)
	{
		for (size_t From = 0; From < Ids.size(); From += AtOnce)
		{
			const Host::FEnvPtr Handle = AsPerson();
			const FEnv Env(Handle.get());
			Body(Env[Model].Browse(std::vector<st_id>(Ids.begin() + NumberAs<std::ptrdiff_t>(From), Ids.begin() + NumberAs<std::ptrdiff_t>(std::min(Ids.size(), From + AtOnce)))));
			Env.Commit();
		}
	}

	FPlaces FindPlaces()
	{
		const Host::FEnvPtr Handle = AsPerson();
		const FEnv Env(Handle.get());
		const FRecordset Warehouse = Base::Search(Env["stock.warehouse"], FDomain().Limit(1));
		const auto Linked = [&](const char* Link)
		{ return Warehouse.Related(Link).Id(); };
		return {.Receipts = Linked("in_type_id"), .Deliveries = Linked("out_type_id"), .Shelf = Linked("lot_stock_id"), .Vendors = Env.Ref("stock.stock_location_suppliers").Id(), .Customers = Env.Ref("stock.stock_location_customers").Id()};
	}

	std::vector<st_id> MakeProducts(int64_t Products)
	{
		std::vector<st_id> Made;
		for (int64_t From = 0; From < Products; From += 1000)
		{
			const Host::FEnvPtr Handle = AsPerson();
			const FEnv Env(Handle.get());
			std::vector<FVals> Many;
			for (int64_t Number = From; Number < std::min(Products, From + 1000); ++Number)
			{
				Many.push_back(Env.Vals({{"name", "Work " + std::to_string(Number)}, {"is_storable", true}}));
			}
			for (const st_id One : Env["product.product"].CreateMany(Many).Ids())
			{
				Made.push_back(One);
			}
			Env.Commit();
		}
		return Made;
	}

	struct FWanted
	{
		st_id Product = 0;
		double Quantity = 0;
	};

	// A transfer for each list of goods, from one place to another.
	std::vector<st_id> MakeTransfers(st_id Kind, st_id From, st_id To, const std::vector<std::vector<FWanted>>& Wanted)
	{
		std::vector<st_id> Made;
		for (size_t Start = 0; Start < Wanted.size(); Start += AtOnce)
		{
			const Host::FEnvPtr Handle = AsPerson();
			const FEnv Env(Handle.get());
			const size_t End = std::min(Wanted.size(), Start + AtOnce);
			std::vector<FVals> Heads; // values of its own for each: a transfer's number is written into them
			Heads.reserve(End - Start);
			for (size_t Number = Start; Number < End; ++Number)
			{
				Heads.push_back(Env.Vals({{"picking_type_id", FValue::Ref(Kind)}, {"location_id", FValue::Ref(From)}, {"location_dest_id", FValue::Ref(To)}}));
			}
			const FRecordset Transfers = Env["stock.picking"].CreateMany(Heads);
			std::vector<FVals> Moves;
			for (size_t Number = Start; Number < End; ++Number)
			{
				const st_id Transfer = Transfers.Ids().at(Number - Start);
				Made.push_back(Transfer);
				for (const FWanted& One : Wanted.at(Number))
				{
					Moves.push_back(Env.Vals({{"picking_id", FValue::Ref(Transfer)}, {"product_id", FValue::Ref(One.Product)}, {"product_uom_qty", One.Quantity}, {"location_id", FValue::Ref(From)}, {"location_dest_id", FValue::Ref(To)}, {"picking_type_id", FValue::Ref(Kind)}}));
				}
			}
			Env["stock.move"].CreateMany(Moves);
			Env.Commit();
		}
		return Made;
	}

	void Ship(const FRecordset& Transfers)
	{
		Base::Write(Transfers.Mapped("move_ids"), Transfers.Env().Vals({{"picked", true}}));
		Transfers.Call(Stock::ValidateTransfer);
	}

	// On hand, forecasted and free, of every product together.
	std::string ReadQuantities(const std::vector<st_id>& Products)
	{
		const Host::FEnvPtr Handle = AsPerson();
		const FEnv Env(Handle.get());
		double OnHand = 0;
		double Forecasted = 0;
		double Free = 0;
		for (const FRecordset&& One : Env["product.product"].Browse(Products))
		{
			OnHand += One.Get("qty_available").AsFloat();
			Forecasted += One.Get("virtual_available").AsFloat();
			Free += One.Get("free_qty").AsFloat();
		}
		return std::format("{:.0f} {:.0f} {:.0f}", OnHand, Forecasted, Free);
	}

	// What each of the receipts brings, and each of the deliveries takes: the same as in bench_stock.py.
	std::vector<std::vector<FWanted>> ToReceive(const std::vector<st_id>& Products)
	{
		std::vector<std::vector<FWanted>> Wanted;
		for (size_t Number = 0; Number < Products.size(); ++Number)
		{
			if (Number % LinesEach == 0)
			{
				Wanted.emplace_back();
			}
			Wanted.back().push_back({.Product = Products.at(Number), .Quantity = Received});
		}
		return Wanted;
	}
	std::vector<std::vector<FWanted>> ToDeliver(const std::vector<st_id>& Products, size_t Deliveries)
	{
		std::vector<std::vector<FWanted>> Wanted(Deliveries);
		for (size_t Number = 0; Number < Deliveries; ++Number)
		{
			for (size_t Line = 0; Line < LinesEach; ++Line)
			{
				Wanted.at(Number).push_back({.Product = Products.at(((Number * LinesEach) + (Line * 7)) % Products.size()), .Quantity = static_cast<double>(1 + ((Number + Line) % 5))});
			}
		}
		return Wanted;
	}

	void Measure(int64_t HowManyProducts, int64_t HowManyDeliveries)
	{
		const FPlaces Places = FindPlaces();
		std::vector<st_id> Products;
		std::vector<st_id> Receipts;
		std::vector<st_id> Deliveries;
		std::string Before;
		std::string After;
		const auto Confirm = [](const FRecordset& Some)
		{ Some.Call(ConfirmTransfer); };
		Timed("make products", HowManyProducts, [&]
		{ Products = MakeProducts(HowManyProducts); });
		Timed("make receipts, a product a line", HowManyProducts, [&]
		{ Receipts = MakeTransfers(Places.Receipts, Places.Vendors, Places.Shelf, ToReceive(Products)); });
		const auto Brought = NumberAs<int64_t>(Receipts.size());
		Timed("confirm receipts", Brought, [&]
		{ InParts(Receipts, "stock.picking", Confirm); });
		Timed("receive the goods", Brought, [&]
		{ InParts(Receipts, "stock.picking", Ship); });
		Timed("make deliveries", HowManyDeliveries, [&]
		{ Deliveries = MakeTransfers(Places.Deliveries, Places.Shelf, Places.Customers, ToDeliver(Products, NumberAs<size_t>(HowManyDeliveries))); });
		Timed("confirm deliveries", HowManyDeliveries, [&]
		{ InParts(Deliveries, "stock.picking", Confirm); });
		Timed("reserve deliveries", HowManyDeliveries, [&]
		{ InParts(Deliveries, "stock.picking", [](const FRecordset& Some)
		  { Some.Call(Stock::ReserveTransfer); }); });
		Timed("on hand, free and forecasted of every product", HowManyProducts, [&]
		{ Before = ReadQuantities(Products); });
		Timed("ship deliveries", HowManyDeliveries, [&]
		{ InParts(Deliveries, "stock.picking", Ship); });
		Timed("the same after shipping", HowManyProducts, [&]
		{ After = ReadQuantities(Products); });
		const Host::FEnvPtr Handle = AsPerson();
		const FEnv Env(Handle.get());
		const int64_t Done = Base::SearchCount(Env["stock.move"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}});
		const int64_t Open = Base::SearchCount(Env["stock.move"], FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}});
		std::cout << std::format("result: before {}, after {}, moves done {}, open {}\n", Before, After, Done, Open);
	}

	// Orders of the partner for these lists of goods, made as a transfer is; `Quantity` and `Price`: the fields of a line that say how much and for what.
	std::vector<st_id> MakeOrders(const std::string& Model, const char* Quantity, const char* Price, st_id Partner, const std::vector<std::vector<FWanted>>& Wanted)
	{
		std::vector<st_id> Made;
		for (size_t Start = 0; Start < Wanted.size(); Start += AtOnce)
		{
			const Host::FEnvPtr Handle = AsPerson();
			const FEnv Env(Handle.get());
			const size_t End = std::min(Wanted.size(), Start + AtOnce);
			std::vector<FVals> Heads;
			for (size_t Number = Start; Number < End; ++Number)
			{
				Heads.push_back(Env.Vals({{"partner_id", FValue::Ref(Partner)}}));
			}
			const std::vector<st_id> Orders = Env[Model].CreateMany(Heads).Ids();
			std::vector<FVals> Lines;
			for (size_t Number = Start; Number < End; ++Number)
			{
				for (const FWanted& One : Wanted.at(Number))
				{
					Lines.push_back(Env.Vals({{"order_id", FValue::Ref(Orders.at(Number - Start))}, {"product_id", FValue::Ref(One.Product)}, {Quantity, One.Quantity}, {Price, 2.0}}));
				}
			}
			Env[Model + ".line"].CreateMany(Lines);
			Made.insert(Made.end(), Orders.begin(), Orders.end());
			Env.Commit();
		}
		return Made;
	}

	void MeasureTrade(int64_t HowManyProducts, int64_t HowManyOrders)
	{
		std::vector<st_id> Products;
		std::vector<st_id> Requests;
		std::vector<st_id> Orders;
		st_id Partner = 0;
		const auto ShipTheirs = [](const FRecordset& Some)
		{ Ship(Some.Mapped("picking_ids")); };
		Timed("make products", HowManyProducts, [&]
		{ Products = MakeProducts(HowManyProducts); });
		{
			const Host::FEnvPtr Handle = AsPerson();
			const FEnv Env(Handle.get());
			Partner = Base::Create(Env["res.partner"], Env.Vals({{"name", "Work"}})).Id();
			Env.Commit();
		}
		Timed("make purchase requests, a product a line", HowManyProducts, [&]
		{ Requests = MakeOrders("purchase.order", "product_qty", "price_unit", Partner, ToReceive(Products)); });
		const auto Asked = NumberAs<int64_t>(Requests.size());
		Timed("confirm purchase orders", Asked, [&]
		{ InParts(Requests, "purchase.order", [](const FRecordset& Some)
		  { Some.Call(Purchase::ConfirmOrder); }); });
		Timed("receive their goods", Asked, [&]
		{ InParts(Requests, "purchase.order", ShipTheirs); });
		Timed("make quotations", HowManyOrders, [&]
		{ Orders = MakeOrders("sale.order", "product_uom_qty", "price", Partner, ToDeliver(Products, NumberAs<size_t>(HowManyOrders))); });
		Timed("confirm sales orders", HowManyOrders, [&]
		{ InParts(Orders, "sale.order", [](const FRecordset& Some)
		  { Some.Call(Sale::Confirm); }); });
		Timed("ship their deliveries", HowManyOrders, [&]
		{ InParts(Orders, "sale.order", ShipTheirs); });
		const Host::FEnvPtr Handle = AsPerson();
		const FEnv Env(Handle.get());
		double Bought = 0;
		double Sold = 0;
		for (const FRecordset&& Line : Base::Search(Env["purchase.order.line"], FDomain()))
		{
			Bought += Line.Get("qty_received").AsFloat();
		}
		for (const FRecordset&& Line : Base::Search(Env["sale.order.line"], FDomain()))
		{
			Sold += Line.Get("qty_delivered").AsFloat();
		}
		std::cout << std::format("result: received {:.0f}, delivered {:.0f}\n", Bought, Sold);
	}

	// Mounts the apps, opens a schema of its own and measures there, as the program's words say; what the program ends with.
	int MeasureAsAsked(const std::vector<std::string>& Words)
	{
		const Host::FProgramRun Run;
		const std::string Settings = Core::EnvironmentValue("STRATA_TEST_POSTGRES");
		const int64_t Products = Words.size() > 2 ? Core::WholeNumber(Words.at(2)).value_or(0) : 5000;
		const int64_t Deliveries = Words.size() > 3 ? Core::WholeNumber(Words.at(3)).value_or(0) : 2000;
		if (Settings.empty() || Words.size() < 2 || Products < LinesEach || Deliveries < 1)
		{
			std::cout << "strata_stockwork <folder with the apps> [products] [deliveries] [trade], with STRATA_TEST_POSTGRES set to libpq connection settings\n";
			return 2;
		}
		std::vector<std::string> Refused;
		Host::MountDir(Words.at(1), Refused);
		const bool bTrade = Words.size() > 4 && Words.at(4) == "trade";
		std::string Why;
		if (!OpenWithApps(Settings, SchemaOfThisRun("strata_work_"), {}, "stock") || (bTrade && !Host::Install({"sale", "purchase"}, Why)))
		{
			std::cout << Why << "\n";
			return 1;
		}
		std::cout << std::format("Strata; {} products, {} deliveries of {}\n", Products, Deliveries, LinesEach);
		return MeasureAndClose([Products, Deliveries, bTrade]
		{ (bTrade ? MeasureTrade : Measure)(Products, Deliveries); });
	}
} // namespace

int main(int ArgCount, const char* const* Args)
{
	int Ended = 1;
	Core::WithoutThrowing("measuring", [&]
	{ Ended = MeasureAsAsked(Core::WordsOfThisProgram(ArgCount, Args)); });
	return Ended;
}
