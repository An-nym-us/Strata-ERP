// Small sets, maps and lists whose content stands in the code: put in order while it is built, so that nothing is made, asked
// memory for or taken away again when the program runs. Included by Sdk.h.
#pragma once

#include "SdkChecks.h"

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <functional>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace Strata
{
	namespace Detail
	{
		// Puts what is given in order. The same twice does not build: it would be a slip.
		template <class T, size_t Num, class KeyOf>
		consteval std::array<T, Num> InOrder(const std::array<T, Num>& Given, KeyOf Key)
		{
			std::array<T, Num> Out = Given;
			std::ranges::sort(Out, {}, Key);
			if (std::ranges::adjacent_find(Out, {}, Key) != Out.end())
			{
				throw std::invalid_argument("the same twice"); // only the compiler comes here, and stops
			}
			return Out;
		}
	} // namespace Detail

	// static constexpr auto Known = FixedSet<std::string_view>({"day", "week", "month"}); ... Known.contains(Name)
	template <class T, size_t Num>
	class TFixedSet
	{
		std::array<T, Num> Items;

	public:
		consteval explicit TFixedSet(const std::array<T, Num>& Given)
			: Items(Detail::InOrder(Given, std::identity{}))
		{
		}
		[[nodiscard]] constexpr bool contains(const T& Wanted) const
		{
			return std::ranges::binary_search(Items, Wanted);
		}
		[[nodiscard]] constexpr auto begin() const noexcept
		{
			return Items.begin();
		}
		[[nodiscard]] constexpr auto end() const noexcept
		{
			return Items.end();
		}
	};
	template <class T, size_t Num>
	consteval TFixedSet<T, Num> FixedSet(const T (&Given)[Num])
	{
		return TFixedSet<T, Num>(std::to_array(Given));
	}

	// static constexpr auto Ways = FixedMap<std::string_view, st_op>({{"=", ST_EQ}, {"<", ST_LT}}); ... Ways.find(Name)
	template <class KeyType, class ValueType, size_t Num>
	class TFixedMap
	{
		using FItem = std::pair<KeyType, ValueType>;
		std::array<FItem, Num> Items;

	public:
		consteval explicit TFixedMap(const std::array<FItem, Num>& Given)
			: Items(Detail::InOrder(Given, &FItem::first))
		{
		}
		[[nodiscard]] constexpr auto find(const KeyType& Wanted) const
		{
			const auto Place = std::ranges::lower_bound(Items, Wanted, {}, &FItem::first);
			return Place != Items.end() && Place->first == Wanted ? Place : Items.end();
		}
		[[nodiscard]] constexpr bool contains(const KeyType& Wanted) const
		{
			return find(Wanted) != Items.end();
		}
		[[nodiscard]] constexpr Detail::TGivenBack<const ValueType> at(const KeyType& Wanted) const
		{
			const auto Place = find(Wanted);
			if (Place == Items.end())
			{
				throw std::out_of_range("the map has no such key");
			}
			return std::get<1>(*Place);
		}
		[[nodiscard]] constexpr auto begin() const noexcept
		{
			return Items.begin();
		}
		[[nodiscard]] constexpr auto end() const noexcept
		{
			return Items.end();
		}
	};
	template <class KeyType, class ValueType, size_t Num>
	consteval TFixedMap<KeyType, ValueType, Num> FixedMap(const std::pair<KeyType, ValueType> (&Given)[Num])
	{
		return TFixedMap<KeyType, ValueType, Num>(std::to_array(Given));
	}

	// A few words or numbers inside a table that stands in the code, `Most` at the most: { "day", "week" }, or {} for none. Not a
	// std::initializer_list, which only points to them: in a constant they were empty where Visual Studio 2022 builds for debugging.
	template <class T, size_t Most>
	class TFixedList
	{
		std::array<T, Most> Items{};
		size_t Count = 0;

		static constexpr T Taken(T One) noexcept
		{
			return One;
		}

	public:
		template <class... Given>
			requires(sizeof...(Given) <= Most && (std::convertible_to<Given, T> && ...))
		constexpr TFixedList(Given... One) noexcept((std::is_nothrow_constructible_v<T, Given&> && ...))
			: Items{{Taken(One)...}}, Count(sizeof...(Given))
		{
		}
		[[nodiscard]] constexpr TListView<const T> All() const
		{
			return TListView<const T>(Items).first(Count);
		}
		[[nodiscard]] constexpr bool contains(const T& Wanted) const
		{
			const TListView<const T> Held = All();
			return std::ranges::find(Held, Wanted) != Held.end();
		}
	};
} // namespace Strata
