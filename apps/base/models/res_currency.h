// Currencies and their rates. Their methods that need a company are at the end of res_company.h, which this file brings in
// at its own end: each of the two needs the other.
#pragma once

#include <Strata/Model.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <memory>

namespace Strata
{

	struct FResCurrencyRate;
	struct FResCompany;

	namespace Detail
	{
		// What a second rate for one currency, company and day is told.
		inline constexpr const char* RateOnceText = "Only one rate per day per currency and company is allowed.";

		// A day given as a date value or as text, as a method called from outside may get it.
		inline FDateValue DayOf(const FValue& Given)
		{
			if (Given.IsNull())
			{
				return Today();
			}
			FDateValue Day = Given.AsDate();
			if (Given.Raw.type == ST_STR && !FDateValue::Parse(Given.AsStr(), Day))
			{
				throw FError("'" + std::string(Given.AsStr()) + "' is not a date; write it like 2026-12-31");
			}
			return Day;
		}

		// The decimals of the rounding factor itself: 0.01 has 2, 0.25 has 2, 0.125 has 3, 2.5 has 1 and 1 has 0.
		// Odoo 18's logarithm only gets powers of ten right (0.25 gives 1, 0.125 gives 1, 2.5 gives 0).
		inline int64_t DecimalsOfRounding(double Rounding)
		{
			std::array<char, 400> Text{}; // as FVal::Text(): the widest double written out in full
			const char* const End = std::to_chars(Text.data(), std::to_address(Text.end()), Rounding, std::chars_format::fixed).ptr;
			const std::string_view Written(Text.data(), NumberAs<size_t>(End - Text.data()));
			const size_t Point = Written.find('.');
			return Point == std::string_view::npos ? 0 : NumberAs<int64_t>(Written.size() - Point - 1);
		}
	} // namespace Detail

	// class Currency(models.Model):
	//     _name = 'res.currency'
	struct FResCurrency : TModel<FResCurrency>
	{
		STRATA_MODEL_CLASS(FResCurrency)
		static constexpr auto _name = "res.currency";
		static constexpr auto _description = "Currency";
		static constexpr auto _order = "active desc, name";

		FChar Name = Char("name").String("Currency").Size(3).Required().Help("Currency Code (ISO 4217)");
		FChar FullName = Char("full_name").String("Name");
		FChar Symbol = Char("symbol").Required().Help("Currency sign, to be used when printing amounts.");
		FFloat Rounding = Float("rounding").String("Rounding Factor").Digits(6).Default(0.01).Help("Amounts in this currency are rounded off to the nearest multiple of the rounding factor.");
		FInteger DecimalPlaces = Integer("decimal_places").Compute("_compute_decimal_places").Depends({"rounding"}).Store();
		FBoolean Active = Boolean("active").Default(true);
		FSelection Position = Selection("position", {{"after", "After Amount"}, {"before", "Before Amount"}}).Default("after").String("Symbol Position");
		FChar CurrencyUnitLabel = Char("currency_unit_label").String("Currency Unit");
		FChar CurrencySubunitLabel = Char("currency_subunit_label").String("Currency Subunit");
		TOne2many<FResCurrencyRate> RateIds = One2many("rate_ids", "res.currency.rate", "currency_id").String("Rates");
		// The rate in force for the company and day the work is being done for.
		FFloat Rate = Float("rate").String("Current Rate").Compute("_compute_current_rate").Depends({"rate_ids.rate", "rate_ids.name", "rate_ids.company_id"}).DependsContext({"company_id", "date"}).Help("The rate of the currency to the currency of rate 1.");

		FConstraint UniqueName = Unique("unique_name", {"name"}, "The currency code must be unique!");
		FConstraint RoundingGtZero = Check("rounding_gt_zero", FDomain{{.Field = "rounding", .OperatorCode = ST_GT, .Value = 0.0}}, "The rounding factor must be greater than 0!");

		// The rate in force on a day for a company: the newest one not after that
		// day, the company's own before one shared by all; 1 when there is none.
		[[nodiscard]] double RateOn(FDateValue Day, st_id Company) const;

		STRATA_METHOD("_compute_decimal_places", ComputeDecimalPlaces)
		void ComputeDecimalPlaces_Implementation()
		{
			for (const FResCurrency& Currency : *this)
			{
				Currency.DecimalPlaces = Detail::DecimalsOfRounding(Currency.Rounding);
			}
		}

		STRATA_METHOD("_compute_current_rate", ComputeCurrentRate)
		void ComputeCurrentRate_Implementation()
		{
			const FRecordset Company = Env().Company();
			const FDateValue Day = Detail::DayOf(Env().Context("date"));
			for (const FResCurrency& Currency : *this)
			{
				Currency.Rate = Currency.RateOn(Day, Company.IsEmpty() ? 0 : Company.Id());
			}
		}

		// An amount rounded as this currency rounds: Usd.Round(2.675) is 2.68.
		STRATA_METHOD("round", Round)
		double Round_Implementation(double Amount)
		{
			return RoundTo(Amount, Rounding);
		}

		// Whether an amount is nothing once rounded.
		STRATA_METHOD("is_zero", IsZero)
		bool IsZero_Implementation(double Amount)
		{
			const double Factor = Rounding;
			return Detail::IsNothing(Amount) || std::fabs(RoundTo(Amount, Factor)) < Factor;
		}

