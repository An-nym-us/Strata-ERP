// An open database: the model classes in use, what was worked out for its users, and the connections requests take turns with.
#pragma once

#include "basics/Crypto.h"
#include "models/Declared.h"
#include "models/Registry.h"
#include "records/Connections.h"
#include "records/SharedAccess.h"

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace Strata::Core
{
	struct FEnv;
	class FSharedServices;

	// The services that were asked for. Kept by their declaration, not their name: a newer version of an
	// app has another object behind the same name, and it must not be given the old one.
	struct FServices
	{
		std::map<const FServiceDef*, void*> Made{}; // whose entries go from one to another without asking for memory
		FServices() noexcept(false) = default;      // the map asks for memory
		FServices(const FServices&) = delete;
		FServices& operator=(const FServices&) = delete;
		FServices(FServices&&) = delete;
		FServices& operator=(FServices&&) = delete;
		~FServices();
	};
	// What is left to do with columns once new classes are made: kept by whoever changes the apps, until that is done.
	struct FColumnWork
	{
		std::vector<FMovedColumn> Moved{};     // copied, and waiting for FinishMoves()
		std::vector<FColumnChange> Changing{}; // worked out, and waiting for ChangeColumns()
	};
	// Classes that are made, with what their apps declared in records of the database, and not in use yet.
	struct FMadeClasses
	{
		std::shared_ptr<FRegistry> Registry;
		FGiven Given;
	};
	// Such classes with all that an exchange needs (FDatabase::PrepareToTake); after it, those that were in use before.
	struct FReadyClasses
	{
		std::shared_ptr<FRegistry> Registry;
		FGiven Given{};
		std::set<std::string> Apps{};
		std::set<const FServiceDef*> Services{}; // those they declare
		std::shared_ptr<FServices> Gone;         // gets those nobody declares any more
		FSharedServices* Shared = nullptr;       // who hands them over
	};

	struct FDatabase
	{
		explicit FDatabase(std::unique_ptr<IStore> Store)
			: Connections(std::move(Store))
		{
		}
		FDatabase(const FDatabase&) = delete;
		FDatabase& operator=(const FDatabase&) = delete;
		FDatabase(FDatabase&&) = delete;
		FDatabase& operator=(FDatabase&&) = delete;
		~FDatabase() = default;

		FConnections Connections;
		FSharedAccess Access{};
		std::set<std::string> Installed{"base"};
		std::set<std::string> Off{}; // installed, but switched off by the admin: kept out of the classes
		std::shared_ptr<FRegistry> ModelRegistry{};
		FGiven Given{};       // what those apps declared in records of the database, of which ModelRegistry has all that fits
		FServices Services{}; // guarded by FSharedServices
		// Another server changed the apps, and this one cannot take that up: its classes and rules are not the database's (531).
		std::atomic<bool> bLeftBehind{false};

		// Makes the classes of these apps and works with them. Throws Strata::FError, and goes on with those it had, on failure.
		// Rebuild is for whoever changes the apps of the database: it makes their tables too, and writes the list of them there.
		// Follow is for a server that takes up what another changed: it only reads, and touches neither a table nor the list.
		// The apps are asked what they declare in records, but not when `Kept` says what they had: then an app's own code is not
		// run, as while something is taken back or deleted, and what cannot be read is not taken for gone.
		// `Columns` gets what is left to do with columns, also when this throws.
		void Rebuild(const std::set<std::string>& Want, FColumnWork& Columns, const FGiven* Kept = nullptr);
		void Follow(const std::set<std::string>& Want);
		// After a change of apps that failed: works with these apps again, and with what they had declared. When the database cannot
		// be asked either, as it is why the change failed, or is worked with other classes than `Before` by now, their classes are
		// made from what is known of them here (661). Does not throw for that. `Moved`: the columns the change had copied.
		void GoBack(const std::set<std::string>& Apps, const FGiven& Kept, const FRegistry& Before, const std::vector<FMovedColumn>& Moved);
		// The columns that Rebuild() copied to a new name: once the apps' own steps have run the old ones go, or the new ones,
		// should the older version go on (`bDone` false). When the old ones cannot go now, as another server works on the table,
		// the log says so and the next change of apps, or start, takes them away. So does the first with no app switched off.
		void FinishMoves(const std::vector<FMovedColumn>& Moved, bool bDone);
		// Columns copied by what does not finish them itself: the next change of apps does that first, with `bDone` false.
		void LeaveForNextChange(const std::vector<FMovedColumn>& Moved);
		// Notes in `Store`'s transaction, the one that makes the change of apps lasting, that the columns copied are now in use:
		// what is kept by a field's name (its files, its counters, the messages about it) goes by the new one from then on.
		void NoteMovesDone(IStore& Store, const std::vector<FMovedColumn>& Done) const;
		// In the transaction that makes the change of apps lasting, before anything else of it: the columns whose fields have
		// another type now hold it (FieldNotes.h), and their tables are made what the classes say.
		void ChangeColumns(IStore& Store, const std::vector<FColumnChange>& Changing);

		// Makes the classes of these apps, and what their tables miss, as a part of the transaction that is open in `Around`:
		// lasting with it, or gone with it. Nothing here begins or ends one, and nothing is asked on another connection. The apps
		// are asked what they declare as that transaction sees the records. What only a change of apps does (columns under a new
		// name or of another type, copies it left behind) is refused before anything is touched.
		// The classes are not in use yet: PrepareToTake, the commit, TakeClasses. After a failure, ForgetPlans.
		FMadeClasses MakeClassesWithin(FEnv& Around, const std::set<std::string>& Want);
		// What those classes would be, for a look: made in memory alone, touching no table, and refused for the same reasons.
		// `Plain`: the classes of the apps with nothing declared (MakeRegistry).
		FMadeClasses LookAtClassesWithin(FEnv& Around, const std::shared_ptr<FRegistry>& Plain);
		// The exchange in two halves. The first does all that asks for memory or may fail; the second only exchanges what is
		// ready, and raises the generation of what was worked out for the users. `Ready` has the classes of before then: they
		// are let go of with it, by whoever called, once no lock is held that an app's service could ask for.
		static FReadyClasses PrepareToTake(FMadeClasses Next, const std::set<std::string>& Want);
		void TakeClasses(FReadyClasses& Ready) noexcept;
		// After every exchange and every change that failed: nothing is used again that was worked out or prepared before.
		void ForgetPlans();

		// What the notes of open screens are sealed with (ServerLive.cpp): a secret of the database itself, so that every server
		// of it opens them, whichever key file that server has (606). Asked of the database once.
		const std::string& KeyOfLiveNotes(IStore& Store)
		{
			std::call_once(AskedForLiveNotes, [&]
			{ LiveNotes = Crypto::SealBytes(Store.KeptSecret("live screens"), "the notes of open screens"); });
			return LiveNotes;
		}

		// The apps whose fields may be missing from the classes though they have them: those switched off, and those that could
		// not say what they declare. What is kept for them is in use.
		std::set<std::string> NotAllThere() const
		{
			return NotAllThere(Given);
		}
		// The same with what they declared for classes that are not in use yet.
		std::set<std::string> NotAllThere(const FGiven& Declared) const
		{
			std::set<std::string> Out = Off;
			Out.insert(Declared.Unread.begin(), Declared.Unread.end());
			return Out;
		}

		// Counts the environments that work with it: it is not closed under them.
		void NoteEnvironmentOpened() noexcept
		{
			++OpenEnvironments;
		}
		void NoteEnvironmentClosed() noexcept
		{
			--OpenEnvironments;
		}
		bool HasOpenEnvironments() const noexcept
		{
			return OpenEnvironments > 0;
		}

	private:
		// How classes are made (MakeClasses).
		struct FMaking
		{
			const FGiven* Kept = nullptr;     // what the apps had declared, who are not asked then
			FEnv* Around = nullptr;           // set: within its transaction alone
			const FRegistry* There = nullptr; // classes whose tables are there as they say
			int64_t Number = 0;               // the classes go by it
		};
		// The classes of these apps, with their tables made by `Store`. The one way they are made.
		FMadeClasses MakeClasses(IStore& Store, const std::set<std::string>& Want, FColumnWork& Columns, const FMaking& How);
		// The classes as they were before, without asking the database anything.
		static FMadeClasses ClassesAsBefore(const std::set<std::string>& Apps, const FGiven& Kept, const FRegistry& Before);
		// Both halves of the exchange at once.
		void UseClasses(FMadeClasses Next, const std::set<std::string>& Want);

		std::once_flag AskedForLiveNotes{};
		std::string LiveNotes{};
		std::atomic<int> OpenEnvironments{0};
		std::vector<FMovedColumn> LeftOver{}; // copied by a change that failed, and not taken away yet
		bool bTablesUnsure = false;           // a change failed, and its tables could not be made what the classes say
	};

	// Writes the addresses of the host's functions about records where an app finds them.
	void FillEnvApi(st_host_api& Api) noexcept;
} // namespace Strata::Core
