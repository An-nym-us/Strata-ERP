// Strata/SdkValue.h
//
// FValue: one value of any field type (part of Strata/Sdk.h).
#pragma once

#include "SdkDates.h"
#include "SdkValueParts.h"

#include <cmath>
#include <cstdint>
#include <type_traits>

// The list given here is not copied, and must live as long as the value made from it. clang warns where it does not.
#ifdef __clang__
#	define STRATA_NOT_COPIED [[clang::lifetimebound]]
#else
#	define STRATA_NOT_COPIED
#endif

namespace Strata
{

	namespace Detail
	{
		// review: whether another kind still turns into a yes or a text without a word (tests/models/ConversionTests.cpp names those tried).
		// An address, or none at all (nullptr): C++ makes a yes of any address, a text of none, and nobody means either. Texts of C apart.
		template <class T>
		concept CNoText = std::is_null_pointer_v<T> || ((std::is_pointer_v<T> || std::is_member_pointer_v<T>) && !std::is_convertible_v<T, const char*>);
		// What a value of the kind T is never made from: nullptr, and for a yes or no any address, that of a text too ("no" would be a yes).
		template <class OtherType, class T>
		concept CNoValueOf = std::is_null_pointer_v<std::decay_t<OtherType>> || (std::is_same_v<T, bool> && (std::is_pointer_v<std::decay_t<OtherType>> || std::is_member_pointer_v<std::decay_t<OtherType>>));
	} // namespace Detail

	// ---- dynamic value ---------------------------------------------------------

	struct FValue
	{
		st_value Raw = Detail::NoValue();
		FValue() = default;
		constexpr FValue(st_value Value) noexcept
			: Raw(Value)
		{
		}
		FValue(bool bValue) noexcept
			: Raw(Detail::WholeValue<ST_BOOL>(bValue ? 1 : 0))
		{
		}
		FValue(int Index) noexcept
			: Raw(Detail::WholeValue<ST_INT>(Index))
		{
		}
		FValue(int64_t Index) noexcept
			: Raw(Detail::WholeValue<ST_INT>(Index))
		{
		}
		FValue(double Value) noexcept
			: Raw(Detail::FractionValue(Value))
		{
		}
		FValue(const std::string_view& Text)
			: Raw(Detail::TextValue(Text))
		{
		}
		FValue(const char* Text)
			: FValue(std::string_view(Text))
		{
		}
		FValue(const std::string& Text STRATA_NOT_COPIED)
			: FValue(std::string_view(Text))
		{
		}
		template <Detail::CNoText T>
		FValue(T Address) = delete;
		FValue(FDateValue Date) noexcept
			: Raw(Detail::WholeValue<ST_DATE>(Date.Days))
		{
		}
		FValue(FDatetimeValue Moment) noexcept
			: Raw(Detail::WholeValue<ST_DATETIME>(Moment.Micros))
		{
		}
		// Any bytes, for a Binary field. They are not copied here.
		static FValue Bytes(const std::string_view& Data)
		{
			return {Detail::TextValue<ST_BYTES>(Data)};
		}
		static FValue Ref(st_id Id) noexcept
		{
			return {Detail::WholeValue<ST_REF>(Id)};
		}
		// Values for to-many fields. Ids() replaces the links, Link() adds, Unlink() removes.
		// The list is not copied here: pass the value on (into vals) before the list goes away.
		static FValue Ids(const st_id* Ids, uint32_t Count, uint32_t Type = ST_IDS) noexcept
		{
			FValue Result(Detail::IdsValue(Ids, Count));
			Result.Raw.type = Type;
			return Result;
		}
		static FValue Ids(std::initializer_list<st_id> List STRATA_NOT_COPIED)
		{
			return Ids(List.begin(), NumberAs<uint32_t>(List.size()));
		}
		static FValue Ids(const std::vector<st_id>& List STRATA_NOT_COPIED)
		{
			return Ids(List.data(), NumberAs<uint32_t>(List.size()));
		}
		static FValue Ids(const FRecordset& Records);
		static FValue Link(const FRecordset& Records);
		static FValue Unlink(const FRecordset& Records);
		[[nodiscard]] bool IsIds() const noexcept
		{
			return Detail::IsOneOf(Raw.type, Detail::IdKinds);
		}
		[[nodiscard]] uint32_t Count() const noexcept
		{
			return IsIds() ? Raw.len : 0;
		}
		// The id at a place below Count(): any other is an error, and so is one asked of a value that is no list of ids.
		[[nodiscard]] st_id IdAt(uint32_t Index) const
		{
			Detail::RequirePlace(Index, Count());
			return Detail::IdsIn(Raw).at(Index);
		}
		[[nodiscard]] bool IsNull() const noexcept
		{
			return Raw.type == ST_NULL;
		}
		[[nodiscard]] bool IsText() const noexcept
		{
			return Detail::IsOneOf(Raw.type, Detail::TextKinds);
		}
		[[nodiscard]] bool AsBool() const noexcept
		{
			return Raw.type == ST_FLOAT ? !Detail::IsNothing(Detail::FractionOrZero(Raw)) : AsInt() != 0;
		}
		[[nodiscard]] int64_t AsInt() const noexcept
		{
			switch (Raw.type)
			{
				case ST_FLOAT:
					return NumberCutTo<int64_t>(Detail::FractionOrZero(Raw));
				case ST_BOOL:
				case ST_INT:
				case ST_REF:
				case ST_DATE:
				case ST_DATETIME:
					return Detail::WholeOrZero(Raw);
				default: // the others hold a pointer or nothing
					return 0;
			}
		}
		[[nodiscard]] FDateValue AsDate() const noexcept
		{
			if (Raw.type == ST_DATETIME)
			{
				return FDatetimeValue{Detail::WholeOrZero(Raw)}.Date();
			}
			return Raw.type == ST_DATE ? FDateValue{Detail::WholeOrZero(Raw)} : FDateValue{};
		}
		[[nodiscard]] FDatetimeValue AsDatetime() const noexcept
		{
			if (Raw.type == ST_DATE)
			{
				return FDatetimeValue{Detail::WholeOrZero(Raw) * Detail::MicrosPerDay};
			}
			return Raw.type == ST_DATETIME ? FDatetimeValue{Detail::WholeOrZero(Raw)} : FDatetimeValue{};
		}
		[[nodiscard]] double AsFloat() const noexcept
		{
			return Raw.type == ST_FLOAT ? Detail::FractionOrZero(Raw) : static_cast<double>(AsInt());
		}
		// Refuses a text that has a length and is nowhere, so it may throw.
		[[nodiscard]] std::string_view AsStr() const
		{
			return IsText() ? Detail::TextIn(Raw) : std::string_view();
		}
	};
	static_assert(sizeof(FValue) == sizeof(st_value), "Value must be layout-compatible with st_value");