		// -1, 0 or 1: how two amounts compare once both are rounded.
		STRATA_METHOD("compare_amounts", CompareAmounts)
		int64_t CompareAmounts_Implementation(double First, double Second)
		{
			const double Factor = Rounding;
			const double Gap = RoundTo(First, Factor) - RoundTo(Second, Factor);
			if (Detail::IsNothing(Gap) || std::fabs(RoundTo(Gap, Factor)) < Factor)
			{
				return 0;
			}
			return Gap < 0 ? -1 : 1;
		}

		// An amount of this currency in another, at the rates of a company and a
		// day. Without a company: the one the work is being done for; without a
		// day: today.
		STRATA_METHOD("_convert", Convert)
		double Convert_Implementation(double FromAmount, FRecordset ToCurrency, FRecordset Company, FValue Date, bool bRound)
		{
			if (ToCurrency.IsEmpty())
			{
				throw FError("convert needs the currency to convert to");
			}
			const auto To = Cast<FResCurrency>(ToCurrency);
			double Amount = FromAmount;
			if (To.Id() != Id() && !Detail::IsNothing(FromAmount))
			{
				const FRecordset Whose = Company.IsEmpty() ? Env().Company() : Company;
				const st_id CompanyId = Whose.IsEmpty() ? 0 : Whose.Id();
				const FDateValue Day = Detail::DayOf(Date);
				// untested (always so): a rate of 0 is refused when stored (currency_rate_check), so only one written past the
				// records gives the 0 that stands for "no amount" here
				Amount = SafeDivide(FromAmount * To.RateOn(Day, CompanyId), RateOn(Day, CompanyId));
			}
			return bRound ? To.Round(Amount) : Amount;
		}
	};

	// class CurrencyRate(models.Model):
	//     _name = 'res.currency.rate'
	struct FResCurrencyRate : TModel<FResCurrencyRate>
	{
		STRATA_MODEL_CLASS(FResCurrencyRate)
		static constexpr auto _name = "res.currency.rate";
		static constexpr auto _description = "Currency Rate";
		static constexpr auto _order = "name desc, id";

		FDate Name = Date("name").String("Date").Required().Index().DefaultFrom("_default_today");
		FFloat Rate = Float("rate").Default(1.0).Help("The rate of the currency to the currency of rate 1");
		// Odoo's currency_rate_check: amounts are divided by it.
		FConstraint RatePositive = Check("currency_rate_check", FDomain{{.Field = "rate", .OperatorCode = ST_GT, .Value = 0.0}}, "The currency rate must be strictly positive.");
		FConstraint RateUnique = Unique("currency_rate_unique", {"currency_id", "company_id", "name"}, Detail::RateOnceText);
		TMany2one<FResCurrency> CurrencyId = Many2one("currency_id", "res.currency").String("Currency").Required().OnDelete(Cascade);
		// The company whose rates they are: a company's branches use its rates, so a rate is never a branch's.
		FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").DefaultFrom("_default_rate_company");

		// Odoo's res_currency_rate_rule.
		FRecordRule CompanyRule = Rule("res_currency_rate_rule", FLocText("Base", "RuleRateCompany", "Rates of every company, and of the companies the user works in"),
		                               FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "company_id", .OperatorCode = ST_PARENT_OF, .Value = UserCompanies}})
		                              .Global();

		STRATA_METHOD("_default_rate_company", DefaultRateCompany)
		FValue DefaultRateCompany_Implementation();
		STRATA_CONSTRAINS("_check_company_id", CheckCompanyId, "company_id")
		void CheckCompanyId_Implementation();
		// The database's unique rule lets rates without a company share a day: this keeps them apart too. Of two saved at the
		// same moment the second waits for the first, and then finds it (729). Two that are there already, from before that, stay:
		// the one made first goes on being the one used (RateOn), and which one is wrong is for a person to say. A database that
		// holds two rates of one company for one day cannot take the unique rule, and says so when the app is brought up to date.
		STRATA_CONSTRAINS("_check_unique_rate", CheckUniqueRate, "currency_id", "company_id", "name")
		void CheckUniqueRate_Implementation()
		{
			for (const FResCurrencyRate& OneRate : *this)
			{
				if (OneRate.CompanyId)
				{
					continue; // the database keeps the company's own rates once each
				}
				Env().LockKey("shared rate of currency " + std::to_string(OneRate.CurrencyId.Id()) + " on " + OneRate.Name.Get().ToString());
				const FRecordset Twice = Base::Search(Env().Sudo()["res.currency.rate"], FDomain{{.Field = "currency_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(OneRate.CurrencyId.Id())}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}, {.Field = "name", .OperatorCode = ST_EQ, .Value = OneRate.Name.Get()}, {.Field = "id", .OperatorCode = ST_NE, .Value = FValue::Ref(OneRate.Id())}});
				if (!Twice.IsEmpty())
				{
					throw FError(FLocText("Base", "RateOnce", Detail::RateOnceText));
				}
			}
		}
	};

} // namespace Strata

#include <base/models/res_company.h> // the methods above that need a company, now that both are known
