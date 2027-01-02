// The turn to change a database's apps, which every server of the database takes as it opens it, installs, upgrades or
// removes an app, and what is said in the server's log about that work.
#pragma once

#include "Strata/sdk/SdkText.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <set>
#include <string>

namespace Strata::Core
{

	struct IStore;
	struct FDatabase;
	struct FEnv;
	class FConnections;
	class FRegistry;
	class FRuntime;
	struct FStoredApps;

	// The turn is another server's, and was waited for as long as FTurnPatience says.
	class FTurnTaken final : public FError
	{
	public:
		FTurnTaken() = delete; // it says what is wrong
		using FError::FError;
		[[nodiscard]] const char* what() const noexcept override;
	};

	// While one lives, its thread waits this long at most for the turn; without one, for as long as it takes, as a server
	// does that opens its database. One that serves keeps its requests waiting meanwhile, and says so instead.
	class FTurnPatience
	{
	public:
		explicit FTurnPatience(std::chrono::milliseconds AtMost) noexcept;
		~FTurnPatience();
		FTurnPatience(const FTurnPatience&) = delete;
		FTurnPatience& operator=(const FTurnPatience&) = delete;
		FTurnPatience(FTurnPatience&&) = delete;
		FTurnPatience& operator=(FTurnPatience&&) = delete;
	};

	// One that comes while another server of the database changes its apps waits, then finds the work done. The turn is a lock
	// of a transaction, which a PgBouncer in transaction mode keeps on one connection of the database for as long as it lasts
	// (a lock of the session would not hold there). It is waited for in short tries, each a transaction of its own, with a fixed
	// pause between them: in between, the waiting server holds no connection of the database, and a small pool is not used up
	// by servers that wait. The one that holds the turn works on a second connection: a PgBouncer gives the database at least
	// two. A server that waits says so in its log after a few seconds, and again now and then, with who holds the turn.
	class FAppsTurn
	{
	public:
		// Throws FTurnTaken when this thread's patience ends first (FTurnPatience).
		explicit FAppsTurn(FConnections& Connections);
		~FAppsTurn();
		FAppsTurn(const FAppsTurn&) = delete;
		FAppsTurn& operator=(const FAppsTurn&) = delete;
		FAppsTurn(FAppsTurn&&) = delete;
		FAppsTurn& operator=(FAppsTurn&&) = delete;

		// Ends the turn, and gives its connection to the database's for the work that follows. `Connections` is those it was
		// taken from, which the caller knows are still there. Without it the turn ends as the connection is closed with this.
		void GiveBack(FConnections& Connections);
		// Throws when the turn was lost with its connection: another server may be changing the apps by now, so what was done in
		// it is not to be made lasting. Asked just before that.
		void RequireHeld() const;

	private:
		uint64_t TablesThen = 0; // before Holder, which sets it as it is taken
		std::unique_ptr<IStore> Holder;
	};

	// Whether the database has other apps installed than this server runs, or one at a newer version: another server changed
	// them since this one took them up.
	bool OtherAppsStored(const FRuntime& Runtime, const FDatabase& Database, const FStoredApps& Stored);
	// What the database says of the apps, held against what this server runs.
	struct FAppsLook
	{
		bool bOther = false;    // it has other apps, another version or another build of one (never with no database open)
		bool bTurnHeld = false; // and a server is changing them now, so that it says something else again in a moment
		std::string WhyNot{};   // and this server cannot take that up as it is: "app 'mail' is at version 2.0 in the database, ..."

		// Whether there is something for FollowStoredApps to do, for which every request has to wait.
		[[nodiscard]] bool CanFollow() const noexcept
		{
			return bOther && !bTurnHeld && WhyNot.empty();
		}
	};
	// Asked on a connection of the pool, so that requests go on meanwhile: only what can be taken up is, alone (537, 479). A
	// library that is missing for it is first looked for in the apps folders.
	FAppsLook LookAtStoredApps();
	// Whether this server runs other apps than the database has and cannot take them up: until it can, nobody is answered from
	// the database, and no job of it is done, with classes and rules that are not the database's (531). Forgotten when the
	// database is closed. With none open nothing is noted, and the answer is no.
	void NoteLeftBehind(bool bLeftBehind);
	bool IsLeftBehind();
	// Throws when the database says otherwise about its apps than this server, which holds the turn and is to change them:
	// another server installed, removed or upgraded one, which this one takes up first (FollowStoredApps), or set one up with
	// another build at this server's version, and this server is started again first.
	void RefuseIfOthersChanged(const FRuntime& Runtime, FDatabase& Database);

	// Makes a change of apps lasting, which was given `Number` in this same transaction, while the turn is held. This server's
	// classes go by that number from the commit on, also for what follows from it at once, as the deleting of files.
	// Where the connection breaks before the database has said whether it is saved, another one is asked: saved, this returns as
	// if nothing had happened, but what was to follow the commit (the deleting of files, the word to open screens) is left out.
	// review: where the commit fails, or nobody can say whether it did, the number it had comes back: then the next look takes up what is there
	void SaveChangeOfApps(const FAppsTurn& Turn, FEnv& Env, FRegistry& Classes, int64_t Number);

	// The name that the server whose turn it is keeps in the database (IStore::LockKey).
	std::string TurnKey(IStore& Store);

	// Writes a line to the server's log, which whoever looks after the server reads.
	void WriteToServerLog(const std::string& Line);
	// "app 'mail'", or "apps 'mail', 'sale'".
	std::string AppsNamed(const std::set<std::string>& Names);
	// "app 'mail' of this server is another build", or "apps 'mail', 'sale' of this server are other builds".
	std::string OtherBuildsHere(const std::set<std::string>& Names);

} // namespace Strata::Core
