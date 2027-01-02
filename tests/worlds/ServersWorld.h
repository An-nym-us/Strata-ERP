// The servers that work with one database (src/swarm), as tests look at their list from outside and play with its clock.
#pragma once

#include "Harness.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresQuery.h"
#include "storage/Store.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Long enough that no computer is so busy that a server seems silent for it, and what a test makes of one that is.
inline constexpr std::chrono::milliseconds AnHour = std::chrono::hours(1);
inline constexpr int TwoHours = 7200;

// Does the work in a transaction of its own on this store, and commits it, as a server does (FSwarm::FInTransaction).
inline void InTransactionOf(Strata::Core::IStore& Store, const std::function<void(Strata::Core::IStore&)>& Work)
{
	Store.Begin();
	try
	{
		Work(Store);
		Store.Commit();
	}
	catch (...)
	{
		Store.Rollback();
		throw;
	}
}

// PostgreSQL's own words on storage written the way FreshSchema writes it, asked by a connection that is none of the storage's:
// DropConnections does not end it.
class FAskedBeside
{
public:
	explicit FAskedBeside(const std::string& Storage)
		: Schema(Storage.substr(9, Storage.find(']') - 9)), Connection(Program().Postgres), List(Connection.QuotedName(Schema) + ".strata_server")
	{
	}
	FAskedBeside(const FAskedBeside&) = delete;
	FAskedBeside& operator=(const FAskedBeside&) = delete;
	FAskedBeside(FAskedBeside&&) = delete;
	FAskedBeside& operator=(FAskedBeside&&) = delete;
	~FAskedBeside() = default;
	// The marks of the servers, in the order they came.
	[[nodiscard]] FStrings Servers()
	{
		return Lines("SELECT mark FROM " + List + " ORDER BY number", {});
	}
	// When a server beat last, in microseconds since 1970, as IStore::ClockMicros says it.
	[[nodiscard]] int64_t LastBeat(const std::string& Mark)
	{
		return std::stoll(Lines("SELECT (extract(epoch FROM last_beat) * 1000000)::bigint FROM " + List + " WHERE mark = $1", Given(Mark)).at(0));
	}
	// Keeps the servers that are there from being taken out until this goes. Others may join meanwhile, and none is ended for it.
	void KeepServers()
	{
		Connection.RunStatement("BEGIN", "keeping the servers");
		(void)Lines("SELECT mark FROM " + List + " FOR UPDATE", {});
	}
	// Whether one of the storage's transactions that has written something, and is not over, keeps a name (IStore::LockKey). A
	// transaction that ended keeps its names for a moment longer: who runs is asked first, so that such a one does not count.
	[[nodiscard]] bool IsNameKeptByOneThatRuns()
	{
		const std::string Running = Lines("SELECT coalesce(string_agg(pid::text, ','), '') FROM pg_stat_activity WHERE application_name = $1 AND backend_xid IS NOT NULL", Given("strata:" + Schema)).at(0);
		return !Lines("SELECT pid FROM pg_locks WHERE locktype = 'advisory' AND granted AND pid = ANY(string_to_array($1, ',')::integer[])", Given(Running)).empty();
	}

private:
	static Strata::Core::FParams Given(const std::string& Text)
	{
		Strata::Core::FParams Out;
		Out.Push(Text);
		return Out;
	}
	FStrings Lines(Strata::Core::FSqlView Question, const Strata::Core::FParams& Params)
	{
		const Strata::Core::FQueryResult Found = Connection.RunPrepared(Question, Params, "asking beside the servers");
		FStrings Out;
		for (int Row = 0; Row < PQntuples(Found.get()); ++Row)
		{
			Out.emplace_back(PQgetvalue(Found.get(), Row, 0));
		}
		return Out;
	}

	std::string Schema;
	Strata::Core::FPostgresConnection Connection;
	Strata::Core::FSql List;
};

// The rows of the servers in memory, in the order they came. `Store` has to be one of the storage's.
inline std::vector<st_id> ServerRows(Strata::Core::IStore& Store)
{
	return Store.Search("strata_server", {}, {});
}

// The marks of the servers of a storage, in the order they came.
inline FStrings ServersListed(const std::string& Storage, Strata::Core::IStore& Store)
{
	if (OnPostgres())
	{
		return FAskedBeside(Storage).Servers();
	}
	FStrings Out;
	for (const auto& Row : Store.Read("strata_server", ServerRows(Store), {"mark"}))
	{
		Out.push_back(Row.at(0).StringValue);
	}
	return Out;
}

// The servers that are there are not taken out while this lives, however long that is; others may join.
class FServersKept
{
public:
	FServersKept(const std::string& Storage, Strata::Core::IStore& Of)
		: InMemory(Of.Connect())
	{
		if (OnPostgres())
		{
			Beside.emplace(Storage);
			Beside->KeepServers();
			return;
		}
		InMemory->Begin();
		InMemory->LockRows("strata_server", ServerRows(*InMemory), false);
	}
	FServersKept(const FServersKept&) = delete;
	FServersKept& operator=(const FServersKept&) = delete;
	FServersKept(FServersKept&&) = delete;
	FServersKept& operator=(FServersKept&&) = delete;
	~FServersKept()
	{
		TakeDown("letting go of the servers", [this]
		{ InMemory->Rollback(); });
	}

private:
	std::unique_ptr<Strata::Core::IStore> InMemory;
	std::optional<FAskedBeside> Beside{};
};

// Makes the last beat of a server so many seconds old, or, below none, one that is still to come.
inline void SetLastBeat(const std::string& Storage, Strata::Core::IStore& Store, const std::string& Mark, int SecondsAgo)
{
	if (OnPostgres())
	{
		RunByHand(Storage, "UPDATE strata_server SET last_beat = clock_timestamp() - make_interval(secs => " + std::to_string(SecondsAgo) + ") WHERE mark = '" + Mark + "'");
		return;
	}
	InTransactionOf(Store, [&](Strata::Core::IStore& Own)
	{
		const std::vector<st_id> Found = Own.Search("strata_server", {Strata::Core::FStoreTerm{.Column = "mark", .OperatorCode = ST_EQ, .Value = Strata::Core::FVal::OfStr(Mark)}}, {});
		Own.Update("strata_server", Found, {{"last_beat", Strata::Core::FVal::OfInt(Own.ClockMicros() - (int64_t{SecondsAgo} * 1000000))}});
	});
}