	// Stand-ins for the user in a record rule's conditions, worked out for each environment the
	// rule is applied in (Odoo's user.id, user.partner_id.id, company_id and company_ids):
	//   FDomain{{"user_id", ST_EQ, Strata::UserId}}   FDomain{{"company_id", ST_IN, Strata::UserCompanies}}
	// Anywhere else (a search, a value to write) they are refused.
	constexpr FValue EnvRef(st_envref Which) noexcept
	{
		return {Detail::WholeValue<ST_ENVREF>(Which)};
	}
	inline constexpr FValue UserId = EnvRef(ST_ENVREF_USER);
	inline constexpr FValue UserPartner = EnvRef(ST_ENVREF_PARTNER);
	inline constexpr FValue UserCompany = EnvRef(ST_ENVREF_COMPANY);
	// A list: with ST_IN or ST_NOT_IN, or with ST_PARENT_OF for those companies and every one above them.
	inline constexpr FValue UserCompanies = EnvRef(ST_ENVREF_COMPANIES);

	// What may be done to records, for CheckAccess and record rules (Odoo's perm_read, ...).
	enum class EPerm : uint8_t
	{
		Read = ST_PERM_READ,
		Write = ST_PERM_WRITE,
		Create = ST_PERM_CREATE,
		Unlink = ST_PERM_UNLINK,
		All = ST_PERM_ALL
	};
	constexpr EPerm operator|(EPerm Left, EPerm Right) noexcept
	{
		return static_cast<EPerm>(static_cast<uint32_t>(Left) | static_cast<uint32_t>(Right));
	}

} // namespace Strata
