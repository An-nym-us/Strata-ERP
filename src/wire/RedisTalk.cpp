// Talking to Redis. See RedisTalk.h.
#include "Strata/Sdk.h"
#include "wire/OutgoingRule.h"
#include "wire/RedisTalk.h"
#include "wire/ServerConnection.h"

#include "basics/Text.h"

#include <Strata/sdk/SdkChecks.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Network
{

	IRedisSource::~IRedisSource() = default;

	namespace
	{

		constexpr size_t LineMost = 1024; // a line of the protocol: a kind and a count, or a short answer

		[[noreturn]] void Wrong(const std::string& What)
		{
			throw FWireError(ETrouble::ForGood, "Redis sent " + What + ".");
		}

		int64_t CountIn(const std::string& Line)
		{
			const std::optional<int64_t> Count = Core::WholeNumber(std::string_view(Line).substr(1));
			if (!Count)
			{
				Wrong("a count that is no number");
			}
			return *Count;
		}

		// The bytes of a value that says it has `Count` of them, and the end of line behind it.
		std::string ReadValue(IRedisSource& Source, int64_t Count, size_t& Left)
		{
			std::string Value = Source.ReadBytes(NumberAs<size_t>(Count));
			Left -= Value.size();
			if (!Source.ReadLine(2).empty())
			{
				Wrong("a value longer than it said");
			}
			return Value;
		}

		// `Left`: how many bytes the whole answer may still have.
		FRedisReply ReadOne(IRedisSource& Source, size_t Depth, size_t& Left)
		{
			const std::string Line = Source.ReadLine(LineMost);
			if (Line.empty())
			{
				Wrong("an empty line");
			}
			if (Line.size() > Left)
			{
				Wrong("more than Strata asks for");
			}
			Left -= Line.size();
			FRedisReply Reply;
			const char Kind = Line.front();
			if (Kind == '+' || Kind == '-')
			{
				Reply.Kind = Kind == '+' ? FRedisReply::EKind::Text : FRedisReply::EKind::Problem;
				Reply.Text = Line.substr(1);
			}
			else if (Kind == ':')
			{
				Reply.Kind = FRedisReply::EKind::Number;
				Reply.Number = CountIn(Line);
			}
			else if (Kind == '$' || Kind == '*')
			{
				const int64_t Count = CountIn(Line);
				if (Count == -1)
				{
					return Reply; // nothing
				}
				if (Count < 0 || std::cmp_greater(Count, Kind == '$' ? Left : RedisMostItems) || (Kind == '*' && Depth >= RedisMostDepth))
				{
					Wrong(Kind == '$' ? "a value bigger than Strata asks for" : "a list too long or too deep");
				}
				if (Kind == '$')
				{
					Reply.Kind = FRedisReply::EKind::Text;
					Reply.Text = ReadValue(Source, Count, Left);
					return Reply;
				}
				Reply.Kind = FRedisReply::EKind::List;
				for (int64_t Index = 0; Index < Count; ++Index)
				{
					Reply.Items.push_back(ReadOne(Source, Depth + 1, Left));
				}
			}
			else
			{
				Wrong("something that is not its protocol");
			}
			return Reply;
		}

		bool IsThisComputer(const std::string& Host) noexcept
		{
			return Host == "127.0.0.1" || Host == "localhost" || Host == "::1";
		}

	} // namespace

	FRedisAddress ReadRedisAddress(const std::string& Url)
	{
		FRedisAddress Address;
		const size_t SchemeEnd = Url.find("://");
		const std::string Scheme = Url.substr(0, SchemeEnd);
		if (SchemeEnd == std::string::npos || (Scheme != "redis" && Scheme != "rediss"))
		{
			throw std::invalid_argument("The Redis address begins with redis:// or rediss://.");
		}
		Address.bEncrypted = Scheme == "rediss";
		std::string_view Rest = std::string_view(Url).substr(SchemeEnd + 3);
		if (Strata::HasPart(Rest, '@'))
		{
			throw std::invalid_argument("The Redis address holds no name or password: they are the settings redis_user and redis_password.");
		}
		const size_t Slash = Rest.find('/');
		if (Slash != std::string_view::npos)
		{
			const std::optional<int64_t> Database = Core::WholeNumber(Rest.substr(Slash + 1));
			if (!Database || *Database < 0 || *Database > 15)
			{
				throw std::invalid_argument("The Redis database, after the last /, is a number from 0 to 15.");
			}
			Address.Database = static_cast<int>(*Database);
			Rest = Rest.substr(0, Slash);
		}
		const size_t Colon = Rest.starts_with('[') ? Rest.find("]:") + 1 : Rest.rfind(':');
		if (Colon != std::string_view::npos && Colon != 0)
		{
			const std::optional<int64_t> Port = Core::WholeNumber(Rest.substr(Colon + 1));
			if (!Port || *Port < 1 || *Port > 65535)
			{
				throw std::invalid_argument("The Redis port is a number from 1 to 65535.");
			}
			Address.Port = static_cast<int>(*Port);
			Rest = Rest.substr(0, Colon);
		}
		const bool bBracketed = Rest.starts_with('[') && Rest.ends_with(']');
		Address.Host = std::string(bBracketed ? Rest.substr(1, Rest.size() - 2) : Rest);
		if (Address.Host.empty() || Address.Host.find_first_of(bBracketed ? "[]/ " : "[]/ :") != std::string::npos)
		{
			throw std::invalid_argument("The Redis address names no computer.");
		}
		if (!Address.bEncrypted && !IsThisComputer(Address.Host))
		{
			throw std::invalid_argument("Redis on another computer is reached encrypted: its address begins with rediss://.");
		}
		return Address;
	}

	std::string RedisCommand(const std::vector<std::string>& Words)
	{
		std::string Out = "*" + std::to_string(Words.size()) + "\r\n";
		for (const std::string& Word : Words)
		{
			Out += "$" + std::to_string(Word.size()) + "\r\n" + Word + "\r\n";
		}
		return Out;
	}

	FRedisReply ReadRedisReply(IRedisSource& Source)
	{
		size_t Left = RedisMostBytes;
		return ReadOne(Source, 0, Left);
	}

	FRedisTextSource::FRedisTextSource(std::string InText) noexcept
		: Text(std::move(InText))
	{
	}

	std::string FRedisTextSource::ReadLine(size_t Most)
	{
		const size_t End = Text.find('\n', At);
		if (End == std::string::npos || End - At > Most + 1) // untested (always so): no end is also a line too long, as npos is the largest
		{
			Wrong("a line without an end");
		}
		std::string Line = Text.substr(At, End - At);
		At = End + 1;
		if (Line.ends_with('\r'))
		{
			Line.pop_back();
		}
		return Line;
	}

	std::string FRedisTextSource::ReadBytes(size_t Count)
	{
		if (Text.size() - At < Count)
		{
			Wrong("less than it said");
		}
		At += Count;
		return Text.substr(At - Count, Count);
	}

	class FRedisConnection::FFromConnection final : public IRedisSource
	{
	public:
		explicit FFromConnection(FConnection& InConnection) noexcept
			: Connection(InConnection)
		{
		}
		FFromConnection(const FFromConnection&) = delete;
		FFromConnection& operator=(const FFromConnection&) = delete;
		FFromConnection(FFromConnection&&) = delete;
		FFromConnection& operator=(FFromConnection&&) = delete;
		~FFromConnection() override = default;
		std::string ReadLine(size_t Most) override;
		std::string ReadBytes(size_t Count) override
		{
			return Connection.ReadBytes(Count);
		}

	private:
		FConnection& Connection;
	};

	std::string FRedisConnection::FFromConnection::ReadLine(size_t Most)
	{
		return Connection.ReadLine(Most);
	}

	FRedisConnection::FRedisConnection(const FRedisAddress& Address, std::chrono::milliseconds Patience)
		: Connection(std::make_unique<FConnection>(FServerAddress{.Host = Address.Host, .Port = Address.Port, .Safety = Address.bEncrypted ? ESafety::Tls : ESafety::None, .Certificate = Address.Certificate, .Patience = Patience, .Rule = OperatorsOwnRule()})),
		  Source(std::make_unique<FFromConnection>(*Connection))
	{
		if (!Connection->IsPrivate()) // untested (never so): ReadRedisAddress refuses such an address first; this holds whoever made one by hand
		{
			throw FWireError(ETrouble::ForGood, "Redis on another computer is reached encrypted.");
		}
		if (!Address.Password.empty())
		{
			Send(Address.User.empty() ? std::vector<std::string>{"AUTH", Address.Password} : std::vector<std::string>{"AUTH", Address.User, Address.Password});
			if (const FRedisReply Said = ReadRedisReply(*Source); Said.Kind != FRedisReply::EKind::Text)
			{
				throw FWireError(ETrouble::Login, "Redis does not let Strata in: " + Said.Text);
			}
		}
		if (Address.Database != 0)
		{
			Ask({"SELECT", std::to_string(Address.Database)});
		}
		Connection->KeepOpen();
	}

	FRedisConnection::~FRedisConnection() = default;

	void FRedisConnection::Send(const std::vector<std::string>& Words)
	{
		Connection->Write(RedisCommand(Words));
	}

	FRedisReply FRedisConnection::Ask(const std::vector<std::string>& Words)
	{
		Send(Words);
		FRedisReply Said = ReadRedisReply(*Source);
		if (Said.Kind == FRedisReply::EKind::Problem)
		{
			throw FWireError(ETrouble::ForGood, "Redis refused " + Words.front() + ": " + Said.Text);
		}
		return Said;
	}

	std::optional<FRedisReply> FRedisConnection::Next(std::chrono::milliseconds Most)
	{
		if (!Connection->Wait(Most))
		{
			return std::nullopt;
		}
		return ReadRedisReply(*Source);
	}

} // namespace Strata::Network
