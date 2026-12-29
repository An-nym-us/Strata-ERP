// Where a PostgreSQL is, by the settings it is connected to with: whether what passes between it and this program could be read or
// changed on the way (ROADMAP 516). Nothing is connected to here.
#pragma once

#include <string>

namespace Strata::Core
{
	// Splits "postgres:<settings>", "postgres[<schema>]:<settings>" or a postgres:// address into libpq's settings and the schema.
	// False for any other storage. The settings may hold a password: they are never put in an error message.
	bool ParsePostgres(const std::string& Text, std::string& Conninfo, std::string& Schema);

	// Whether such a text says a password.
	bool HoldsPassword(const std::string& Text);

	struct FPostgresReach
	{
		bool bHere = false;     // on this computer, for all that can be told without connecting
		std::string Encryption; // the sslmode the settings say themselves; empty: none
	};
	// Reads libpq's settings as libpq does, its variables (PGHOST, PGHOSTADDR, PGSERVICE) included. Throws an FError, without
	// a word of the settings, when libpq could not read them.
	FPostgresReach ReachOfPostgres(const std::string& Settings);
	// The sslmode a connection with these settings is given when they name none: verify-full to another computer, nothing here.
	// Every connection asks (FPostgresConnection), so that a program that reads no strata.conf is held to the same.
	std::string EncryptionToAdd(const std::string& Settings);
	// What is written after settings that libpq can read, so that they say this sslmode too: "?sslmode=require" after most addresses.
	std::string EncryptionPart(const std::string& Settings, const std::string& Encryption);
} // namespace Strata::Core
