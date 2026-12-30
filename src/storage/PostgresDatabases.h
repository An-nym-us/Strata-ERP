// The databases of a PostgreSQL server, seen from outside of them: which there are, which are Strata's, and making, copying and
// removing one.
#pragma once
#include <optional>
#include <utility>

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "Strata/sdk/SdkText.h"

namespace Strata::Core
{
	class FPostgresConnection;

	class FPostgresConnection;
	class FWrittenSql;

	struct FKeptDatabase
	{
		std::string Name;
		int64_t Number = 0; // PostgreSQL's own (its oid): another one of the same name has another
		int64_t Size = 0;   // bytes, once AddSizes() asked
		// Its removal was cut off (PostgreSQL stopped in the middle of it): it cannot be opened, only removed.
		bool bHalfRemoved = false;
	};

	// Those that belong to the user of `Settings` (a connection to any database of the server), by name.
	std::vector<FKeptDatabase> ListDatabases(const std::string& Settings);
	// Gives each its size; one gone meanwhile, or half removed, keeps what it had. PostgreSQL looks at every file of a database for it, which
	// takes seconds on a busy computer: only those shown are asked.
	void AddSizes(const std::string& Settings, std::vector<FKeptDatabase>& Some);
	void AddSizes(FPostgresConnection& Connection, std::vector<FKeptDatabase>& Some);
	// Whether Strata keeps its records in the database `Settings` connects to.
	bool IsStrataDatabase(const std::string& Settings);
	// The certificate and its sealed key given on the Settings screen of the database `Settings` connects to, as stored
	// (ir.certificate) in `Schema`; nothing when none was given or Strata keeps no records there.
	std::optional<std::pair<std::string, std::string>> GivenCertificateIn(const std::string& Settings, const std::string& Schema = "public");
	// What a database says of where its files are (ir.config_parameter): the name they are under (database.uuid), those it
	// read them under before (database.files_before), where they all are once brought over (database.files_home), its claim to
	// the name (database.files_claim, src/records/FilePlace.h), what tells the database apart from every other (Store's
	// Fingerprint), which run of PostgreSQL this is (Store's RunningSince), and its name again once it reads nothing under those
	// of before any more, though some files are lost (database.files_apart). Empty texts for what it does not say.
	struct FFilesPlace
	{
		std::string Own, Before, Home, Claim, Fingerprint, Running, Apart;
	};
	// Of the database `Settings` connects to, as stored in `Schema`; nothing when Strata keeps no records there.
	std::optional<FFilesPlace> ReadFilesPlace(const std::string& Settings, const std::string& Schema = "public");
	// What tells a database apart, but for its schema's name, which follows: PostgreSQL's numbers for the server and the
	// database, then a space.
	inline constexpr const char* DatabaseFingerprintSql = "(SELECT system_identifier FROM pg_catalog.pg_control_system())::text || ' ' || "
														  "(SELECT oid FROM pg_catalog.pg_database WHERE datname = current_database())::text || ' ' || ";
	// When PostgreSQL was started, in microseconds since 1970: a copy of the whole server is started by itself.
	inline constexpr const char* DatabaseRunningSql = "(extract(epoch FROM pg_catalog.pg_postmaster_start_time()) * 1000000)::bigint::text";
	// Whether there is a database of this name, whoever it belongs to and whatever its capitals.
	bool IsDatabaseName(const std::string& Settings, const std::string& Name);
	// Whether the user of `Settings` can reach beyond its databases, to the computer PostgreSQL runs on or from it: a
	// superuser, one that may act as a superuser, make roles or replicate, or one given any of PostgreSQL's own roles (pg_...),
	// among them those that start programs, read or write files there, or connect from there to anywhere (S40, 469).
	bool ReachesServerComputer(const std::string& Settings);
	// What lets that user, or anybody through this database, have PostgreSQL connect to other servers or run code outside its own
	// safe languages: "its user is in pg_create_subscription, it has the extension http". Subscriptions, every extension but those
	// known to reach nothing outside, languages that are not trusted, and functions somebody wrote in one. Empty: nothing does.
	std::string WaysToOtherServers(const std::string& Settings);
	// Whether the user of `Settings` owns another database than the one it connects to, or may make some, copy all of them or
	// read or change what is in them. Of both: the user who logs in, whatever role they take on afterwards.
	bool ReachesOtherDatabases(const std::string& Settings);
	// Makes an empty database, or one that is a copy of `Source`, and gives its number. Connections to that one that the user
	// may end are ended first (its own; with a superuser everybody's); FDatabaseBusy when another is left, or somebody
	// connected to it again before the copy began: from then on PostgreSQL lets whoever connects wait.
	int64_t MakeDatabase(const std::string& Settings, const std::string& Name, const std::string& Source = "");
	// What CREATE DATABASE is told so that the new database knows Unicode's capitals, whatever language PostgreSQL was set up
	// with: its own from version 17 on (server_version_num), before that those of ICU, where it was built with that. Nothing where
	// it has neither.
	FWrittenSql CapitalsOfNewDatabase(int64_t Version, bool bHasIcu) noexcept;
	// How long a removal waits for those in the database that PostgreSQL does not let Strata end, unless told otherwise.
	inline constexpr std::chrono::seconds RemovalWaits{10};
	// A database PostgreSQL left as it was, as somebody it does not let Strata send away is in it: who, only the log says.
	struct FDatabaseBusy : FError
	{
		FDatabaseBusy() = delete; // it says what is wrong
		using FError::FError;
		[[nodiscard]] const char* what() const noexcept override;
	};
	// Throws FDatabaseBusy while anybody is connected to the database, or is about to be. Once it did not, only somebody who
	// has the right to connect at that moment can be in it.
	void RefuseWhileUsed(const std::string& Settings, const std::string& Name);
	// PostgreSQL's number (oid) of the database of exactly that name, while there is one: another made later under the same
	// name has another.
	std::optional<int64_t> NumberOfDatabase(const std::string& Settings, const std::string& Name);
	// The name of the database numbered `Number`, while there is one.
	std::optional<std::string> NameOfDatabase(const std::string& Settings, int64_t Number);
	// Removes a database for good, with everything in it; one half removed too. Connections to it are ended as for
	// MakeDatabase's `Source`, again when one came back meanwhile; while one that may not be ended is in it, it asks again
	// for `Patience`, then throws FDatabaseBusy, and it is there whole. With `Number`, only the database
	// that has that number: one made under the name since is left as it is, as is that one under another name, and false
	// said; true when it is gone.
	bool RemoveDatabase(const std::string& Settings, const std::string& Name, std::optional<int64_t> Number = std::nullopt, std::chrono::seconds Patience = RemovalWaits);
	// Gives the database numbered `Number` another name, and refuses when `Name` is not that one's. Nobody may be connected:
	// FDatabaseBusy while somebody is.
	void RenameDatabase(const std::string& Settings, const std::string& Name, const std::string& To, int64_t Number);

} // namespace Strata::Core
