// Fuzz target: bytes as anybody on the network sends them to the server, before anything is read of them (314): the request
// line, headers, lengths, pieces and the path's %-escapes as cpp-httplib takes them, then what HttpEdge.cpp asks of the
// Host, Origin and body headers before Server::Handle. A server is started on this computer once per process; each input
// is sent on a connection of its own, which is then closed for sending. Whatever came, the server answers the next
// request as before. Slower than the other targets: each input is two connections, 25 inputs a second.
#include "Fuzz.h"
#include "Strata/Sdk.h"
#include "worlds/OfTest.h"

#include <Strata/Server.h>
#include <cstdint>
#include <wire/SocketAddress.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <string>
#include <string_view>
#include <thread>

#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <WinSock2.h>

#	include "basics/WindowsNames.h"
#	include <WS2tcpip.h>
using FSocket = SOCKET;
constexpr FSocket NoSocket = INVALID_SOCKET;
constexpr int StopSending = SD_SEND;
using FSendLength = int; // what send() takes
namespace
{
	void CloseSocket(FSocket Socket) noexcept
	{
		closesocket(Socket);
	}
} // namespace
#else
#	include <arpa/inet.h>
#	include <netinet/in.h>
#	include <sys/socket.h>
#	include <sys/time.h>
#	include <unistd.h>
using FSocket = int;
constexpr FSocket NoSocket = -1;
constexpr int StopSending = SHUT_WR;
using FSendLength = size_t;
static void CloseSocket(FSocket Socket) noexcept
{
	close(Socket);
}
#endif

using namespace Strata;

namespace
{
	// The server every input goes to.
	int ServersPort()
	{
		static constinit TOfTest<Server::FServer> Running;
		std::string ErrorText;
		if (Running->Port() == 0 && !Running->Start("127.0.0.1", 0, ErrorText))
		{
			Fuzz::Found("the server does not start: " + ErrorText);
		}
		return Running->Port();
	}

	// A connection to the server. Every connection closed holds a port of the computer for minutes (four on Windows), and
	// there are some 16,000: at the speed of the other targets they run out, and a connection then hangs on a port the
	// server still holds (the first finds of this target, at 6,700 inputs every time). So at most 50 are made a second.
	FSocket Connected()
	{
		static std::chrono::steady_clock::time_point Last;
		std::this_thread::sleep_until(Last + std::chrono::milliseconds(20));
		Last = std::chrono::steady_clock::now();
		sockaddr_in To{};
		To.sin_family = AF_INET;
		To.sin_port = htons(NumberAs<uint16_t>(ServersPort()));
		inet_pton(AF_INET, "127.0.0.1", &To.sin_addr);
		for (int Try = 0; Try < 50; ++Try) // other programs may hold ports too: a while, within the ten seconds of an input
		{
			const FSocket Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
			if (Socket != NoSocket && connect(Socket, Network::AddressIn(To), sizeof To) == 0)
			{
				return Socket;
			}
			if (Socket != NoSocket)
			{
				CloseSocket(Socket);
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
		}
		Fuzz::Found("no connection to the server");
	}

	// Sends `Bytes` on a connection of its own, stops sending, and gives what came back until the server closed it or
	// said nothing for five seconds.
	std::string Exchange(std::string_view Bytes)
	{
		const FSocket Socket = Connected();
#ifdef _WIN32
		constexpr DWORD Patience = 5000;
#else
		const timeval Patience{5, 0};
#endif
		const void* const Waits = &Patience;
		setsockopt(Socket, SOL_SOCKET, SO_RCVTIMEO, static_cast<const char*>(Waits), sizeof Patience);
		for (size_t Sent = 0; Sent < Bytes.size();)
		{
			const std::string Part(Bytes.substr(Sent, 65536));
			const auto Now = send(Socket, Part.data(), NumberAs<FSendLength>(Part.size()), 0); // int or ssize_t, by system
			if (Now <= 0)
			{
				break; // the server closed it early: what it read was enough to refuse
			}
			Sent += NumberAs<size_t>(Now);
		}
		shutdown(Socket, StopSending);
		std::string Answer;
		constexpr FSendLength Room = 4096;
		std::array<char, Room> Piece{};
		for (auto Got = recv(Socket, Piece.data(), Room, 0); Got > 0 && Answer.size() < (size_t{1} << 20U); Got = recv(Socket, Piece.data(), Room, 0))
		{
			Answer.append(Piece.data(), NumberAs<size_t>(Got));
		}
		CloseSocket(Socket);
		return Answer;
	}
} // namespace

STRATA_FUZZ_TARGET(Wire)
{
	Exchange(Input);
	const std::string Still = Exchange("GET /api/session HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
	if (!Still.starts_with("HTTP/1.1 401")) // nobody logged in is told to log in first
	{
		Fuzz::Found("the server does not answer as before: " + Still.substr(0, 200));
	}
}
