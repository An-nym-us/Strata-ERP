// Strata/SdkValueParts.h
//
// The one place where a value of the app interface, or a cell of a column, is taken apart and put together (part of Strata/Sdk.h).
//
// st_value is a C union beside a number that says which of its members is set. It is the interface of every app in use, so
// it stays as it is. Nothing else names its members: here the kind is asked first, and a value of another kind is an error
// and is never read, so a number is never taken for the place of a text. A value that holds nothing (ST_NULL) gives 0, no
// text and an empty list, as it does wherever a field is left empty.
//
// What is made here holds no copy: a text or a list has to live as long as the value that views it.
// review: in this file alone the rules about unions are shown and do not stop the build (cppcoreguidelines-pro-type-union-access,
// C26476; cmake/warnings-shown.txt); Abi.h, which declares the union, has the first of them
#pragma once

#include "SdkChecks.h"
#include "SdkMemory.h"
#include "SdkText.h"

#include <bit>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

#ifdef _MSC_VER
#	pragma warning(push)
#	pragma warning(default : 26476)
#endif

namespace Strata::Detail
{

	// The kinds of value whose member is the same, a bit for each.
	constexpr uint32_t KindBit(uint32_t Kind) noexcept
	{
		return 1U << Kind;
	}
	inline constexpr uint32_t WholeKinds = KindBit(ST_BOOL) | KindBit(ST_INT) | KindBit(ST_REF) | KindBit(ST_DATE) | KindBit(ST_DATETIME) | KindBit(ST_ENVREF);
	inline constexpr uint32_t TextKinds = KindBit(ST_STR) | KindBit(ST_BYTES);
	inline constexpr uint32_t IdKinds = KindBit(ST_IDS) | KindBit(ST_IDS_ADD) | KindBit(ST_IDS_REMOVE);
	constexpr bool IsOneOf(uint32_t Kind, uint32_t Kinds) noexcept
	{
		return Kind < 32 && (Kinds & KindBit(Kind)) != 0;
	}
	// The kinds that only point at something: ST_PTR, ST_COMMANDS, and those the host keeps to itself.
	constexpr bool IsPointerKind(uint32_t Kind) noexcept
	{
		return Kind != ST_NULL && Kind != ST_FLOAT && !IsOneOf(Kind, WholeKinds | TextKinds | IdKinds);
	}

	[[noreturn]] inline void RefuseKind(uint32_t Kind, const char* Wanted)
	{
		throw FFault("a value of kind " + std::to_string(Kind) + " was read as " + Wanted);
	}
	// That a value which says it lists things points at some, and at a place where such things can stand: asked before any is read.
	template <class ThingType>
	void RequireThere(const ThingType* First, uint32_t Count)
	{
		if ((!First && Count != 0) || std::bit_cast<uintptr_t>(First) % alignof(ThingType) != 0)
		{
			throw FFault("a value that lists " + std::to_string(Count) + " things points at no place for them");
		}
	}

	// ---- what a value holds ------------------------------------------------------

	// A number, or 0 for a value that holds none: for whoever asked for the kind before, and may throw nothing.
	inline int64_t WholeOrZero(const st_value& Value) noexcept
	{
		return IsOneOf(Value.type, WholeKinds) ? Value.u.i : 0;
	}
	inline double FractionOrZero(const st_value& Value) noexcept
	{
		return Value.type == ST_FLOAT ? Value.u.f : 0;
	}
	// The whole number of a yes or no, a number, a link, a day or a moment.
	inline int64_t WholeIn(const st_value& Value)
	{
		if (Value.type != ST_NULL && !IsOneOf(Value.type, WholeKinds))
		{
			RefuseKind(Value.type, "a whole number");
		}
		return WholeOrZero(Value);
	}
	inline double FractionIn(const st_value& Value)
	{
		if (Value.type != ST_NULL && Value.type != ST_FLOAT)
		{
			RefuseKind(Value.type, "a fraction");
		}
		return FractionOrZero(Value);
	}
	// A text, or bytes.
	inline std::string_view TextIn(const st_value& Value)
	{
		if (IsOneOf(Value.type, TextKinds))
		{
			RequireThere(Value.u.s, Value.len);
			return {Value.u.s, Value.len};
		}
		if (Value.type != ST_NULL)
		{
			RefuseKind(Value.type, "text");
		}
		return {};
	}
	// A list of records' numbers, whether it replaces the links, adds to them or takes from them.
	inline TListView<const st_id> IdsIn(const st_value& Value)
	{
		if (IsOneOf(Value.type, IdKinds))
		{
			RequireThere(Value.u.ids, Value.len);
			return ListOf(Value.u.ids, Value.len);
		}
		if (Value.type != ST_NULL)
		{
			RefuseKind(Value.type, "a list of records");
		}
		return {};
	}
	// What a value of `Kind` points at, null when it points at nothing.
	// review: the kind does not say what type that is. ST_PTR is field values (st_vals) or conditions (st_domain), and the
	// signature of the method the value belongs to says which: read it only beside a method whose signature was checked
	template <class ThingType, uint32_t Kind = ST_PTR>
	const ThingType* PointedAtBy(const st_value& Value)
	{
		static_assert(IsPointerKind(Kind), "a value of this kind does not hold a pointer");
		if (Value.type == ST_NULL)
		{
			return nullptr;
		}
		if (Value.type != Kind)
		{
			RefuseKind(Value.type, "a pointer");
		}
		if constexpr (std::is_void_v<ThingType>)
		{
			return Value.u.p;
		}
		else
		{
			const auto* const First = static_cast<const ThingType*>(Value.u.p);
			RequireThere(First, 0);
			return First;
		}
	}
	// The same for a value that points at a list and says how long it is.
	template <class ThingType, uint32_t Kind>
	TListView<const ThingType> ListIn(const st_value& Value)
	{
		const auto* const First = PointedAtBy<ThingType, Kind>(Value);
		const uint32_t Count = Value.type == ST_NULL ? 0 : Value.len;
		RequireThere(First, Count);
		return ListOf(First, Count);
	}
	// The changes to a to-many field that a value of Odoo's commands lists.
	inline TListView<const st_command> CommandsIn(const st_value& Value)
	{
		return ListIn<st_command, ST_COMMANDS>(Value);
	}

