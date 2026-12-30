// Exact decimals (apps/studio/Decimal.h): what is read and written, arithmetic held against numbers worked out by hand, rounding,
// and what has no place in 18 digits on each side of the point.
#include "Harness.h"
#include "worlds/FixedText.h"

#include <studio/Decimal.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using Strata::FDecimal;

namespace
{
	std::string Told(const std::optional<FDecimal>& Number)
	{
		return Number.has_value() ? Number->ToText() : "none";
	}
	std::string Read(std::string_view Text)
	{
		return Told(FDecimal::FromText(Text));
	}
	FDecimal Of(std::string_view Text)
	{
		return FDecimal::FromText(Text).value();
	}
	constexpr FFixedText Nines = "999999999999999999";

	void ReadingTests()
	{
		Run("decimals: a number written in digits reads as itself, and anything else is none", []
		{
			for (const auto& [Text, Said] : std::vector<std::pair<std::string, std::string>>{
					 {"0", "0"}, {"-0", "0"}, {"-0.00", "0"}, {"12", "12"}, {"-12.50", "-12.5"}, {"007", "7"}, {"0.05", "0.05"}, {"1000000000", "1000000000"}, {"0.000000001", "0.000000001"}, {Nines + "." + Nines, Nines + "." + Nines}, {"-" + Nines, "-" + Nines}, {"0.000000000000000001", "0.000000000000000001"}, {"", "none"}, {"-", "none"}, {"--1", "none"}, {"+1", "none"}, {".5", "none"}, {"5.", "none"}, {".", "none"}, {"1.2.3", "none"}, {"1e3", "none"}, {"1,5", "none"}, {" 1", "none"}, {"1/", "none"}, {"1:", "none"}, {"1" + Nines, "none"}, {"0." + Nines + "9", "none"}, {"nan", "none"}})
			{
				CHECK_EQ(Read(Text), Said);
			}
		});
		Run("decimals: a value of a field is taken by its first 15 digits", []
		{
			for (const auto& [Value, Said] : std::vector<std::pair<double, std::string>>{
					 {0.0, "0"}, {-0.0, "0"}, {0.1, "0.1"}, {0.1 + 0.2, "0.3"}, {12.35, "12.35"}, {-1234.5, "-1234.5"}, {123456789012345.0, "123456789012345"}, {1234567890123456.0, "1234567890123460"}, {123456789012.345, "123456789012.345"}, {1e17, "100000000000000000"}, {-1e17, "-100000000000000000"}, {1e18, "none"}, {999999999999999872.0, "none"}, {1e300, "none"}, {1e-18, "0.000000000000000001"}, {1.9e-18, "0.000000000000000001"}, {1e-19, "0"}, {-1e-19, "0"}, {1e-300, "0"}, {std::numeric_limits<double>::infinity(), "none"}, {-std::numeric_limits<double>::infinity(), "none"}, {std::numeric_limits<double>::quiet_NaN(), "none"}})
			{
				CHECK_EQ(Told(FDecimal::FromValue(Value)), Said);
			}
			for (const double Value : {0.0, 0.3, -12.35, 99999999999.99, 0.000001, 123456789012345.0})
			{
				CHECK_EQ(FDecimal::FromValue(Value).value().ToValue(), Value);
			}
		});
		Run("decimals: whole numbers go in and come out, up to 18 digits", []
		{
			constexpr int64_t Largest = 999999999999999999;
			for (const int64_t Number : {int64_t{0}, int64_t{7}, int64_t{-7}, int64_t{1000000000}, Largest, -Largest})
			{
				CHECK_EQ(FDecimal::FromWhole(Number).value().ToWhole(), Number);
			}
			CHECK_EQ(Told(FDecimal::FromWhole(-1234567890123)), "-1234567890123");
			for (const int64_t Number : {Largest + 1, -Largest - 1, INT64_MAX, INT64_MIN})
			{
				CHECK(!FDecimal::FromWhole(Number));
			}
			CHECK_EQ(Of("-7.9").ToWhole(), -7);
			CHECK(Of("7").IsWhole() && !Of("7.1").IsWhole() && !Of("0.000000000000000001").IsWhole());
		});
	}

