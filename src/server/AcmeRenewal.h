// Certificates by themselves, for every server of a database: one of them asks the certificate authority when the
// certificate kept in the database is missing or ends soon, and all of them answer the authority's challenges and take up
// what was given out (as one given on the Settings screen), without a restart.
#pragma once

#include "server/Acme.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace Strata::Server
{
	// Asks for a certificate when the one kept is missing, not for every name, signed by itself, or has a third of its
	// days left, and keeps it in the database. Only one server of the database asks at a time, and after a failure none
	// asks again for a while (MinutesToWaitAfter): the authority counts failures. Gives whether a new one was kept;
	// throws, after a notice for the operator, when asking went wrong.
	bool RenewByAcme(const Acme::FAcmePlace& Place);

	// How long none asks again after `Failures` in a row: an hour, doubled with each, up to a day; or as long as the
	// authority said (`AskedSeconds`, 0 for nothing), up to a month.
	int64_t MinutesToWaitAfter(int64_t Failures, int64_t AskedSeconds);

	// The plain HTTP server the authority asks at (Acme::FAcmePlace::ChallengePort): it answers its challenges, sends
	// whoever else comes to the encrypted address of the names asked for, and does nothing else. Anybody may connect to it: one
	// connection is one request, which has five seconds to arrive, and however many ask for a token at once, the database is
	// asked for all of them together (560).
	class FChallengeServer
	{
	public:
		FChallengeServer() noexcept;
		~FChallengeServer();
		FChallengeServer(const FChallengeServer&) = delete;
		FChallengeServer& operator=(const FChallengeServer&) = delete;
		FChallengeServer(FChallengeServer&&) = delete;
		FChallengeServer& operator=(FChallengeServer&&) = delete;

		// `HttpsPort`: where the encrypted server listens, for those sent there. False, with the reason, when the port
		// cannot be listened on.
		bool Start(const std::string& Address, const Acme::FAcmePlace& Place, int HttpsPort, std::string& ErrorText);
		[[nodiscard]] int Port() const noexcept; // 0 before Start()
		void Stop();

	private:
		struct FImpl;
		std::unique_ptr<FImpl> Impl{}; // from Start() on
	};
} // namespace Strata::Server
