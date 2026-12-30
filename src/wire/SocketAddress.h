// The address of a computer as the system's calls take it. They know it under one name for every kind (sockaddr) and mean the
// structure of one kind behind it; which one, its first word says (sa_family). The steps between the two stand here alone.
//
// It is safe because that word is read before the structure behind it, and because bytes that are kept as an address are as
// many as the system said and never fewer than an address has.
// review: Version4Of and Version6Of are given an address without its length, as the system's own lists of them have none
#pragma once

#include "SocketParts.h"

#include <Strata/sdk/SdkChecks.h>

#include <bit>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <type_traits>

namespace Strata::Network
{

	// Room for an address, for the calls that read one (connect, bind) and those that write one (getpeername).
	template <class RoomType>
	const sockaddr* AddressIn(const RoomType& Room) noexcept
	{
		static_assert(std::is_same_v<RoomType, sockaddr_storage> || std::is_same_v<RoomType, sockaddr_in> || std::is_same_v<RoomType, sockaddr_in6>, "this is no room for an address");
		const void* const Start = &Room;
		return static_cast<const sockaddr*>(Start);
	}
	inline sockaddr* AddressIn(sockaddr_storage& Room) noexcept
	{
		void* const Start = &Room;
		return static_cast<sockaddr*>(Start);
	}

	// The bytes of an address the system gave with its length, to be kept.
	inline TListView<const char> BytesOfAddress(const sockaddr* Given, size_t Size)
	{
		if ((Given == nullptr) || Size < sizeof(sockaddr) || Size > sizeof(sockaddr_storage))
		{
			throw std::invalid_argument("the system gave an address of no length there is");
		}
		// bytes: an address the system wrote, taken as long as the system said it is, and only ever given back to it
		const void* const Start = Given;
		return Detail::ListOf(static_cast<const char*>(Start), Size);
	}
	// Such bytes as the address they are. They have to live as long as it is used.
	template <class BytesType>
	const sockaddr& AddressOver(const BytesType& Bytes)
	{
		static_assert(std::is_same_v<std::remove_cv_t<typename BytesType::value_type>, char>, "these are no bytes of an address");
		const void* const Start = Bytes.data();
		if (Bytes.size() < sizeof(sockaddr) || std::bit_cast<uintptr_t>(Start) % alignof(sockaddr) != 0) // bytes: an address as a number
		{
			throw std::invalid_argument("these bytes are no address");
		}
		return *static_cast<const sockaddr*>(Start);
	}

	// The structure of its kind behind an address, null when it is of another kind.
	inline const sockaddr_in* Version4Of(const sockaddr& Address) noexcept
	{
		const void* const Start = &Address;
		return Address.sa_family == AF_INET ? static_cast<const sockaddr_in*>(Start) : nullptr;
	}
	inline const sockaddr_in6* Version6Of(const sockaddr& Address) noexcept
	{
		const void* const Start = &Address;
		return Address.sa_family == AF_INET6 ? static_cast<const sockaddr_in6*>(Start) : nullptr;
	}

} // namespace Strata::Network
