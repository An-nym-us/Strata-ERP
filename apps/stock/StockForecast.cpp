// The forecast of a product (StockForecast.h). The database adds up what is there and what open moves bring and take on each
// day; the days in between are filled in here, a year of them at the most.
#include "StockForecast.h"
#include "StockEngineParts.h"
#include "StockLots.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockMoves.h"
#include "stock/StockScreens.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <json.hpp>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	// The chart draws no more bars than this: a longer time has several days in one.
	constexpr size_t MostBars = 31;
	// How often the reading starts again when stock is moved while it reads.
	constexpr int MostTries = 5;

	constexpr auto ForecastLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"product_id", "product.product"}, {"warehouse_id", "stock.warehouse"}});

	// How much on each day.
	using FByDay = std::map<FDateValue, double>;
	// What open moves bring into the places counted (first), and what they take out of them (second).
	using FPlanned = std::pair<FByDay, FByDay>;

	// The day it is where the user is, as their screens say (`tz` in the context), else in UTC.
	FDateValue TodayOf(const FEnv& Env)
	{
		const FValue Zone = Env.Context("tz");
		if (Zone.IsNull() || Zone.AsStr().empty())
		{
			return Today();
		}
		const auto Moment = std::chrono::locate_zone(Zone.AsStr())->to_local(std::chrono::system_clock::now()); // a zone that is none was refused when the moves were read
		return FDateValue{std::chrono::floor<FDays>(Moment).time_since_epoch().count()};
	}

	FPlanned MovesByDay(const FRecordset& Product)
	{
		const FEnv Env = Product.Env();
		const FDomain Mine = FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Product.Id())}} && Stock::OpenMoves();
		const FDomain From = Stock::InPlacesCounted(Env, "location_id");
		const FDomain To = Stock::MeantForPlacesCounted(Env);
		// access: the record rules of stock.move, as the reader
		const auto Crossing = [&](const FDomain& Which)
		{
			FByDay Days;
			for (const std::vector<FValue>& Row : Env["stock.move"].ReadGroup(Mine && Which, {"date:day"}, {"product_qty:sum"}))
			{
				Days[Row.at(0).AsDatetime().Date()] = Row.at(1).AsFloat();
			}
			return Days;
		};
		return {Crossing(To && FDomain::Not(From)), Crossing(From && FDomain::Not(To))}; // a move that starts and ends in the places counted brings and takes nothing
	}

	// What is there and what is planned, of one moment: read before and after the stock, the moves are the same only when
	// none was done in between, which would be counted twice or not at all.
	std::pair<double, FPlanned> ReadTogether(const FRecordset& Product)
	{
		for (int Try = 0; Try < MostTries; ++Try)
		{
			FPlanned Planned = MovesByDay(Product);
			std::map<st_id, Stock::FFigures> Figures = Stock::FiguresOf(Product);
			if (MovesByDay(Product) == Planned)
			{
				return {Figures[Product.Id()].OnHand, std::move(Planned)};
			}
		}
		throw FError(LOCTEXT("ForecastMoving", "Stock is being moved faster than it can be read. Ask again.")); // untested: only when five readings in a row are each overtaken by a move
	}

	double SumOf(const FByDay& Days) noexcept
	{
		double Sum = 0;
		for (const auto& [Day, Quantity] : Days)
		{
			Sum += Quantity;
		}
		return Sum;
	}
	// How much on a day; on the first one with all that is late, which happens then at the earliest.
	double AmountOn(const FByDay& Days, const FDateValue& Day, bool bFirst)
	{
		if (bFirst)
		{
			return SumOf(FByDay(Days.begin(), Days.upper_bound(Day)));
		}
		const auto Found = Days.find(Day);
		return Found == Days.end() ? 0.0 : Found->second;
	}
	const char* ToneOf(double Least) noexcept
	{
		if (Least < -QuantityStep / 2)
		{
			return "danger";
		}
		return Least < QuantityStep / 2 ? "warning" : "info";
	}
} // namespace

// speed: two grouped queries for one product; whoever asks of many asks for each
FValue FStockProductFigures::DayBelow_Implementation(double Least, FValue Until)
{
	EnsureOne();
	const auto [Coming, Going] = MovesByDay(*this);
	FByDay Changes = Coming;
	for (const auto& [Day, Quantity] : Going)
	{
		Changes[Day] -= Quantity;
	}
	double Left = Stock::FiguresOf(*this)[Id()].OnHand;
	for (const auto& [Day, Change] : Changes)
	{
		if (Day > Until.AsDate())
		{
			break;
		}
		Left += Change;
		if (Left < Least - (QuantityStep / 2))
		{
			return {Day};
		}
	}
	return {};
}

FRecordset FStockForecast::CheckOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, ForecastLinks);
	return Super(Vals);
}

bool FStockForecast::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RequireGivenSeen(Env(), Vals, ForecastLinks);
	return Super(Vals);
}

