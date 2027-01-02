// How JSON from outside is read (OutsideJson.h), for any kinds of value: a test reads into ones that count the memory they take.
#pragma once

#include <json.hpp>

#include <string_view>
#include <utility>

namespace Strata::Core
{
	// The same value in the kind that keeps keys in order; `In` is given up, each part of it as soon as it is moved over: a large
	// body is not held twice. It calls itself once per level: whoever calls it checked the depth.
	template <typename TSorted, typename TOrdered>
	TOrdered InOrder(TSorted& In)
	{
		TOrdered Out;
		if (In.is_object())
		{
			Out = TOrdered::object();
			auto& Pairs = Out.template get_ref<typename TOrdered::object_t&>();
			Pairs.reserve(In.size());
			auto& Sorted = In.template get_ref<typename TSorted::object_t&>();
			while (!Sorted.empty())
			{
				auto Pair = Sorted.extract(Sorted.begin());
				Pairs.TOrdered::object_t::Container::emplace_back(std::move(Pair.key()), InOrder<TSorted, TOrdered>(Pair.mapped())); // keys of a map are unique: none is looked up
			}
			return Out;
		}
		if (In.is_array())
		{
			Out = TOrdered::array();
			auto& Items = Out.template get_ref<typename TOrdered::array_t&>();
			Items.reserve(In.size());
			typename TSorted::array_t Read = std::move(In.template get_ref<typename TSorted::array_t&>()); // or it would be put into yet another list to be cleared away
			for (TSorted& Item : Read)
			{
				Items.push_back(InOrder<TSorted, TOrdered>(Item));
				Item = nullptr;
			}
			return Out;
		}
		if (In.is_string())
		{
			Out = TOrdered(std::move(In.template get_ref<typename TSorted::string_t&>()));
			return Out;
		}
		Out = TOrdered(In);
		return Out; // a single value: no keys
	}

	// What is no JSON is discarded or, with bThrow, thrown.
	template <typename TSorted, typename TOrdered>
	TOrdered ReadInOrder(std::string_view Text, bool bThrow)
	{
		// fuzzed: Request, by way of ReadOutsideJson
		TSorted Read = TSorted::parse(Text, nullptr, bThrow);
		return Read.is_discarded() ? TOrdered(TOrdered::value_t::discarded) : InOrder<TSorted, TOrdered>(Read);
	}
} // namespace Strata::Core
