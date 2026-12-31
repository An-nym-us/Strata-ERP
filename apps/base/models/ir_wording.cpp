// What a field holds, written out as a person reads it (base/models/ir_wording.h). How a language writes a number, an amount
// and a day is ICU's to know: Windows has it, and Linux as a package.
#include "Strata/BaseModels.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "basics/UnicodeLibrary.h"
#include "basics/Values.h"
#include "models/ModelClass.h"
#include "records/Environment.h"
#include <base/models/ir_wording.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

#define LOCTEXT_NAMESPACE "Base"

namespace Strata
{

	using namespace Core;

	namespace
	{

		std::u16string Wide(std::string_view Text)
		{
			const TListView<const char> Bytes = Detail::ListOf(Text.data(), Text.size());
			std::u16string Out(Bytes.size() + 1, u'\0');
			int32_t Length = 0;
			UErrorCode Trouble = U_ZERO_ERROR;
			u_strFromUTF8(Out.data(), NumberAs<int32_t>(Out.size()), &Length, Bytes.data(), NumberAs<int32_t>(Bytes.size()), &Trouble);
			Out.resize(NumberAs<size_t>(Length));
			return Out;
		}

		// What a call of ICU's writes into the room it is given, as UTF-8. None of what is written here is longer than this.
		std::string Written(const std::function<int32_t(UChar*, int32_t, UErrorCode*)>& Write)
		{
			std::array<UChar, 512> Room{};
			UErrorCode Trouble = U_ZERO_ERROR;
			const int32_t Length = Write(Room.data(), NumberAs<int32_t>(Room.size()), &Trouble);
			if (U_FAILURE(Trouble) != 0) // untested (never so): ICU without its own data
			{
				throw FError(std::string("a value could not be written out: ") + u_errorName(Trouble)); // untested: ICU without its own data
			}
			std::array<char, 2048> Out{};
			int32_t Bytes = 0;
			u_strToUTF8(Out.data(), NumberAs<int32_t>(Out.size()), &Bytes, Room.data(), Length, &Trouble);
			return {Out.data(), NumberAs<size_t>(Bytes)};
		}

		std::string LanguageOf(const Strata::FEnv& Env)
		{
			const std::string Lang = Env.Lang();
			return Lang.empty() ? "en_US" : Lang;
		}

		// What `Open` makes for a language, or for en_US where ICU has nothing of that name to make: the language comes with a
		// request, and ICU fails for one too long or no language at all (475). Never null: ICU crashes on what it did not open.
		template <class FStyle>
		std::unique_ptr<FStyle, void (*)(FStyle*)> Opened(const std::string& Lang, void (*Close)(FStyle*), const std::function<FStyle*(const char*, UErrorCode*)>& Open)
		{
			for (const char* Of : {Lang.c_str(), "en_US"})
			{
				UErrorCode Trouble = U_ZERO_ERROR;
				std::unique_ptr<FStyle, void (*)(FStyle*)> Out(Open(Of, &Trouble), Close);
				if (Out && U_SUCCESS(Trouble)) // untested (without "Out"; without "U_SUCCESS(Trouble)"): ICU gives nothing exactly when it says why
				{
					return Out;
				}
			}
			throw FError("how the language writes a value is not to be had: ICU, which knows it, does not work on this computer"); // untested: ICU without its own data
		}

		using FNumberStyle = std::unique_ptr<UNumberFormat, void (*)(UNumberFormat*)>;
		FNumberStyle NumberStyle(const std::string& Lang, UNumberFormatStyle Kind, int Least, int Most)
		{
			FNumberStyle Out = Opened<UNumberFormat>(Lang, [](UNumberFormat* One) noexcept
			{ unum_close(One); }, [Kind](const char* Of, UErrorCode* Trouble) noexcept
			{ return unum_open(Kind, nullptr, 0, Of, nullptr, Trouble); });
			unum_setAttribute(Out.get(), UNUM_MIN_FRACTION_DIGITS, Least);
			unum_setAttribute(Out.get(), UNUM_MAX_FRACTION_DIGITS, Most);
			unum_setAttribute(Out.get(), UNUM_ROUNDING_MODE, UNUM_ROUND_HALFUP);
			return Out;
		}

		// A whole number as the language groups its digits; never through a double, which loses them above 2^53.
		std::string WholeInWords(const std::string& Lang, int64_t Value)
		{
			const FNumberStyle Style = NumberStyle(Lang, UNUM_DECIMAL, 0, 0);
			return Written([&](UChar* Room, int32_t Size, UErrorCode* Trouble) noexcept
			{ return unum_formatInt64(Style.get(), Value, Room, Size, nullptr, Trouble); });
		}

