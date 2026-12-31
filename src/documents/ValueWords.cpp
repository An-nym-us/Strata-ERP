// Writing values out as a printed layout says (ValueWords.h). How a language writes them is for base/models/ir_wording.h to know.
#include "documents/ValueWords.h"
#include "Strata/Sdk.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "basics/Text.h"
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

		// How long a day is written.
		std::string_view DayFormat(const pugi::xml_node& Node)
		{
			static constexpr auto Known = FixedSet<std::string_view>({"short", "medium", "long", "full"});
			const std::string_view Written = Node.attribute("format").as_string("medium");
			if (!Known.contains(Written))
			{
				RefuseValue(Node, "format", "short, medium, long or full");
			}
			return Written;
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

	bool IsNumber(const Core::FField& Field) noexcept
	{
		return Field.Type == ST_F_INT || Field.Type == ST_F_FLOAT || Field.Type == ST_F_MONETARY;
	}

	std::string_view WidgetOf(const pugi::xml_node& Node)
	{
		return Node.attribute("widget").value();
	}

	bool IsBarcode(const pugi::xml_node& Node)
	{
		return WidgetOf(Node) == "barcode";
	}

	FPlace FValueWords::PlaceOf(const FRecordset& Of, std::string_view Path) const
	{
		return FollowPath(Of, Path, Seen);
	}

	void FValueWords::KnowSeen(const FRecordset& Rows) const
	{
		Seen.Know(Rows);
	}

	FRecordset FValueWords::CurrencyFor(const pugi::xml_node& Node, const FPlace& At) const
	{
		if (WidgetOf(Node) == "percentage")
		{
			return Currency.Browse({});
		}
		const bool bMoney = WidgetOf(Node) == "monetary";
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
		const bool bHundredths = WidgetOf(Node) == "percentage";
		const int Kept = Field.Type == ST_F_INT ? 0 : Field.Digits;
		const int64_t Least = bHundredths ? 0 : std::clamp(Kept, 0, 2); // as on the screens
		const int64_t Most = bHundredths ? 2 : (Kept < 0 ? 15 : Kept);
		return std::string(Base::WordedNumber(Document.Env(), Value, {.Least = Digits.value_or(Least), .Most = Digits.value_or(Most), .bHundredths = bHundredths}));
	}

	// A widget that does not go with what the field holds changes nothing.
	std::string FValueWords::WidgetSaid(const pugi::xml_node& Node, const FPlace& At, const std::string& Words) const
	{
		if (At.Field == nullptr) // untested (never so): what has words was seen
		{
			return {}; // untested: as above
		}
		const std::string_view Widget = WidgetOf(Node);
		const bool bDay = At.Field->Type == ST_F_DATE;
		const bool bMoment = At.Field->Type == ST_F_DATETIME;
		if (IsNumber(*At.Field))
		{
			const bool bPlain = Widget != "percentage" && Widget != "monetary" && !Node.attribute("digits");
			return bPlain ? Words : NumberSaid(Node, *At.Field, At.Value().AsFloat(), CurrencyFor(Node, At));
		}
		if (Widget == "date" && (bDay || bMoment))
		{
			const FDatetimeValue Moment = At.Value().AsDatetime();
			const bool bUsual = bMoment && !Node.attribute("format");
			return std::string(bUsual ? Base::WordedDay(At.Record.Env(), Moment) : Base::WordedMoment(At.Record.Env(), Moment, {.Day = DayFormat(Node), .Time = {}, .bClock = bMoment}));
		}
		return Widget == "time" && bMoment ? std::string(Base::WordedMoment(At.Record.Env(), At.Value().AsDatetime(), {.Day = {}, .Time = "short"})) : Words;
	}

	std::string FValueWords::ValueOf(const pugi::xml_node& Node, const FRecordset& Of) const
	{
		return SaidOf(Node, Of).Words;
	}

	FSaid FValueWords::SaidOf(const pugi::xml_node& Node, const FRecordset& Of) const
	{
		Core::FWorkMeasure::CountAnswer(64); // one with nothing in it takes its place in a table, too
		const char* const Name = Node.attribute("name").value();
		if (!Base::LeadsToField(Of.Env(), Of.Env().Hold(Of.Model()), Name))
		{
			return {};
		}
		// The way there is asked about once, here; Worded asks about its last step again.
		const FPlace At = PlaceOf(Of, Name);
		const std::string_view Said = At.Field == nullptr || At.Record.IsEmpty() ? std::string_view() : Base::Worded(At.Record, Core::NameToText(At.Field->Name));
		Core::FWorkMeasure::CountAnswer(2 * Said.size()); // as it is held until it is drawn, and in the part it stands in
		const std::string Words(Said);
		const pugi::xml_attribute Empty = Node.attribute("empty");
		if (Words.empty()) // what is empty or hidden stays so
		{
			return Empty && HoldsNothing(At) ? FSaid{.Words = Empty.value(), .bStandsIn = true} : FSaid();
		}
		const std::string_view Widget = WidgetOf(Node);
		Core::FWorkMeasure::CountAnswer(Widget == "barcode" || Widget == "qrcode" ? 4096 : 0); // its bars in the file, a box each
		return {.Words = Widget.empty() && !Node.attribute("digits") ? Words : WidgetSaid(Node, At, Words), .bStandsIn = false};
	}

} // namespace Strata::Documents
