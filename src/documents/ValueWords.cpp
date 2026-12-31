// Writing values out as a printed layout says (ValueWords.h), with what ICU knows of languages.
#include "documents/ValueWords.h"
#include "Strata/Sdk.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "basics/Text.h"
#include "basics/UnicodeLibrary.h"
#include "basics/WorkMeasure.h"
#include "documents/CompanyPaper.h"
#include "documents/FieldPaths.h"
#include "documents/LayoutValues.h"
#include "models/Field.h"
#include "records/Environment.h"
#include <base/models/ir_wording.h>

#include <pugixml.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace Strata::Documents
{

	namespace
	{

		constexpr int64_t PartsOfOne = 1'000'000'000'000'000; // 10^15
		constexpr double MostAdded = 10'000'000'000'000.0;    // 10^13: above it a computer's number has no room for cents
		constexpr size_t PlacesOfPart = 15;                   // digits of PartsOfOne after its 1

		using FLetters = std::array<UChar, 1024>;

		// What ICU wrote, as UTF-8; `Otherwise` where it could not.
		std::string TextOf(const FLetters& Room, int32_t Length, UErrorCode Trouble, const std::string& Otherwise)
		{
			std::array<char, 4096> Out{};
			int32_t Bytes = 0;
			if (U_SUCCESS(Trouble)) // untested (always so): it fails for what is longer than any number or day
			{
				u_strToUTF8(Out.data(), NumberAs<int32_t>(Out.size()), &Bytes, Room.data(), Length, &Trouble);
			}
			return U_SUCCESS(Trouble) ? std::string(Out.data(), NumberAs<size_t>(Bytes)) : Otherwise; // untested (always so): as above
		}

		std::string LanguageOf(const FRecordset& Record)
		{
			const std::string Lang = Record.Env().Lang();
			return Lang.empty() ? "en_US" : Lang;
		}

		struct FDecimals
		{
			int Least = 0, Most = 0;
		};
		std::string DecimalSaid(const std::string& Lang, UNumberFormatStyle Kind, double Value, const FDecimals& Decimals)
		{
			UErrorCode Trouble = U_ZERO_ERROR;
			const std::unique_ptr<UNumberFormat, void (*)(UNumberFormat*)> Style(unum_open(Kind, nullptr, 0, Lang.c_str(), nullptr, &Trouble), [](UNumberFormat* One) noexcept
			{ unum_close(One); });
			if (!Style || U_FAILURE(Trouble)) // untested: every language ICU does not know is written as its own first one
			{
				return std::to_string(Value); // untested: as above
			}
			unum_setAttribute(Style.get(), UNUM_MIN_FRACTION_DIGITS, Decimals.Least);
			unum_setAttribute(Style.get(), UNUM_MAX_FRACTION_DIGITS, Decimals.Most);
			unum_setAttribute(Style.get(), UNUM_ROUNDING_MODE, UNUM_ROUND_HALFUP);
			FLetters Room{};
			const int32_t Length = unum_formatDouble(Style.get(), Value, Room.data(), NumberAs<int32_t>(Room.size()), nullptr, &Trouble);
			return TextOf(Room, Length, Trouble, std::to_string(Value));
		}

		struct FDayStyle
		{
			UDateFormatStyle Time = UDAT_NONE, Day = UDAT_MEDIUM;
		};
		// A moment on the clock of the work, or a day, which has none; `Otherwise` where ICU cannot say it.
		std::string MomentSaid(const FPlace& At, const FDayStyle& Of, const std::string& Otherwise)
		{
			const FValue Value = At.Value();
			const std::string Zone = At.Field->Type == ST_F_DATE ? std::string() : Core::ZoneOf(Core::Owner(At.Record.Env().Raw()));
			const std::string Clock = Zone.empty() ? "UTC" : Zone;
			std::u16string Wide(Clock.size(), u'\0');
			u_charsToUChars(Clock.data(), Wide.data(), NumberAs<int32_t>(Clock.size())); // names of zones are plain letters
			UErrorCode Trouble = U_ZERO_ERROR;
			const std::unique_ptr<UDateFormat, void (*)(UDateFormat*)> Style(udat_open(Of.Time, Of.Day, LanguageOf(At.Record).c_str(), Wide.data(), NumberAs<int32_t>(Wide.size()), nullptr, 0, &Trouble), [](UDateFormat* One) noexcept
			{ udat_close(One); });
			if (!Style || U_FAILURE(Trouble)) // untested: as for numbers
			{
				return Otherwise; // untested: as for numbers
			}
			FLetters Room{};
			const int32_t Length = udat_format(Style.get(), static_cast<double>(Value.AsDatetime().Micros) / 1000.0, Room.data(), NumberAs<int32_t>(Room.size()), nullptr, &Trouble);
			return TextOf(Room, Length, Trouble, Otherwise);
		}

		std::optional<UDateFormatStyle> DayFormat(const pugi::xml_node& Node)
		{
			const pugi::xml_attribute Written = Node.attribute("format");
			if (!Written)
			{
				return std::nullopt;
			}
			static constexpr auto Known = FixedMap<std::string_view, UDateFormatStyle>({{"short", UDAT_SHORT}, {"medium", UDAT_MEDIUM}, {"long", UDAT_LONG}, {"full", UDAT_FULL}});
			const auto Found = Known.find(Written.value());
			if (Found == Known.end())
			{
				RefuseValue(Node, "format", "short, medium, long or full");
			}
			return Found->second;
		}

		bool IsNumber(const Core::FField& Field) noexcept
		{
			return Field.Type == ST_F_INT || Field.Type == ST_F_FLOAT || Field.Type == ST_F_MONETARY;
		}

		// The currency a link of the record names, or its company's.
		FRecordset CurrencyOf(const FRecordset& Record, const std::string& Link)
		{
			const bool bOwn = FieldOf(Core::ClassOf(Record), Link) != nullptr;
			const FRecordset Own = bOwn ? Record.Sudo().Related(Link) : CompanyOf(Record).Related("currency_id");
			return Own.IsEmpty() ? CompanyOf(Record).Related("currency_id") : Own;
		}

		// The link that names the currency of an amount.
		std::string CurrencyLinkOf(const Core::FField& Amount)
		{
			return Amount.CurrencyField.empty() ? "currency_id" : Amount.CurrencyField;
		}

		// Whether whoever prints may see a link of the record, or it has none of that name.
		bool ShowsLink(const FRecordset& Record, const std::string& Link)
		{
			const Core::FModelClass* const Model = Core::ClassOf(Record);
			const Core::FField* const Field = FieldOf(Model, Link);
			return Field == nullptr || Core::FieldShownThrough(Record.Env().Raw(), Model, *Field);
		}

		// Whether a field that is written as nothing holds nothing, or something whoever prints may not see, or that has no words.
		bool HoldsNothing(const FPlace& At)
		{
			if (At.Field == nullptr || At.Record.IsEmpty())
			{
				return At.Field != nullptr;
			}
			const bool bLinks = At.Field->Type == ST_F_MANY2ONE || Core::IsMany(At.Field->Type);
			return bLinks ? At.Record.Related(Core::NameToText(At.Field->Name)).IsEmpty() : At.Field->Type != ST_F_HTML || At.Value().AsStr().empty();
		}

	} // namespace

	bool FExactSum::Add(double Amount)
	{
		if (!(std::abs(Amount) < MostAdded))
		{
			return false;
		}
		std::array<char, 1100> Digits{}; // the smallest number there is has 1,077 places
		const char* const End = std::to_chars(Digits.data(), std::to_address(Digits.end()), std::abs(Amount), std::chars_format::fixed).ptr;
		const std::string_view Said(Digits.data(), NumberAs<size_t>(End - Digits.data()));
		const size_t DotAt = std::min(Said.find('.'), Said.size());
		std::string Behind(Said.substr(std::min(DotAt + 1, Said.size()), PlacesOfPart));
		Behind.resize(PlacesOfPart, '0');
		const int64_t Side = Amount < 0 ? -1 : 1;
		Whole += Side * Core::WholeNumber(Said.substr(0, DotAt)).value_or(0);
		Fraction += Side * Core::WholeNumber(Behind).value_or(0);
		Whole += Fraction / PartsOfOne;
		Fraction %= PartsOfOne;
		return std::abs(static_cast<double>(Whole)) < MostAdded;
	}

	double FExactSum::Total() const
	{
		// Both on one side of 0, so that they are one decimal.
		const int64_t Borrowed = Whole > 0 && Fraction < 0 ? 1 : (Whole < 0 && Fraction > 0 ? -1 : 0);
		const int64_t Before = Whole - Borrowed;
		const int64_t Behind = Fraction + (Borrowed * PartsOfOne);
		std::string Places = std::to_string(std::abs(Behind));
		Places.insert(0, PlacesOfPart - Places.size(), '0');
		const double Out = Core::DecimalNumber(std::to_string(std::abs(Before)) + "." + Places);
		return Before < 0 || Behind < 0 ? -Out : Out;
	}

	FValueWords::FValueWords(const FRecordset& InDocument)
		: Document(InDocument), Currency(CurrencyOf(InDocument, "currency_id"))
	{
	}

	FRecordset FValueWords::CurrencyFor(const pugi::xml_node& Node, const FPlace& At) const
	{
		const bool bMoney = std::string_view(Node.attribute("widget").value()) == "monetary";
		if (bMoney && !HasPart(std::string_view(Node.attribute("name").value()), '.'))
		{
			return Currency;
		}
		// The currency is part of how an amount is written; of another number it is said only to whoever may see where it comes from.
		const std::string Own = CurrencyLinkOf(*At.Field);
		const bool bSaid = At.Field->Type == ST_F_MONETARY || (bMoney && ShowsLink(At.Record, Own) && ShowsLink(At.Record, "company_id"));
		return bSaid ? CurrencyOf(At.Record, Own) : Currency.Browse({});
	}

	st_id FValueWords::OwnCurrencyOf(const FPlace& At)
	{
		return At.Field->Type == ST_F_MONETARY ? CurrencyOf(At.Record, CurrencyLinkOf(*At.Field)).Id() : 0;
	}

	std::string FValueWords::NumberSaid(const pugi::xml_node& Node, const Core::FField& Field, double Value, const FRecordset& In) const
	{
		if (!In.IsEmpty())
		{
			return std::string(Base::WordedMoney(In, Value));
		}
		const std::optional<int64_t> Digits = NumberWithin(Node, "digits", 0, 6);
		const bool bPercent = std::string_view(Node.attribute("widget").value()) == "percentage";
		const int Kept = Field.Type == ST_F_INT ? 0 : Field.Digits;
		FDecimals Decimals{.Least = std::clamp(Kept, 0, 2), .Most = Kept < 0 ? 15 : Kept}; // as on the screens
		Decimals = bPercent ? FDecimals{.Least = 0, .Most = 2} : Decimals;
		if (Digits)
		{
			Decimals = {.Least = NumberAs<int>(*Digits), .Most = NumberAs<int>(*Digits)};
		}
		return DecimalSaid(LanguageOf(Document), bPercent ? UNUM_PERCENT : UNUM_DECIMAL, Value, Decimals);
	}

	// A widget that does not go with what the field holds changes nothing.
	std::string FValueWords::WidgetSaid(const pugi::xml_node& Node, const FPlace& At, const std::string& Words) const
	{
		if (At.Field == nullptr) // untested (never so): what has words was seen
		{
			return {}; // untested: as above
		}
		const std::string_view Widget = Node.attribute("widget").value();
		const bool bDay = At.Field->Type == ST_F_DATE;
		if (IsNumber(*At.Field))
		{
			const bool bPlain = Widget != "percentage" && !Node.attribute("digits");
			const FRecordset In = CurrencyFor(Node, At);
			return bPlain && Widget != "monetary" ? Words : NumberSaid(Node, *At.Field, At.Value().AsFloat(), Widget == "percentage" ? In.Browse({}) : In);
		}
		if (Widget == "date" && (bDay || At.Field->Type == ST_F_DATETIME))
		{
			const std::optional<UDateFormatStyle> Format = DayFormat(Node);
			const std::string Usual = bDay ? Words : std::string(Base::WordedDay(At.Record.Env(), At.Value().AsDatetime()));
			return Format ? MomentSaid(At, {.Time = UDAT_NONE, .Day = *Format}, Usual) : Usual;
		}
		return Widget == "time" && At.Field->Type == ST_F_DATETIME ? MomentSaid(At, {.Time = UDAT_SHORT, .Day = UDAT_NONE}, Words) : Words;
	}

	std::string FValueWords::ValueOf(const pugi::xml_node& Node, const FRecordset& Of) const
	{
		Core::FWorkMeasure::CountAnswer(64); // one with nothing in it takes its place in a table, too
		const char* const Name = Node.attribute("name").value();
		if (!Base::LeadsToField(Of.Env(), Of.Env().Hold(Of.Model()), Name))
		{
			return {};
		}
		const std::string_view Said = Base::Worded(Of, Name);
		Core::FWorkMeasure::CountAnswer(2 * Said.size()); // as it is held until it is drawn, and in the part it stands in
		const std::string Words(Said);
		const pugi::xml_attribute Empty = Node.attribute("empty");
		if (Words.empty()) // what is empty or hidden stays so
		{
			return Empty && HoldsNothing(FollowPath(Of, Name)) ? Empty.value() : Words;
		}
		const std::string_view Widget = Node.attribute("widget").value();
		Core::FWorkMeasure::CountAnswer(Widget == "barcode" || Widget == "qrcode" ? 4096 : 0); // its bars in the file, a box each
		return Widget.empty() && !Node.attribute("digits") ? Words : WidgetSaid(Node, FollowPath(Of, Name), Words);
	}

} // namespace Strata::Documents
