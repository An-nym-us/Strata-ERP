// How often one sender asked for a public route that limits them (FPublicRoute::AtMost). Kept in memory, each server for itself.
#pragma once

#include "Strata/Server.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Server
{
	class FSenderCounts
	{
	public:
		FSenderCounts() = default;
		FSenderCounts(const FSenderCounts&) = delete;
		FSenderCounts& operator=(const FSenderCounts&) = delete;
		FSenderCounts(FSenderCounts&&) = delete;
		FSenderCounts& operator=(FSenderCounts&&) = delete;
		~FSenderCounts() = default;

		using FMoment = std::chrono::steady_clock::time_point;
		// How many senders are counted apart, and how many of the networks around them.
		static constexpr size_t MostSenders = 50000;
		// How many times one sender's limit a site may ask (SiteOfAddress), and how many senders of one begin to be
		// counted apart in one period of the site's.
		static constexpr uint32_t SiteShare = 8;
		// So many requests of one sender within so many seconds of the first.
		struct FLimit
		{
			uint32_t Most = 0, Seconds = 0;
		};

		// Counts a request for `Route` that came from this address and gives 0; or, when its sender made all they may, how many
		// seconds they are to wait. One that is refused is not counted: whoever waits is let in again however often they asked
		// meanwhile. A sender is a network (NetworkOfAddress). Of the IPv6 kind one customer may have 65,536, so their site is
		// counted beside each; and who comes when there is no room for more is counted with their site alone, or with their
		// provider when there is none for that either. So somebody with a million addresses takes neither the memory, nor a way
		// round the limit, nor the place of those who come from elsewhere.
		int64_t Count(const std::string& Route, const std::string& Address, const FLimit& Limit, FMoment Now);
		// The same without counting it.
		int64_t WaitOf(const std::string& Route, const std::string& Address, const FLimit& Limit, FMoment Now);
		// For tests: how many senders, sites and providers something is kept of.
		size_t Kept();

	private:
		struct FCount
		{
			uint64_t Asked = 0;
			FMoment Until{};    // when it begins again
			uint32_t Apart = 0; // of a site: how many of its senders were counted for themselves meanwhile
		};
		using FKey = std::pair<std::string, std::string>; // route, network
		using FCounts = std::map<FKey, FCount>;
		// One count a request goes under, with so many times one sender's limit.
		struct FPlace
		{
			FCounts* Counts;
			FKey Key;
			uint64_t Share;
		};

		int64_t Look(const std::string& Route, const std::string& Address, const FLimit& Limit, FMoment Now, bool bCount);
		std::vector<FPlace> PlacesOf(const std::string& Route, const std::string& Address, FMoment Now);
		bool HasRoom(const FCounts& Counts, const FKey& Key, FMoment Now);

		std::mutex Mutex{}; // of all below
		FCounts Senders{}, Sites{}, Providers{};
		FMoment Swept{};
	};

	// The one of this server.
	FSenderCounts& SenderCounts();
	// Counts a request for `Route` that came from `Address`; why it is not answered when its sender made all they may, else nothing.
	std::optional<FReply> RefusedForMany(const std::string& Route, const std::string& Address, const FSenderCounts::FLimit& Limit);
	// What a sender is told who has to wait that many seconds.
	FReply TooManyFromHere(int64_t Wait);
	// The same of anything else there is too much of, which `What` says.
	FReply TooOften(const std::string& What, int64_t Wait);
} // namespace Strata::Server
