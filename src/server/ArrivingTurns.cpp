// How much of the server somebody nobody knows holds by sending slowly (ArrivingTurns.h).
#include "wire/HttpLibrary.h"

#include "basics/FairTurns.h"
#include "basics/KeptToTheEnd.h"
#include "server/PersonsShare.h"

#include "server/ArrivingTurns.h"
#include "server/HttpEdge.h"

#include <Strata/sdk/SdkChecks.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <exception>
#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <string>

namespace Strata::Server
{
	namespace
	{
		// The connection this thread looks after; none between two.
		constinit thread_local FAtConnection* GAt = nullptr;
		// What this thread reads after it is not waited for.
		constinit thread_local FReadUntil::FMoment GUntil = FReadUntil::FMoment::max();

		std::atomic<std::chrono::milliseconds>& HeadTime() noexcept
		{
			static std::atomic<std::chrono::milliseconds> Time{std::chrono::seconds(20)};
			return Time;
		}

		// From here on the thread waits for a handshake or a head.
		void AwaitHead() noexcept
		{
			if (GAt != nullptr)
			{
				GAt->bAwaitsHead = true;
			}
			GUntil = std::chrono::steady_clock::now() + HeadTime().load();
		}

		// Whether this thread may wait for what comes on this socket: it has a turn, or gets one now.
		bool MayAwait(BIO* Socket) noexcept
		{
			try
			{
				// review: that what this points to outlives every connection OpenSSL may call back for: at the end, after a new certificate, broken off
				const void* const Given = BIO_get_callback_arg(Socket); // as FHeadsCounted::Watch gave it
				const auto* const Counted = static_cast<const FHeadsCounted*>(Given);
				std::string Address;
				int Port = 0;
				httplib::detail::get_remote_ip_and_port(static_cast<socket_t>(BIO_get_fd(Socket, nullptr)), Address, Port);
				if (!RequirePointed(Counted).IsCounted(Address)) // without one: refused below
				{
					return true;
				}
				GAt->Turn = TakeTurn(HeadsAwaited(), CustomerOf(Address), EWhenFull::GoWithout);
				return GAt->Turn != nullptr;
			}
			catch (const std::exception&) // untested: memory running out cannot be brought about in a test
			{
				return false; // untested: as above
			}
		}

		// OpenSSL calls this before and after everything done with a connection's socket. A read answered with -1 is not made,
		// and with no word that it may be tried again it ends the connection: nothing of a request is carried out.
		long Watched(BIO* Socket, int What, const char* /*unused*/, size_t /*unused*/, int /*unused*/, long /*unused*/, int Result, size_t* /*unused*/) noexcept
		{
			if (What != BIO_CB_READ)
			{
				return Result;
			}
			// review: a wait under way is not broken off. The library waits 5 seconds for a byte, twice at the most: so much later than its moment it can end
			if (std::chrono::steady_clock::now() >= GUntil || ((GAt != nullptr) && GAt->bAwaitsHead && !GAt->Turn && !MayAwait(Socket)))
			{
				BIO_clear_retry_flags(Socket);
				return -1;
			}
			return Result;
		}
	} // namespace

	Core::FFairTurns& SmallBodies()
	{
		static Core::TKeptToTheEnd<Core::FFairTurns> const Turns([]() noexcept
		{ return Core::FTurnRules{.Most = MostSmallBodies - (MostSmallBodies / 4), .MostEach = MostSmallBodiesEach, .MostOfGroup = 2 * MostSmallBodiesEach, .MostWithFirst = MostSmallBodies}; });
		return *Turns; // counts and who waits: memory alone
	}

	Core::FFairTurns& HeadsAwaited()
	{
		static Core::TKeptToTheEnd<Core::FFairTurns> const Turns([]() noexcept
		{ return Core::FTurnRules{.MostEach = MostHeadsEach}; });
		return *Turns; // counts and who waits: memory alone
	}

	void FHeadsCounted::Watch(ssl_ctx_st* Context) noexcept
	{
		SSL_CTX_set_app_data(Context, this);
		SSL_CTX_set_info_callback(Context, [](const SSL* Connection, int Where, int) noexcept
		{
			BIO* const Socket = SSL_get_rbio(Connection);
			if (Where == SSL_CB_HANDSHAKE_START && Socket) // untested (always so): set again it is the same
			{
				BIO_set_callback_arg(Socket, static_cast<char*>(SSL_CTX_get_app_data(SSL_get_SSL_CTX(Connection))));
				BIO_set_callback_ex(Socket, &Watched);
			}
		});
	}

	bool FHeadsCounted::IsCounted(const std::string& Address) const
	{
		return std::ranges::find(Trusted, Address) == Trusted.end();
	}

	void SetHeadTime(std::chrono::milliseconds Time) noexcept
	{
		HeadTime() = Time;
	}

	FReadUntil::FReadUntil(FMoment End) noexcept
	{
		MoveTo(End);
	}

	FReadUntil::~FReadUntil()
	{
		MoveTo(FMoment::max());
	}

	void FReadUntil::MoveTo(FMoment End) noexcept
	{
		GUntil = End;
	}

	bool FReadUntil::IsOver() noexcept
	{
		return std::chrono::steady_clock::now() >= GUntil;
	}

	FAtConnection::FAtConnection() noexcept
		: Before(GAt)
	{
		GAt = this;
		AwaitHead();
	}

	FAtConnection::~FAtConnection()
	{
		GUntil = FReadUntil::FMoment::max();
		GAt = Before;
	}

	void HeadHasCome() noexcept
	{
		if (GAt != nullptr)
		{
			GAt->bAwaitsHead = false;
			GAt->Turn.reset();
		}
		GUntil = FReadUntil::FMoment::max();
	}

	void HeadIsNext() noexcept
	{
		AwaitHead(); // untested: the library mostly hands what comes next to a thread anew (FAtConnection), and when it does not is a matter of moments
	}
} // namespace Strata::Server
