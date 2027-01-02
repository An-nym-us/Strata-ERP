// Waiting for an answer of PostgreSQL's with an end (PostgresAnswers.h): on the connection's own socket, which Linux and Windows wait
// for the same way.
#include "Strata/Sdk.h"
#include "storage/PostgresAnswers.h"
#include "wire/SocketParts.h"

#include <chrono>
#include <cstdint>
#include <libpq-fe.h>
#include <tuple>

namespace Strata::Core
{
	namespace
	{
		// Waits until something came on the socket, or can be sent on it where `bSends`, and for a moment at the most: of what came
		// encrypted a part may be read from the socket already and not be given out yet, and the socket says nothing of that.
		void WaitAMoment(const PGconn* Connection, bool bSends) noexcept
		{
			constexpr int Milliseconds = 50; // untested (another moment): only how often it is looked
			pollfd One{.fd = NumberCutTo<Network::FSocketHandle>(PQsocket(Connection)), .events = NumberCutTo<int16_t>(bSends ? POLLIN | POLLOUT : POLLIN), .revents = 0};
#ifdef _WIN32
			std::ignore = WSAPoll(&One, 1, Milliseconds);
#else
			std::ignore = poll(&One, 1, Milliseconds);
#endif
		}
	} // namespace

	bool AnswersWithin(PGconn* Connection, std::chrono::milliseconds Patience) noexcept
	{
		const auto Ends = std::chrono::steady_clock::now() + Patience;
		while (true)
		{
			const int Unsent = PQflush(Connection);
			if (Unsent < 0 || PQisBusy(Connection) == 0) // untested (without the first): the connection broke, which PQgetResult() says at once
			{
				return true;
			}
			if (std::chrono::steady_clock::now() >= Ends)
			{
				return false;
			}
			WaitAMoment(Connection, Unsent > 0);
			if (PQconsumeInput(Connection) == 0)
			{
				return true; // untested (never so): as above
			}
		}
	}
} // namespace Strata::Core