	// ---- the cells of a column ---------------------------------------------------
	//
	// A cell has no kind of its own, to be as short as it can: what it holds, the type of the column's field says. That is
	// asked before, once for a whole column (TCellCodec::Ok) or by a switch over the field's type (CellValue in the host).
	// review: nothing here can see a cell read as another kind than its field's
	constexpr int64_t WholeOf(st_cell Cell) noexcept
	{
		return Cell.i;
	}
	constexpr double FractionOf(st_cell Cell) noexcept
	{
		return Cell.f;
	}
	// The text of a text field, null for none; in the host also the list of a to-many field (AppHandles.h).
	constexpr const st_blob* BlobOf(st_cell Cell) noexcept
	{
		return Cell.p;
	}
	constexpr st_cell WholeCell(int64_t Number) noexcept
	{
		st_cell Cell{};
		Cell.i = Number;
		return Cell;
	}
	constexpr st_cell FractionCell(double Number) noexcept
	{
		st_cell Cell{};
		Cell.f = Number;
		return Cell;
	}
	constexpr st_cell BlobCell(const st_blob* Blob) noexcept
	{
		st_cell Cell{};
		Cell.p = Blob;
		return Cell;
	}

	// ---- making one ----------------------------------------------------------------
	//
	// The kind stands in angle brackets, and one that does not hold what is given does not compile.

	// A value that holds nothing: what the host is given to write an answer into, too.
	constexpr st_value NoValue() noexcept
	{
		return st_value{};
	}
	template <uint32_t Kind>
	constexpr st_value WholeValue(int64_t Number) noexcept
	{
		static_assert(IsOneOf(Kind, WholeKinds), "a value of this kind does not hold a whole number");
		st_value Value = NoValue();
		Value.type = Kind;
		Value.u.i = Number;
		return Value;
	}
	constexpr st_value FractionValue(double Number) noexcept
	{
		st_value Value = NoValue();
		Value.type = ST_FLOAT;
		Value.u.f = Number;
		return Value;
	}
	// A text the interface has a length for: up to 4 GiB. A longer one is refused, not cut.
	template <uint32_t Kind = ST_STR>
	st_value TextValue(std::string_view Text)
	{
		static_assert(IsOneOf(Kind, TextKinds), "a value of this kind does not hold text");
		if (Text.size() > UINT32_MAX)
		{
			throw FFault("a text of " + std::to_string(Text.size()) + " bytes is longer than a value can be");
		}
		st_value Value = NoValue();
		Value.type = Kind;
		Value.len = NumberAs<uint32_t>(Text.size());
		Value.u.s = Text.data();
		return Value;
	}
	template <uint32_t Kind = ST_IDS>
	st_value IdsValue(const st_id* Ids, uint32_t Count) noexcept
	{
		static_assert(IsOneOf(Kind, IdKinds), "a value of this kind does not hold a list of records");
		st_value Value = NoValue();
		Value.type = Kind;
		Value.len = Count;
		Value.u.ids = Ids;
		return Value;
	}
	template <uint32_t Kind = ST_PTR>
	st_value PointerValue(const void* Address, uint32_t Count = 0) noexcept
	{
		static_assert(IsPointerKind(Kind), "a value of this kind does not hold a pointer");
		st_value Value = NoValue();
		Value.type = Kind;
		Value.len = Count;
		Value.u.p = Address;
		return Value;
	}

} // namespace Strata::Detail

#ifdef _MSC_VER
#	pragma warning(pop)
#endif