		// A number with as many digits as it has: the shortest decimal that reads back as the same double (at most 17
		// significant digits, without trailing zeros), laid out in the language. 340 fraction digits hold the smallest
		// double in full.
		std::string ExactInWords(const std::string& Lang, double Value)
		{
			std::array<char, 32> Digits{};
			const char* const End = std::to_chars(Digits.data(), std::to_address(Digits.end()), Value).ptr;
			const auto Count = NumberAs<int32_t>(End - Digits.data());
			const FNumberStyle Style = NumberStyle(Lang, UNUM_DECIMAL, 0, 340);
			return Written([&](UChar* Room, int32_t Size, UErrorCode* Trouble) noexcept
			{ return unum_formatDecimal(Style.get(), Digits.data(), Count, Room, Size, nullptr, Trouble); });
		}

		std::string DecimalInWords(const FNumberStyle& Style, double Value)
		{
			return Written([&](UChar* Room, int32_t Size, UErrorCode* Trouble) noexcept
			{ return unum_formatDouble(Style.get(), Value, Room, Size, nullptr, Trouble); });
		}

		std::string NumberInWords(const std::string& Lang, double Value, int Digits)
		{
			// As on the screens: of more than two digits, those that say something.
			return Digits < 0 ? ExactInWords(Lang, Value) : DecimalInWords(NumberStyle(Lang, UNUM_DECIMAL, std::min(Digits, 2), Digits), Value);
		}

		std::string MoneyInWords(const std::string& Lang, double Amount, const FRecordset& Currency)
		{
			const int Decimals = NumberAs<int>(Currency.Get("decimal_places").AsInt());
			const FNumberStyle Style = NumberStyle(Lang, UNUM_CURRENCY, Decimals, Decimals);
			std::u16string Code = Wide(Currency.Get("name").AsStr());
			return Written([&](UChar* Room, int32_t Size, UErrorCode* Trouble) noexcept
			{ return unum_formatDoubleCurrency(Style.get(), Amount, Code.data(), Room, Size, nullptr, Trouble); });
		}

		// How long a day and a time are written.
		struct FMomentLook
		{
			UDateFormatStyle Day = UDAT_MEDIUM, Time = UDAT_NONE;
		};
		UDateFormatStyle LengthOf(std::string_view Said) noexcept
		{
			static constexpr auto Known = FixedMap<std::string_view, UDateFormatStyle>({{"short", UDAT_SHORT}, {"medium", UDAT_MEDIUM}, {"long", UDAT_LONG}, {"full", UDAT_FULL}});
			const auto Found = Known.find(Said);
			return Found == Known.end() ? UDAT_NONE : Found->second;
		}

		// A moment on the clock of this zone, or on none (UTC) when it is empty; a day alone has none.
		std::string MomentInWords(const std::string& Lang, double Milliseconds, const std::string& Zone, const FMomentLook& Look)
		{
			const std::u16string Clock = Wide(Zone.empty() ? "UTC" : Zone);
			const auto ClockLetters = NumberAs<int32_t>(Clock.size());
			const auto Style = Opened<UDateFormat>(Lang, [](UDateFormat* One) noexcept
			{ udat_close(One); }, [&](const char* Of, UErrorCode* Trouble) noexcept
			{ return udat_open(Look.Time, Look.Day, Of, Clock.data(), ClockLetters, nullptr, 0, Trouble); });
			return Written([&](UChar* Room, int32_t Size, UErrorCode* Trouble) noexcept
			{ return udat_format(Style.get(), Milliseconds, Room, Size, nullptr, Trouble); });
		}

		std::string NamesOf(const FRecordset& Records)
		{
			std::string Out;
			for (const FRecordset&& One : Records)
			{
				Out += (Out.empty() ? "" : ", ") + std::string(Base::DisplayName(One));
			}
			return Out;
		}

		std::string ChoiceInWords(const FModelClass* Model, const FField& Field, const std::string& Value)
		{
			for (const auto& [Choice, Label] : Field.Selection)
			{
				if (Choice == Value)
				{
					return DeclaredText(Model, "selection." + NameToText(Field.Name) + "." + Value, Label);
				}
			}
			return Value;
		}