	void ArithmeticTests()
	{
		Run("decimals: they are added and taken away exactly, and are none past 18 digits", []
		{
			CHECK_EQ(Told(Of("0.1").Plus(Of("0.2"))), "0.3");
			CHECK_EQ(Told(Of("0.999999999999999999").Plus(Of("0.000000000000000001"))), "1");
			CHECK_EQ(Told(Of("5").Plus(Of("-7.25"))), "-2.25");
			CHECK_EQ(Told(Of("-5").Plus(Of("7.25"))), "2.25");
			CHECK_EQ(Told(Of("1000000000").Minus(Of("0.000000000000000001"))), "999999999.999999999999999999");
			CHECK_EQ(Told(Of("-3").Minus(Of("-3"))), "0");
			CHECK_EQ(Told(Of("-3").Minus(Of("4"))), "-7");
			CHECK_EQ(Told(Of(Nines).Plus(Of("0.9"))), Nines + ".9");
			CHECK_EQ(Told(Of(Nines).Plus(Of("1"))), "none");
			CHECK_EQ(Told(Of("-" + Nines).Minus(Of("1"))), "none");
		});
		Run("decimals: they are multiplied exactly, and what is past the 18th decimal is cut off", []
		{
			CHECK_EQ(Told(Of("2.35").Times(Of("0.3"))), "0.705");
			CHECK_EQ(Told(Of("-1234567.89").Times(Of("987654.321"))), "-1219326311126.35269");
			CHECK_EQ(Told(Of("-0.5").Times(Of("0"))), "0");
			CHECK_EQ(Told(Of("0.000000001").Times(Of("0.000000001"))), "0.000000000000000001");
			CHECK_EQ(Told(Of("0.000000000000000019").Times(Of("-0.1"))), "-0.000000000000000001");
			CHECK_EQ(Told(Of("-0.000000001").Times(Of("0.0000000001"))), "0");
			CHECK_EQ(Told(Of("1000000000").Times(Of("999999999"))), "999999999000000000");
			CHECK_EQ(Told(Of("1000000000").Times(Of("1000000000"))), "none");
			CHECK_EQ(Told(Of(Nines).Times(Of(Nines))), "none");
		});
		Run("decimals: they are divided to 18 decimals, and never by nothing", []
		{
			CHECK_EQ(Told(Of("1").DividedBy(Of("3"))), "0.333333333333333333");
			CHECK_EQ(Told(Of("-2").DividedBy(Of("3"))), "-0.666666666666666666");
			CHECK_EQ(Told(Of("0.705").DividedBy(Of("2.35"))), "0.3");
			CHECK_EQ(Told(Of("999999999999999999").DividedBy(Of("1000000001"))), "999999999");
			CHECK_EQ(Told(Of("0").DividedBy(Of("-5"))), "0");
			CHECK_EQ(Told(Of("1").DividedBy(Of("0"))), "none");
			CHECK_EQ(Told(Of("1").DividedBy(Of("0.00000000000000001"))), "100000000000000000");
			CHECK_EQ(Told(Of("1").DividedBy(Of("0.000000000000000001"))), "none");
			// Cut and not rounded: this is a hair under half a cent, and has to be rounded down to none.
			CHECK_EQ(Told(Of("0.014999999999999999").DividedBy(Of("3")).value().Rounded(2)), "0");
		});
		Run("decimals: they are rounded halves away from zero", []
		{
			CHECK_EQ(Told(Of("2.675").Rounded(2)), "2.68");
			CHECK_EQ(Told(Of("-2.675").Rounded(2)), "-2.68");
			CHECK_EQ(Told(Of("2.674999999999999999").Rounded(2)), "2.67");
			CHECK_EQ(Told(Of("0.5").Rounded(0)), "1");
			CHECK_EQ(Told(Of("-0.49").Rounded(0)), "0");
			CHECK_EQ(Told(Of("0.1234567895").Rounded(9)), "0.12345679");
			CHECK_EQ(Told(Of("0.12345678949").Rounded(10)), "0.1234567895");
			CHECK_EQ(Told(Of("0.000000000000000005").Rounded(17)), "0.00000000000000001");
			CHECK_EQ(Told(Of("0.000000000000000005").Rounded(18)), "0.000000000000000005");
			CHECK_EQ(Told(Of("0.000000000000000005").Rounded(19)), "0.000000000000000005");
			CHECK_EQ(Told(Of("1.5").Rounded(-1)), "2");
			CHECK_EQ(Told(Of(Nines + ".49").Rounded(0)), Nines);
			CHECK_EQ(Told(Of(Nines + ".5").Rounded(0)), "none");
		});
		Run("decimals: they are compared by what they are worth", []
		{
			const std::vector<std::string> Rising = {"-" + Nines, "-10", "-9.5", "-0.000000000000000001", "0", "0.000000000000000001", "0.1", "9.5", "10", "1000000000", Nines};
			for (size_t Left = 0; Left < Rising.size(); ++Left)
			{
				for (size_t Right = 0; Right < Rising.size(); ++Right)
				{
					CHECK_EQ(Of(Rising[Left]) < Of(Rising[Right]), Left < Right);
					CHECK_EQ(Of(Rising[Left]) == Of(Rising[Right]), Left == Right);
				}
			}
			CHECK(Of("1.50") == Of("1.5"));
		});
	}

	void AppsStudioDecimalTestsEach()
	{
		ReadingTests();
		ArithmeticTests();
	}
} // namespace

extern const FArea AppsStudioDecimalTests;
constinit const FArea AppsStudioDecimalTests("studio decimals", {}, AppsStudioDecimalTestsEach);
