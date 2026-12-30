// Strata/SdkChecks.h
//
// Places in lists, numbers of another kind and pointers, each looked at before it is used (part of Strata/Sdk.h). What does not
// hold is an FFault: the one request is refused, and nothing is read or kept that is not there. They throw, so what may not
// throw asks first instead.
//
//   Names.at(Place)                 a place in a vector, an array, a string or a string_view: the library's own check
//   Items.at(Place)                 the same in a TListView, which stands wherever a std::span would
//   NumberAs<uint32_t>(Big)         a whole number as another kind, which has to hold it
//   NumberCutTo<uint8_t>(Big)       the same where losing some of it is meant (SdkNumbers.h)
//   RequirePointed(Given).Field     what a pointer points to, which has to be something
#pragma once

#include "SdkNumbers.h"
#include "SdkText.h"

#include <limits>
#include <ranges>
#include <span>
#include <string>
#include <type_traits>
#include <utility>

// Of a class whose objects point at things that others keep.
#if __has_cpp_attribute(gnu::no_dangling)
#	define STRATA_POINTS_ELSEWHERE [[gnu::no_dangling]]
#else
#	define STRATA_POINTS_ELSEWHERE
#endif

namespace Strata
{

	namespace Detail
	{
		// The words of a check that does not hold, apart from the checks: so these stay a comparison and a jump.
		[[noreturn]] inline void NoSuchPlace(size_t Index, size_t Count)
		{
			throw FFault("place " + std::to_string(Index) + " was asked of a list of " + std::to_string(Count) + ", whose places start at 0");
		}
		[[noreturn]] inline void NumberDoesNotFit(const std::string& Number, size_t Bytes)
		{
			throw FFault("the number " + Number + " does not fit in " + std::to_string(Bytes) + " bytes");
		}
		[[noreturn]] inline void NothingPointedAt()
		{
			throw FFault("a pointer to nothing was used");
		}

		// An app that asks a list for a place behind its end: a bug of the app, said in words and never read, as past the end
		// is the memory of something else.
		constexpr void RequirePlace(size_t Index, size_t Count)
		{
			if (Index >= Count)
			{
				NoSuchPlace(Index, Count);
			}
		}

		// How one of a list is given: by its place. One that nobody may change and that only shows what lies elsewhere
		// (std::string_view, std::span) is given as a copy, which shows the same.
		template <class ItemType>
		using TGivenBack = std::conditional_t<std::is_const_v<ItemType> && std::ranges::view<std::remove_const_t<ItemType>>, std::remove_const_t<ItemType>, ItemType&>;
	} // namespace Detail

	// ---- numbers of another kind -----------------------------------------------

	// A whole number as another kind, which has to hold it: a length as the interface counts it, a sum as a day of the month. One
	// that does not fit is an error, never another number.
	template <class ToType, class FromType>
	constexpr ToType NumberAs(FromType Value) // since 18
	{
		static_assert(Detail::IsNumber<ToType> && Detail::IsNumber<FromType> && std::is_integral_v<ToType> && std::is_integral_v<FromType>,
		              "NumberAs is for whole numbers: round a fraction and use NumberCutTo, which is also for making one");
		using FLimits = std::numeric_limits<ToType>;
		if (std::cmp_less(+Value, +(FLimits::min)()) || std::cmp_greater(+Value, +(FLimits::max)())) // with a plus: letters count as numbers
		{
			Detail::NumberDoesNotFit(std::to_string(+Value), sizeof(ToType));
		}
		return NumberCutTo<ToType>(Value);
	}

	// ---- pointers and lists ----------------------------------------------------

	// What a pointer points to, or an error where it points to nothing.
	template <class PointedType>
	constexpr PointedType& RequirePointed(PointedType* Pointer) // since 18
	{
		if (!Pointer)
		{
			Detail::NothingPointedAt();
		}
		return *Pointer;
	}

	// Items that stand somewhere else, side by side: a std::span whose places are checked, by at() and by []
	// alike. What a span gives without looking (its front, its back, its last few) it does not offer. What at() gives outlives the
	// list itself, as gcc knows of a span and is told of this one: ListOf(...).at(0) may be kept.
	template <class ItemType>
	class STRATA_POINTS_ELSEWHERE TListView : public std::span<ItemType> // since 18
	{
		using FItems = std::span<ItemType>;
		using FItems::back;
		using FItems::front;
		using FItems::last;

		constexpr void RequireMost(size_t Count) const
		{
			if (Count > this->size())
			{
				Detail::NoSuchPlace(Count, this->size());
			}
		}
		[[nodiscard]] constexpr size_t Checked(size_t Index) const
		{
			Detail::RequirePlace(Index, this->size());
			return Index;
		}

	public:
		using FItems::FItems;

		[[nodiscard]] constexpr Detail::TGivenBack<ItemType> at(size_t Index) const
		{
			return FItems::subspan(Checked(Index), 1).front();
		}
		constexpr Detail::TGivenBack<ItemType> operator[](size_t Index) const // the same
		{
			return FItems::subspan(Checked(Index), 1).front();
		}
		// The items from a place on, which may be the end, and the first few.
		[[nodiscard]] constexpr TListView subspan(size_t FirstItem) const
		{
			RequireMost(FirstItem);
			return TListView(FItems::subspan(FirstItem).data(), this->size() - FirstItem);
		}
		[[nodiscard]] constexpr TListView first(size_t Count) const
		{
			RequireMost(Count);
			return TListView(this->data(), Count);
		}
	};

	namespace Detail
	{
		// What the app interface hands over as a start and a length, as one list: past here nothing is reached by a pointer alone.
		template <class ItemType>
		constexpr TListView<ItemType> ListOf(ItemType* First, size_t Count) noexcept
		{
			return TListView<ItemType>(First, Count);
		}
		// The rows of a recordset in its model's cache, and the id of one of its records.
		inline TListView<const uint32_t> RowsOf(const st_rs& Records) noexcept
		{
			return ListOf(Records.rows, Records.n);
		}
		inline st_id IdAt(const st_rs& Records, uint32_t Index)
		{
			return ListOf(Records.cache->ids, Records.cache->nrows).at(RowsOf(Records).at(Index));
		}
	} // namespace Detail

} // namespace Strata