		// One field of one record, in words; nothing for nothing.
		std::string FieldInWords(const FRecordset& Record, const FModelClass* Model, const FField& Field)
		{
			const std::string Name = NameToText(Field.Name);
			const std::string Lang = LanguageOf(Record.Env());
			if (Field.Type == ST_F_MANY2ONE || Field.Type == ST_F_ONE2MANY || Field.Type == ST_F_MANY2MANY)
			{
				return NamesOf(Record.Related(Name).Seen());
			}
			const FValue Value = Record.Get(Name);
			if (Value.IsNull())
			{
				return {};
			}
			switch (Field.Type)
			{
				case ST_F_BOOL:
					return (Value.AsBool() ? LOCTEXT("Yes", "Yes") : LOCTEXT("No", "No")).ToString();
				case ST_F_INT:
					return WholeInWords(Lang, Value.AsInt());
				case ST_F_FLOAT:
					return NumberInWords(Lang, Value.AsFloat(), Field.Digits);
				case ST_F_MONETARY:
				{
					const FRecordset Currency = Record.Sudo().Related(Field.CurrencyField.empty() ? "currency_id" : Field.CurrencyField);
					return Currency.IsEmpty() ? NumberInWords(Lang, Value.AsFloat(), 2) : MoneyInWords(Lang, Value.AsFloat(), Currency);
				}
				case ST_F_DATE:
					return MomentInWords(Lang, static_cast<double>(Value.AsDate().Days) * 86400000.0, "UTC", {});
				case ST_F_DATETIME:
				{
					const std::string Zone = ZoneOf(Owner(Record.Env().Raw()));
					return MomentInWords(Lang, static_cast<double>(Value.AsDatetime().Micros) / 1000.0, Zone, {.Day = UDAT_MEDIUM, .Time = UDAT_SHORT}) + (Zone.empty() ? " UTC" : "");
				}
				case ST_F_SELECTION:
					return ChoiceInWords(Model, Field, std::string(Value.AsStr()));
				case ST_F_CHAR:
				case ST_F_TEXT:
					return std::string(Value.AsStr());
				default:
					return {}; // a file's bytes, a document for programs
			}
		}

	} // namespace

	// A letter or a document shows nothing its writer may not see
	std::string_view FIrWording::Worded_Implementation(std::string_view Of, int64_t RecordId, std::string_view Path)
	{
		FRecordset Record = Env()[Of].Browse({RecordId});
		for (std::string_view Rest = Path;;)
		{
			const size_t DotAt = std::min(Rest.find('.'), Rest.size());
			const FModelClass* const Model = CacheOf(Record.Raw().cache)->ModelClass;
			const FField* const Field = RequirePointed(Model).FieldNamed(FindPermanentName(Rest.substr(0, DotAt)));
			if ((Field == nullptr) || (DotAt < Rest.size() && Field->Type != ST_F_MANY2ONE))
			{
				throw FError(NoSuchField(Model, Rest.substr(0, DotAt)));
			}
			// A secret field (a password's hash, a key) is put in words for nobody, also not for the system, which fills
			// letters that go out by themselves
			// review: the one check of what a text shows along a path: computed and related fields, and texts filled in as the system
			if (Record.Seen().IsEmpty() || HasFlag(Field->Flags, ST_FF_SECRET) || !FieldShownThrough(Env().Raw(), Model, *Field))
			{
				return {};
			}
			if (DotAt == Rest.size())
			{
				return Env().Hold(FieldInWords(Record, Model, *Field));
			}
			Record = Record.Related(NameToText(Field->Name));
			Rest.remove_prefix(DotAt + 1);
		}
	}

	bool FIrWording::LeadsToField_Implementation(std::string_view Of, std::string_view Path)
	{
		const FModelClass* Model = CacheOf(Env()[Of].Raw().cache)->ModelClass;
		for (std::string_view Rest = Path;;)
		{
			const size_t DotAt = std::min(Rest.find('.'), Rest.size());
			const FField* const Field = RequirePointed(Model).FieldNamed(FindPermanentName(Rest.substr(0, DotAt)));
			if ((Field == nullptr) || HasFlag(Field->Flags, ST_FF_SECRET) || DotAt == Rest.size() || Field->Type != ST_F_MANY2ONE)
			{
				return (Field != nullptr) && !HasFlag(Field->Flags, ST_FF_SECRET) && DotAt == Rest.size() && Field->Type != ST_F_JSON && Field->Type != ST_F_BINARY;
			}
			Model = Field->LinkedModel;
			Rest.remove_prefix(DotAt + 1);
		}
	}

	std::string_view FIrWording::Day_Implementation(int64_t Moment)
	{
		return Env().Hold(MomentInWords(LanguageOf(Env()), static_cast<double>(Moment) / 1000.0, ZoneOf(Owner(Env().Raw())), {}));
	}

	std::string_view FIrWording::Moment_Implementation(int64_t Micros, std::string_view Day, std::string_view Time, bool bClock)
	{
		return Env().Hold(MomentInWords(LanguageOf(Env()), static_cast<double>(Micros) / 1000.0, bClock ? ZoneOf(Owner(Env().Raw())) : std::string(), {.Day = LengthOf(Day), .Time = LengthOf(Time)}));
	}

	std::string_view FIrWording::Decimals_Implementation(double Value, int64_t Least, int64_t Most, bool bHundredths)
	{
		return Env().Hold(DecimalInWords(NumberStyle(LanguageOf(Env()), bHundredths ? UNUM_PERCENT : UNUM_DECIMAL, NumberAs<int>(Least), NumberAs<int>(Most)), Value));
	}

	std::string_view FIrWording::Amount_Implementation(double Value, int64_t Currency)
	{
		return Env().Hold(MoneyInWords(LanguageOf(Env()), Value, Env().Sudo()["res.currency"].Browse({Currency})));
	}

} // namespace Strata

#undef LOCTEXT_NAMESPACE
