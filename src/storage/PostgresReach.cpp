// Where a PostgreSQL is (PostgresReach.h).
#include "storage/PostgresReach.h"

#include "basics/Text.h"
#include "basics/Values.h"

#include <Strata/Sdk.h>
#include <libpq-fe.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Strata::Core
{
	bool ParsePostgres(const std::string& Text, std::string& Conninfo, std::string& Schema)
	{
		if (Text.starts_with("postgresql://") || Text.starts_with("postgres://"))
		{
			Conninfo = Text;
			return true;
		}
		if (!Text.starts_with("postgres"))
		{
			return false;
		}
		size_t At = 8;
		if (At < Text.size() && Text.at(At) == '[')
		{
			const size_t End = Text.find(']', At);
			if (End == std::string::npos)
			{
				return false;
			}
			Schema = Text.substr(At + 1, End - At - 1);
			At = End + 1;
		}
		if (At >= Text.size() || Text.at(At) != ':')
		{
			return false;
		}
		Conninfo = Text.substr(At + 1);
		return true;
	}

	namespace
	{
		struct FFreeOptions
		{
			void operator()(PQconninfoOption* Options) const noexcept
			{
				PQconninfoFree(Options); // untested: memory given back, which only the sanitizer run on Linux asks for
			}
		};
		using FOptions = std::unique_ptr<PQconninfoOption, FFreeOptions>;

		// What the options say of one setting, which may be nothing (hostaddr=''); none when they do not name it.
		std::optional<std::string> ValueIn(const PQconninfoOption* Options, const std::string& Name)
		{
			for (const PQconninfoOption* One = Options; (One != nullptr) && (One->keyword != nullptr); One = std::next(One))
			{
				if (Name == One->keyword)
				{
					return (One->val != nullptr) ? std::optional<std::string>(One->val) : std::nullopt;
				}
			}
			return std::nullopt; // untested: libpq has every option asked for here
		}

		// A list as libpq reads it: each place counts, an empty one too, and a space is a part of what it stands in.
		std::vector<std::string> PlacesIn(const std::string& List)
		{
			std::vector<std::string> Out(1);
			for (const char Letter : List)
			{
				if (Letter == ',')
				{
					Out.emplace_back();
				}
				else
				{
					Out.back() += Letter;
				}
			}
			return Out;
		}

		// An address or a name that can only be this computer: its own network, or the folder or name of a local socket.
		// review: what is no address of four whole numbers may be looked up as a name (127.1, 127.0.0.999, "localhost."), and
		// whoever answers says where it is.
		bool IsOwnHost(const std::string& Host)
		{
			const auto IsByte = [](const std::string& Part)
			{
				const std::optional<int64_t> Number = WholeNumber(Part);
				return Number && *Number >= 0 && *Number <= 255 && std::to_string(*Number) == Part; // no 01, which some read as octal
			};
			const std::vector<std::string> Parts = Split(Host, '.');
			const bool bOwnNetwork = Parts.size() == 4 && Parts.front() == "127" && std::ranges::all_of(Parts, IsByte);
			return Host.empty() || Lower(Host) == "localhost" || Host == "::1" || Host.starts_with('/') || Host.starts_with('@') || bOwnNetwork;
		}
	} // namespace

	bool HoldsPassword(const std::string& Text)
	{
		std::string Settings;
		std::string Schema;
		return ParsePostgres(Text, Settings, Schema) && !ValueIn(FOptions(PQconninfoParse(Settings.c_str(), nullptr)).get(), "password").value_or("").empty();
	}

	// review: libpq connects to hostaddr where there is one for a place, whatever its host says, and tries each place after the other;
	// a service names a file of settings that is not read here, so one is never taken for this computer, nor is one without a name.
	// A setting that is written counts before the environment's also when nothing stands in it, as it does for libpq.
	FPostgresReach ReachOfPostgres(const std::string& Settings)
	{
		const FOptions Given(PQconninfoParse(Settings.c_str(), nullptr));
		const FOptions Usual(PQconndefaults());
		if (!Given)
		{
			throw FError("PostgreSQL's connection settings cannot be read: they are name=value pairs with a space between them, or a postgresql:// address");
		}
		const auto ValueOf = [&](const char* Name)
		{
			const std::optional<std::string> Own = ValueIn(Given.get(), Name);
			return Own ? Own : ValueIn(Usual.get(), Name);
		};
		std::vector<std::string> Hosts = PlacesIn(ValueOf("host").value_or(""));
		std::vector<std::string> Addresses = PlacesIn(ValueOf("hostaddr").value_or(""));
		Hosts.resize(std::max(Hosts.size(), Addresses.size()));
		for (size_t Index = 0; Index < Addresses.size(); ++Index)
		{
			std::string& Host = Hosts.at(Index);
			Host = Addresses.at(Index).empty() ? Host : Addresses.at(Index);
		}
		return {.bHere = Usual && !ValueOf("service") && std::ranges::all_of(Hosts, IsOwnHost), .Encryption = ValueIn(Given.get(), "sslmode").value_or("")};
	}

	std::string EncryptionToAdd(const std::string& Settings)
	{
		const FPostgresReach Reach = ReachOfPostgres(Settings);
		return Reach.bHere || !Reach.Encryption.empty() ? "" : "verify-full";
	}

	// An address has its settings after a question mark, which may stand in a password as well: libpq itself is asked which way
	// of adding one more it reads.
	std::string EncryptionPart(const std::string& Settings, const std::string& Encryption)
	{
		const std::string Part = "sslmode=" + Encryption;
		for (const char* const Between : {"?", "&", "", " "})
		{
			std::string Added = Settings;
			Added.append(Between).append(Part);
			const FOptions Read(PQconninfoParse(Added.c_str(), nullptr));
			if (ValueIn(Read.get(), "sslmode") == Encryption)
			{
				return Between + Part;
			}
		}
		throw FError("PostgreSQL's connection settings take no sslmode"); // untested: whatever libpq reads it also reads with one of these
	}
} // namespace Strata::Core