void FStockForecast::ComputeBars_Implementation()
{
	for (const FStockForecast& Forecast : *this)
	{
		const FRecordset Days = Forecast.Related("line_ids");
		const size_t InOne = (Days.Num() + MostBars - 1) / MostBars;
		nlohmann::json Drawn = nlohmann::json::array();
		for (size_t First = 0; First < Days.Num(); First += InOne)
		{
			double Least = Days[NumberAs<uint32_t>(First)].Get("balance").AsFloat();
			for (size_t At = First + 1; At < std::min<size_t>(First + InOne, Days.Num()); ++At)
			{
				Least = std::min(Least, Days[NumberAs<uint32_t>(At)].Get("balance").AsFloat());
			}
			const char* const Tone = ToneOf(Least);
			Drawn.push_back({{"label", Days[NumberAs<uint32_t>(First)].Get("date").AsDate().ToString()}, {"value", Least}, {"tone", Tone}});
		}
		Forecast.Bars = Drawn.dump();
	}
}

void FStockForecast::ComputeChanges_Implementation()
{
	for (const FStockForecast& Forecast : *this)
	{
		Forecast.ChangeIds = Forecast.Related("line_ids").Filtered([](const FRecordset& Day)
		{ return !IsAboutZero(Day.Get("incoming_qty").AsFloat()) || !IsAboutZero(Day.Get("outgoing_qty").AsFloat()); });
	}
}

void FStockForecast::WorkOut_Implementation()
{
	EnsureOne();
	RequireSeen(*this);
	Env()["stock.quant"].CheckAccess(EPerm::Read);
	Env()["stock.move"].CheckAccess(EPerm::Read);
	const FRecordset Product = Related("product_id");
	RequireSeen(Product);
	RequireSeen(Related("warehouse_id"));
	if (!CountsProduct(Product.Sudo())) // how it is stored is kept from the reader by a switch
	{
		throw FError(FLocText::Format(LOCTEXT("ForecastNotCounted", "{0} is not counted, so there is always enough of it and nothing to forecast."), Base::DisplayName(Product)));
	}
	std::pair<double, FPlanned> Read;
	{
		const FContextScope Where = Env().WithContext({{"warehouse_id", Get("warehouse_id")}, {"location", FValue()}});
		Read = ReadTogether(Product);
	}
	const double OnHandNow = Read.first;
	const auto& [Coming, Going] = Read.second;
	const FDateValue First = TodayOf(Env());
	const int64_t Ahead = std::stoll(std::string(Get("days_ahead").AsStr()));
	double There = OnHandNow;
	double Least = 0;
	std::optional<FDateValue> NothingLeft;
	std::vector<FVals> Lines;
	for (int64_t Later = 0; Later <= Ahead; ++Later)
	{
		const FDateValue Day = First + Later;
		const double Comes = AmountOn(Coming, Day, Later == 0);
		const double Goes = AmountOn(Going, Day, Later == 0);
		There = RoundTo(There + Comes - Goes, QuantityStep);
		Least = Later == 0 ? There : std::min(Least, There);
		if (!NothingLeft && There < QuantityStep / 2)
		{
			NothingLeft = Day;
		}
		Lines.push_back(Env().Vals({{"forecast_id", FValue::Ref(Id())}, {"date", FValue(Day)}, {"incoming_qty", FValue(Comes)}, {"outgoing_qty", FValue(Goes)}, {"balance", FValue(There)}}));
	}
	const double In = SumOf(Coming);
	const double Out = SumOf(Going);
	Env().Atomic([&]
	{
		Base::Unlink(Related("line_ids"));
		Env()["stock.forecast.line"].CreateMany(Lines);
		Base::Write(*this, Env().Vals({{"worked_out_at", FValue(Now())}, {"quantity_on_hand", FValue(OnHandNow)}, {"incoming_qty", FValue(In)}, {"outgoing_qty", FValue(Out)}, {"virtual_available", FValue(RoundTo(OnHandNow + In - Out, QuantityStep))}, {"lowest_quantity", FValue(Least)}, {"runs_out_on", NothingLeft ? FValue(*NothingLeft) : FValue()}}));
	});
}

void FForecastOfProduct::ComputeCountsStock_Implementation()
{
	for (const FForecastOfProduct& Product : *this)
	{
		Product.CountsStock = CountsProduct(Product.Sudo());
	}
}

FVals FForecastOfProduct::OpenForecast_Implementation()
{
	EnsureOne();
	RequireSeen(*this);
	const FRecordset Forecast = Base::Create(Env()["stock.forecast"], Env().Vals({{"product_id", FValue::Ref(Id())}, {"warehouse_id", Env().Context("warehouse_id")}}));
	Forecast.Call(Stock::WorkOutForecast);
	return Env().Vals({{"type", "ir.actions.act_window"}, {"name", Env().Hold(LOCTEXT("ForecastTitle", "Forecast").ToString())}, {"res_model", "stock.forecast"}, {"view_mode", "form"}, {"target", "current"}, {"res_id", Forecast.Id()}});
}

#undef LOCTEXT_NAMESPACE
