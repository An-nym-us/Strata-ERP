// The system's sockets as the files of src/wire use them: its headers, and what starts them on Windows.
#pragma once

#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <WinSock2.h>

#	include <WS2tcpip.h>
#else
#	include <arpa/inet.h>
#	include <fcntl.h>
#	include <netdb.h>
#	include <netinet/in.h>
#	include <poll.h>
#	include <sys/socket.h>
#	include <unistd.h>
#endif

namespace Strata::Network
{

#ifdef _WIN32
	using FSocketHandle = SOCKET;
	inline constexpr FSocketHandle NoSocket = INVALID_SOCKET;
	inline void CloseSocket(FSocketHandle Handle) noexcept
	{
		closesocket(Handle);
	}
#else
	using FSocketHandle = int;
	inline constexpr FSocketHandle NoSocket = -1;
	inline void CloseSocket(FSocketHandle Handle) noexcept
	{
		close(Handle);
	}
#endif

	// Before the first name is looked up or the first socket made: Windows wants to be told once (OutgoingRule.cpp).
	void StartNetwork() noexcept;

} // namespace Strata::Network
