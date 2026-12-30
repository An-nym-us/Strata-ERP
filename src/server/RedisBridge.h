// Servers of one Strata on several computers telling each other at once, through Redis, which records changed (for the screens
// open on them), that a job was saved, and which logins were tried with a wrong password (so guesses are slowed on all of them). Only what may be lost goes this way: without Redis, or with a wrong word from it, every
// server still reads the truth from the database, a little later. Who may do what is never asked of it.
#pragma once

#include "live/ChangeLog.h"
#include "wire/RedisTalk.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>

namespace Strata::Server
{

	// redis_url, redis_user, redis_password and redis_ca_file in strata.conf. Off without an address.
	struct FRedisSetting
	{
		std::string Address{}, User{}, Password{};
		std::string TrustedFile{}; // a PEM file with who signed Redis's certificate, for one of your own; empty: the system's

		[[nodiscard]] bool IsOn() const noexcept
		{
			return !Address.empty();
		}
	};

	class FRedisBridge
	{
	public:
		// What is done with what the other servers say: all are given.
		struct FHeard
		{
			std::function<void(const Live::FRecordsOf&, int64_t Person)> Changes{};
			std::function<void()> Job{};
			std::function<void(const std::string& KeyHash, bool bRight)> Login{};
			std::function<void()> Apps{}; // the apps of the database were changed
		};
		// `Space`: the database whose servers talk; those of another database on the same Redis are not listened to.
		FRedisBridge(const Network::FRedisAddress& InAddress, const std::string& Space, FHeard InHeard);
		~FRedisBridge();
		FRedisBridge(const FRedisBridge&) = delete;
		FRedisBridge& operator=(const FRedisBridge&) = delete;
		FRedisBridge(FRedisBridge&&) = delete;
		FRedisBridge& operator=(FRedisBridge&&) = delete;

		// Handed over to be sent; never waits. When Redis is away, what waits too long is let go.
		void TellChanges(const Live::FRecordsOf& Changed, int64_t Person);
		void TellJob();
		void TellApps();
		void TellLogin(const std::string& KeyHash, bool bRight);
		// Whether it listens to the others now (for tests and the log).
		[[nodiscard]] bool IsListening() const noexcept;
		// From now on this server's change log, job bell, change of apps and login slowdown tell the others through this bridge, until it goes.
		void TellThroughThis();

	private:
		struct FState;
		std::shared_ptr<FState> State;
		std::thread Sender{}, Listener{};
	};

	// Whether a message is another server's: JSON whose "from" is not `ThisServer`.
	bool IsFromAnother(const std::string& Text, const std::string& ThisServer);
	// The records another server says it changed, and who changed them; none for a message that is not such, or this server's own.
	std::optional<std::pair<Live::FRecordsOf, int64_t>> ChangesInMessage(const std::string& Text, const std::string& ThisServer);

	// Which login another server says was tried, and whether rightly: the key's SHA-256 as 64 small hexadecimal digits. None
	// for a message that is not such, or this server's own.
	std::optional<std::pair<std::string, bool>> LoginInMessage(const std::string& Text, const std::string& ThisServer);

	// The bridge of this server when the settings name Redis, with the change log, the job bell and the login slowdown telling
	// it; null without.
	std::unique_ptr<FRedisBridge> BridgeThroughRedis(const FRedisSetting& Setting, const std::string& Space);

} // namespace Strata::Server
