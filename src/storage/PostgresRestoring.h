// Bringing back what pg_dump wrote. A backup is SQL that PostgreSQL carries out, whoever wrote it: it runs as a PostgreSQL user
// of its own, which owns nothing but the new database's records and may do nothing anywhere else. What it left is looked
// through before anything of it runs, or is read, as Strata's own user (ROADMAP 513).
#pragma once

#include <string>
#include <vector>

namespace Strata::Core
{
	// Why `User` may not carry out a backup; empty: it may. It may when the user of `Settings` is a member of it, and it is
	// nobody else's: no superuser, with none of the rights of one, a member of nothing, owner of nothing anywhere.
	std::string WhyNotRestoreAs(const std::string& Settings, const std::string& User);
	// Lets `User`, who logs in with `Password` again whatever an earlier backup changed, connect to the new database `Settings`
	// connects to, which nobody else may from then on, and make tables in it, and nothing else.
	void LetRestore(const std::string& Settings, const std::string& User, const std::string& Password);
	// Ends every connection of `User`, whichever database it is to: what it had PostgreSQL do stops at once.
	void EndConnectionsOfUser(const std::string& Settings, const std::string& User);
	// Whether what `User` has PostgreSQL do may write in the log of PostgreSQL itself (RAISE LOG), which nothing here can count
	// or end. Only a superuser can keep it from that, by log_min_messages = 'fatal' for that user, which the user cannot change.
	bool MayFillServerLog(const std::string& Settings, const std::string& User);
	// `User` may not connect to `Databases` any more, is connected nowhere, and has its password again. `Settings` connects to
	// another database of the server. After every restore, also one that failed. Never the user of `Settings` itself.
	void EndRestore(const std::string& Settings, const std::vector<std::string>& Databases, const std::string& User, const std::string& Password);
	// After EndRestore, and once nobody is in the database `Settings` connects to (RefuseWhileUsed): refuses it when it holds
	// anything but tables, indexes, counters and rules as Strata makes them, and gives these to the user of `Settings`. `User`
	// has nothing in it from then on.
	void TakeRestored(const std::string& Settings, const std::string& User);
} // namespace Strata::Core
