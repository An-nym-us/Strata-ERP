// How often one sender asked for a public route (SenderCounts.h).
#include "server/SenderCounts.h"
#include "basics/Addresses.h"
#include "basics/KeptToTheEnd.h"
#include "server/ServerReply.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace Strata::Server
{
	namespace
	{
		constexpr const char* Everybody = "everybody else"; // no address is written so

		// What is counted under a key now; begun anew when it is over.
		template <typename TCounts>
		TCounts::mapped_type CountNow(const TCounts& Counts, const typename TCounts::key_type& Key, FSenderCounts::FMoment Now)
		{
			const auto Found = Counts.find(Key);
			return Found == Counts.end() || Found->second.Until <= Now ? typename TCounts::mapped_type{} : Found->second;
		}
	} // namespace

	// Whether something can be counted under this key. Those that are over are forgotten when the room is full, once a second at
	// the most: looking through all of them for each request of a flood would be its work done for it.
	bool FSenderCounts::HasRoom(const FCounts& Counts, const FKey& Key, FMoment Now)
	{
		if (Counts.size() >= MostSenders && !Counts.contains(Key) && Now - Swept >= std::chrono::seconds(1))
		{
			Swept = Now;
			for (const std::reference_wrapper<FCounts> Each : {std::ref(Senders), std::ref(Sites), std::ref(Providers)})
			{
				std::erase_if(Each.get(), [Now](const auto& One)
				{ return One.second.Until <= Now; });
			}
		}
		return Counts.size() < MostSenders || Counts.contains(Key);
	}

	// Under which counts a request goes: its sender's, and its site's where the sender may be one of many a customer has, or
	// has no count.
	// review: what holds a flood from many networks. A site never asks more than SiteShare times the limit, and in each period of
	// its own it begins no more than SiteShare places among the senders. Those begun late in one period last into the next, so it
	// holds fewer than twice SiteShare at any moment; whoever would fill the rest needs that many sites.
	std::vector<FSenderCounts::FPlace> FSenderCounts::PlacesOf(const std::string& Route, const std::string& Address, FMoment Now)
	{
		const FKey Own{Route, Core::NetworkOfAddress(Address)};
		const FKey Site{Route, Core::SiteOfAddress(Address)};
		const bool bOneOfMany = Own.second.ends_with("/64");
		const bool bMayBeApart = !bOneOfMany || CountNow(Senders, Own, Now).Asked > 0 || CountNow(Sites, Site, Now).Apart < SiteShare;
		std::vector<FPlace> Out;
		if (bMayBeApart && HasRoom(Senders, Own, Now))
		{
			Out.push_back({.Counts = &Senders, .Key = Own, .Share = 1});
			if (!bOneOfMany)
			{
				return Out;
			}
		}
		if (HasRoom(Sites, Site, Now))
		{
			Out.push_back({.Counts = &Sites, .Key = Site, .Share = SiteShare});
			return Out;
		}
		const FKey Provider{Route, Core::ProviderOfAddress(Address)};
		const bool bRoom = HasRoom(Providers, Provider, Now); // untested (as true): there are not that many providers
		Out.push_back({.Counts = &Providers, .Key = bRoom ? Provider : FKey{Route, Everybody}, .Share = uint64_t{SiteShare} * SiteShare});
		return Out;
	}

	int64_t FSenderCounts::Look(const std::string& Route, const std::string& Address, const FLimit& Limit, FMoment Now, bool bCount)
	{
		if (Limit.Most == 0)
		{
			return 0;
		}
		const std::scoped_lock<std::mutex> Lock(Mutex);
		const std::vector<FPlace> Places = PlacesOf(Route, Address, Now);
		int64_t Wait = 0;
		for (const FPlace& Place : Places)
		{
			const FCount Had = CountNow(*Place.Counts, Place.Key, Now);
			if (Had.Asked >= Limit.Most * Place.Share)
			{
				Wait = std::max<int64_t>(Wait, std::chrono::ceil<std::chrono::seconds>(Had.Until - Now).count());
			}
		}
		if ((Wait != 0) || !bCount)
		{
			return Wait;
		}
		const bool bNewApart = Places.front().Counts == &Senders && CountNow(Senders, Places.front().Key, Now).Asked == 0;
		for (const FPlace& Place : Places)
		{
			FCount Is = CountNow(*Place.Counts, Place.Key, Now);
			Is.Until = (Is.Asked != 0U) ? Is.Until : Now + std::chrono::seconds(Limit.Seconds);
			++Is.Asked;
			Is.Apart += bNewApart ? 1 : 0;
			(*Place.Counts)[Place.Key] = Is;
		}
		return 0;
	}

	int64_t FSenderCounts::Count(const std::string& Route, const std::string& Address, const FLimit& Limit, FMoment Now)
	{
		return Look(Route, Address, Limit, Now, true);
	}

	int64_t FSenderCounts::WaitOf(const std::string& Route, const std::string& Address, const FLimit& Limit, FMoment Now)
	{
		return Look(Route, Address, Limit, Now, false);
	}

	size_t FSenderCounts::Kept()
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		return Senders.size() + Sites.size() + Providers.size();
	}

	FSenderCounts& SenderCounts()
	{
		static Core::TKeptToTheEnd<FSenderCounts> const Counts;
		return *Counts; // counts
	}

	FReply TooManyFromHere(int64_t Wait)
	{
		return TooOften("too many requests came from here", Wait);
	}

	FReply TooOften(const std::string& What, int64_t Wait)
	{
		FReply Out = Problem(429, What + ": try again in " + std::to_string(Wait) + " seconds", "busy");
		Out.Headers.emplace_back("Retry-After", std::to_string(Wait));
		return Out;
	}

	std::optional<FReply> RefusedForMany(const std::string& Route, const std::string& Address, const FSenderCounts::FLimit& Limit)
	{
		const int64_t Wait = SenderCounts().Count(Route, Address, Limit, std::chrono::steady_clock::now());
		return Wait != 0 ? std::optional(TooManyFromHere(Wait)) : std::nullopt;
	}
} // namespace Strata::Server
