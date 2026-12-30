// Talking to Redis (its protocol RESP2): the address it is given in, a command written as a list of whole values, so that no value
// is ever read as part of the command, and the reader of what Redis answers, which trusts no size it is told.
#pragma once

#include "ServerConnection.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Strata::Network
{

	// Where Redis is and how to be let in. The address is "redis://host[:port][/database]", or "rediss://" to encrypt; the name
	// and password are settings of their own (redis_user, redis_password), as the database's are.
	struct FRedisAddress
	{
		std::string Host{};
		int Port = 6379;
		int Database = 0;
		bool bEncrypted = false;
		std::string User{}, Password{}; // none: Redis lets anybody in who reaches it
		std::string Certificate{};      // of a Redis that signs its own, as PEM: trusted for this connection
	};
	// Reads the address; throws std::invalid_argument saying what is wrong. An unencrypted one is refused unless it is this
	// computer itself: nobody on the way may read what servers tell each other, nor the password.
	FRedisAddress ReadRedisAddress(const std::string& Url);

	// One answer of Redis.
	struct FRedisReply
	{
		enum class EKind : uint8_t
		{
			Text,    // a short answer ("OK") or a value, in Text
			Problem, // Redis refused, and Text says why
			Number,  // in Number
			Nothing, // there is no such value
			List     // in Items
		};
		EKind Kind = EKind::Nothing;
		std::string Text{};
		int64_t Number = 0;
		std::vector<FRedisReply> Items{};
	};

	// Where the reader takes what Redis sent: a connection, or a text for the fuzz program.
	class IRedisSource
	{
	public:
		IRedisSource() = default;
		virtual ~IRedisSource();
		IRedisSource(const IRedisSource&) = delete;
		IRedisSource& operator=(const IRedisSource&) = delete;
		IRedisSource(IRedisSource&&) = delete;
		IRedisSource& operator=(IRedisSource&&) = delete;
		virtual std::string ReadLine(size_t Most) = 0; // without its end
		virtual std::string ReadBytes(size_t Count) = 0;
	};

	// A text read as if Redis had sent it: for the fuzz program and the tests. Throws FWireError where it ends too soon.
	class FRedisTextSource final : public IRedisSource
	{
	public:
		FRedisTextSource(const FRedisTextSource&) = delete;
		FRedisTextSource& operator=(const FRedisTextSource&) = delete;
		FRedisTextSource(FRedisTextSource&&) = delete;
		FRedisTextSource& operator=(FRedisTextSource&&) = delete;
		~FRedisTextSource() override = default;
		explicit FRedisTextSource(std::string InText) noexcept;
		std::string ReadLine(size_t Most) override;
		std::string ReadBytes(size_t Count) override;
		[[nodiscard]] bool IsAtEnd() const noexcept
		{
			return At == Text.size();
		}

	private:
		std::string Text;
		size_t At = 0;
	};

	// The most the reader takes: what Strata asks of Redis is small, so a bigger answer is a wrong one.
	inline constexpr size_t RedisMostBytes = size_t{1024} * 1024, RedisMostItems = 1024, RedisMostDepth = 4;
	// One answer. Throws FWireError (ForGood) on one that is not RESP2 or is bigger than the limits above.
	FRedisReply ReadRedisReply(IRedisSource& Source);

	// A command as Redis reads it: an array of bulk strings, each value counted, never quoted or spliced.
	std::string RedisCommand(const std::vector<std::string>& Words);

	// One connection to Redis, let in and on its database once made. Not shared between threads.
	class FRedisConnection
	{
	public:
		// Connects, encrypts where the address says so, then AUTH and SELECT. Throws FWireError: Login when Redis does not let
		// it in, Later when it cannot be reached.
		FRedisConnection(const FRedisAddress& Address, std::chrono::milliseconds Patience);
		// Sends a command and reads its answer. Throws FWireError (ForGood) when Redis refuses it.
		FRedisReply Ask(const std::vector<std::string>& Words);
		// Sends a command whose answers come later (SUBSCRIBE).
		void Send(const std::vector<std::string>& Words);
		// The next thing Redis says, when it says something within this time.
		std::optional<FRedisReply> Next(std::chrono::milliseconds Most);

	private:
		class FFromConnection;
		std::unique_ptr<FConnection> Connection;
		std::unique_ptr<FFromConnection> Source;

	public:
		~FRedisConnection();
		FRedisConnection(const FRedisConnection&) = delete;
		FRedisConnection& operator=(const FRedisConnection&) = delete;
		FRedisConnection(FRedisConnection&&) = delete;
		FRedisConnection& operator=(FRedisConnection&&) = delete;
	};

} // namespace Strata::Network
