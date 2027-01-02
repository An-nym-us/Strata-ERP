// Servers of one Strata on several computers telling each other at once, through Redis, which records changed (for the screens
// open on them), and that a job was saved. Only what may be lost goes this way: without Redis every server still reads and saves the
// same records, but a screen shows what was changed on another server only when it is loaded again (604), and a job saved there
// starts when this one next looks for work. Where some of what the others said was not heard, every open screen of the server asks
// anew. Who may do what is never asked of Redis.
#pragma once

#include "live/ChangeLog.h"
#include "wire/RedisTalk.h"

#include <atomic>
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

	// After how many milliseconds without a word from Redis it is asked whether it is still there, and after how many more without an
	// answer the connection is given up and made anew. Tests set both.
	extern std::atomic<int> GRedisAskedAfterMs, GRedisGivenUpAfterMs;

	class FRedisBridge
	{
	public:
		// What is done with what the other servers say: all are given.
		struct FHeard
		{
			std::function<void(const Live::FRecordsOf&, int64_t Person)> Changes{};
			std::function<void()> Job{};
			std::function<void()> Apps{};   // the apps of the database were changed
			std::function<void()> Missed{}; // some of their changes may not have been heard until now
		};
		// `Space`: the database whose servers talk; those of another database on the same Redis are not listened to. `Key`: what only
		// the servers of this one database know. Everything said is sealed with it, and what is not so sealed is let be: another
		// installation whose database has the same name, or whoever else may publish there (563).
		FRedisBridge(const Network::FRedisAddress& InAddress, const std::string& Space, std::string Key, FHeard InHeard);
		~FRedisBridge();
		FRedisBridge(const FRedisBridge&) = delete;
		FRedisBridge& operator=(const FRedisBridge&) = delete;
		FRedisBridge(FRedisBridge&&) = delete;
		FRedisBridge& operator=(FRedisBridge&&) = delete;

		// Handed over to be sent; never waits. When too many wait, as while Redis is away, the oldest are let go, and the others are
		// told that some were; so they are of what still waits when the bridge goes, if Redis can be reached then.
		void TellChanges(const Live::FRecordsOf& Changed, int64_t Person);
		void TellJob();
		void TellApps();
		// Whether it listens to the others now (for tests and the log).
		[[nodiscard]] bool IsListening() const noexcept;
		// From now on this server's change log, job bell and change of apps tell the others through this bridge, until it goes; and
		// that something may have changed before, which nobody told them.
		void TellThroughThis();

	private:
		struct FState;
		std::shared_ptr<FState> State;
		std::thread Sender{}, Listener{};
	};

	// A message as it is sent on a channel, and the message in what came there: empty when it was not sealed with this key, for this
	// channel.
	std::string SealedFor(const std::string& Key, const std::string& Channel, const std::string& Message);
	std::string OpenedFrom(const std::string& Key, const std::string& Channel, const std::string& Came);

	// Whether a message is another server's: JSON whose "from" is not `ThisServer`.
	bool IsFromAnother(const std::string& Text, const std::string& ThisServer);
	// The records another server says it changed, and who changed them; none for a message that is not such, or this server's own.
	std::optional<std::pair<Live::FRecordsOf, int64_t>> ChangesInMessage(const std::string& Text, const std::string& ThisServer);

	// The bridge of this server when the settings name Redis, with the change log, the job bell and the change of apps telling
	// it; null without.
	std::unique_ptr<FRedisBridge> BridgeThroughRedis(const FRedisSetting& Setting, const std::string& Space, const std::string& Key);

} // namespace Strata::Server
