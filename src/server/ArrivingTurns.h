// How much of the server somebody nobody knows holds by sending slowly: a thread waits for every handshake, every head of a
// request and every small body until it is there, and whoever opened as many connections as there are threads and sent a
// byte now and then on each stopped the server for everybody (486).
#pragma once
#include "basics/FairTurns.h"
#include "server/PersonsShare.h"

#include <chrono>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

struct ssl_ctx_st; // OpenSSL's

namespace Strata::Server
{
	// How many small bodies are waited for at a time, in all, where the last quarter is for networks that have none, and from
	// one network (StrangerOf); twice as many from one customer's networks together. A body that is there with its
	// head takes its turn for a moment only; whoever is logged in goes by turns of their own when these are taken.
	inline constexpr int MostSmallBodies = 64, MostSmallBodiesEach = 16;
	Core::FFairTurns& SmallBodies();
	// How many threads wait for the handshakes and heads of one customer: a whole office comes at once after a restart, and a
	// connection past these is closed. The server has twice as many beside its usual threads, made when they are needed.
	// review: three customers or more who do this together still take them all; that is for a firewall, or a proxy in front.
	inline constexpr int MostHeadsEach = 256;
	Core::FFairTurns& HeadsAwaited();

	// Has the threads that wait for handshakes and heads on an encrypted server's connections take turns of HeadsAwaited(); a
	// connection there is no turn for is given up. One that is not encrypted is this computer's own (FServer::Start): a
	// browser, or a proxy or tunnel, which hand on whole heads.
	// review: OpenSSL tells of every read of a connection's socket before it is made (Watch, in ArrivingTurns.cpp); a thread
	// waits for more only after such a read, or with the start of a head left over from one: a connection with that is closed
	// after its answer (FEdge, HasMoreCome).
	class FHeadsCounted
	{
	public:
		// `InTrusted`: the proxies of proxy_from, whose connections are not one customer's and are not counted.
		explicit FHeadsCounted(std::vector<std::string> InTrusted) noexcept
			: Trusted(std::move(InTrusted))
		{
		}
		FHeadsCounted(const FHeadsCounted&) = delete;
		FHeadsCounted& operator=(const FHeadsCounted&) = delete;
		FHeadsCounted(FHeadsCounted&&) = delete;
		FHeadsCounted& operator=(FHeadsCounted&&) = delete;
		~FHeadsCounted() = default;
		// Begins it, before the server starts; this has to outlive its connections.
		void Watch(ssl_ctx_st* Context) noexcept;
		[[nodiscard]] bool IsCounted(const std::string& Address) const;

	private:
		const std::vector<std::string> Trusted;
	};

	// How long a handshake with the head behind it may take to arrive on an encrypted connection, and every head after it. The
	// library's own five seconds are for a wait, and asked between the pieces an encrypted connection comes in (records, of
	// 16 KB at the most): whoever sent one of those a byte at a time was waited for until it was whole, for a day.
	// For tests: another time in its place.
	void SetHeadTime(std::chrono::milliseconds Time) noexcept;

	// Until when what this thread reads of an encrypted connection may arrive, for as long as this lives: asked before every
	// read of the socket, so also in the middle of one piece. What comes later ends the connection's reading.
	class FReadUntil
	{
	public:
		using FMoment = std::chrono::steady_clock::time_point;
		explicit FReadUntil(FMoment End) noexcept;
		~FReadUntil();
		FReadUntil(const FReadUntil&) = delete;
		FReadUntil(FReadUntil&&) = delete;
		FReadUntil& operator=(const FReadUntil&) = delete;
		FReadUntil& operator=(FReadUntil&&) = delete;
		static void MoveTo(FMoment End) noexcept;
		static bool IsOver() noexcept;
	};

	// This thread has one connection to look after, for as long as this lives.
	class FAtConnection
	{
	public:
		FAtConnection() noexcept;
		~FAtConnection();
		FAtConnection(const FAtConnection&) = delete;
		FAtConnection& operator=(const FAtConnection&) = delete;
		FAtConnection(FAtConnection&&) = delete;
		FAtConnection& operator=(FAtConnection&&) = delete;

		bool bAwaitsHead = true;
		FHeldTurn Turn{}; // of HeadsAwaited(), from the first read on

	private:
		FAtConnection* const Before;
	};
	// The head of a request is there: from here on the thread works on it, and gives its turn back.
	void HeadHasCome() noexcept;
	// The request is answered: what the thread reads next is another one's head.
	void HeadIsNext() noexcept;
} // namespace Strata::Server
