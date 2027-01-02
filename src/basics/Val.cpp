// Values: one value of a field, as the host keeps it and as an app sees it.
#include "basics/Values.h"
#include "Strata/Sdk.h"

#include <array>
#include <charconv>
#include <cstdint>
#include <memory>
#include <string>

namespace Strata::Core
{

	FVal FVal::From(const st_value& Value)
	{
		FVal Result;
		Result.Type = Value.type;
		switch (Value.type)
		{
			case ST_BOOL:
			case ST_INT:
			case ST_REF:
			case ST_DATE:
			case ST_DATETIME:
			case ST_ENVREF:
				Result.IntValue = Detail::WholeIn(Value);
				break;
			case ST_FLOAT:
				Result.FloatValue = Detail::FractionIn(Value);
				break;
			case ST_STR:
			case ST_BYTES:
				Result.StringValue = Detail::TextIn(Value);
				break;
			case ST_IDS:
			case ST_IDS_ADD:
			case ST_IDS_REMOVE: // the numbers as their bytes: a list is rare, and every value would carry room for one
				Result.StringValue = Detail::TextOver(Detail::IdsIn(Value));
				break; // untested: what follows only ends it too
			case ST_NULL:
				break;
			default:
				throw FFault("a value of a kind this host cannot keep (" + std::to_string(Value.type) + ")");
		}
		return Result;
	}

	st_value FVal::View() const
	{
		st_value Value = Detail::NoValue();
		switch (Type)
		{
			case ST_BOOL:
			case ST_INT:
			case ST_REF:
			case ST_DATE:
			case ST_DATETIME:
			case ST_ENVREF:
				Value = Detail::WholeValue<ST_INT>(IntValue);
				break;
			case ST_FLOAT:
				Value = Detail::FractionValue(FloatValue);
				break;
			case ST_STR:
			case ST_BYTES:
				Value = Detail::TextValue(StringValue);
				break;
			case ST_IDS:
			case ST_IDS_ADD:
			case ST_IDS_REMOVE:
			{ // bytes: as many whole ids as From() put there
				// review: the short texts of libc++ start at an odd address, where no id can stand: there this throws. Strata is built with none
				Value = Detail::IdsValue(Detail::ValuesOver<st_id>(StringValue).data(), NumberAs<uint32_t>(StringValue.size() / sizeof(st_id)));
				break; // untested: what follows only ends it too
			}
			default:
				break;
		}
		Value.type = Type; // of the kinds that are held alike, the one it is
		return Value;
	}

	std::string FVal::Text() const
	{
		switch (Type)
		{
			case ST_BOOL:
				return (IntValue != 0) ? "true" : "false";
			case ST_INT:
			case ST_REF:
				return std::to_string(IntValue);
			case ST_FLOAT:
			{ // the fewest digits that read back as the same number, never 1e+05; the widest double takes some 330
				std::array<char, 400> Digits{};
				const std::to_chars_result End = std::to_chars(Digits.data(), std::to_address(Digits.end()), FloatValue, std::chars_format::fixed);
				return {Digits.data(), End.ptr};
			}
			case ST_STR:
				return StringValue;
			case ST_DATE:
				return FDateValue{IntValue}.ToString();
			case ST_DATETIME:
				return FDatetimeValue{IntValue}.ToString();
			case ST_BYTES:
				return std::to_string(StringValue.size()) + " bytes";
			default:
				return "";
		}
	}

	int Compare(const FVal& Left, const FVal& Right) noexcept
	{
		if (Left.IsNull() || Right.IsNull())
		{
			return (Right.IsNull() ? 1 : 0) - (Left.IsNull() ? 1 : 0);
		}
		if (Left.IsText() && Right.IsText())
		{
			const int Order = Left.StringValue.compare(Right.StringValue);
			return (Order > 0 ? 1 : 0) - (Order < 0 ? 1 : 0);
		}
		if (Left.IsText() || Right.IsText())
		{
			return Left.IsText() ? 1 : -1;
		}
		if (Left.Type == Right.Type && Left.Type != ST_FLOAT)
		{ // exactly: two large whole numbers may be one and the same with decimals
			return (Left.IntValue > Right.IntValue ? 1 : 0) - (Left.IntValue < Right.IntValue ? 1 : 0);
		}
		const double LeftNumber = Left.Num();
		const double RightNumber = Right.Num();
		return (LeftNumber > RightNumber ? 1 : 0) - (LeftNumber < RightNumber ? 1 : 0);
	}

} // namespace Strata::Core
