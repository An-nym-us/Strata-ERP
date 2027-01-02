// An open database: the model classes in use, what was worked out for its users, and the connections requests take turns with.
#pragma once

#include "basics/Crypto.h"
#include "models/Declared.h"
#include "models/Registry.h"
#include "records/Connections.h"
#include "records/SharedAccess.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata::Core
{

	// The services that were asked for. Kept by their declaration, not their name: a newer version of an
	// app has another object behind the same name, and it must not be given the old one.
	struct FServices
	{
		std::unordered_map<const FServiceDef*, void*> Made{};
		FServices() noexcept(false) = default; // the map asks for memory
		FServices(const FServices&) = delete;
		FServices& operator=(const FServices&) = delete;
		FServices(FServices&&) = delete;
		FServices& operator=(FServices&&) = delete;
		~FServices();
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
		void Rebuild(const std::set<std::string>& Want, const FGiven* Kept = nullptr);
		void Follow(const std::set<std::string>& Want);
		// After a change of apps that failed: works with these apps again, and with what they had declared. When the database cannot
		// be asked either, as it is why the change failed, their classes are made from what is known of them here (661). Does not throw for that.
		void GoBack(const std::set<std::string>& Apps, const FGiven& Kept, const FRegistry& Before);
		// The columns that Rebuild() copied to a new name: once the apps' own steps have run the old ones go, or the new ones,
		// should the older version go on (`bDone` false). When the old ones cannot go now, as another server works on the table,
		// the log says so and the next change of apps, or start, takes them away. So does the first with no app switched off.
		void FinishMoves(bool bDone);
		// Notes in `Store`'s transaction, the one that makes the change of apps lasting, that the columns copied are now in use:
		// what is kept by a field's name (its files, its counters, the messages about it) goes by the new one from then on.
		void NoteMovesDone(IStore& Store) const
		{
			NoteMovesDone(Store, Moved);
		}

		// In the transaction that makes the change of apps lasting, before anything else of it: the columns whose fields have
		// another type now hold it (FieldNotes.h), and their tables are made what the classes say.
		void ChangeColumns(IStore& Store);
		// In that transaction, once the apps' own steps have run: refuses it when a field no longer takes what some record
		// holds; and notes the fields there are now.
		void RequireValuesFit(IStore& Store) const;
		void RenewFieldNotes(IStore& Store) const;
		// The table and column of every field the database had before this change of apps, under the names they have now as well.
		[[nodiscard]] std::set<std::pair<std::string, std::string>> PlacesKnown(IStore& Store) const;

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
			std::set<std::string> Out = Off;
			Out.insert(Given.Unread.begin(), Given.Unread.end());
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
		void NoteMovesDone(IStore& Store, const std::vector<FMovedColumn>& Done) const;
		struct FMadeClasses
		{
			std::shared_ptr<FRegistry> Registry;
			FGiven Given;
		};
		// The classes of these apps, with their tables made; and their taking the place of the ones there are.
		FMadeClasses MakeClasses(const std::set<std::string>& Want, const FGiven* Kept);
		// The classes as they were before, without asking the database anything.
		static FMadeClasses ClassesAsBefore(const std::set<std::string>& Apps, const FGiven& Kept, const FRegistry& Before);
		void UseClasses(FMadeClasses Next, const std::set<std::string>& Want);
		// Takes away the database-wide services no installed app declares any more: an app that comes back, or whose install
		// failed, starts with a new one, not with what the last one remembered. They are freed with `Before`, the registry
		// environments still open began under (270).
		void FreeServicesGone(FRegistry* Before);

		std::once_flag AskedForLiveNotes{};
		std::string LiveNotes{};
		std::atomic<int> OpenEnvironments{0};
		std::vector<FMovedColumn> Moved{};     // copied, and waiting for FinishMoves()
		std::vector<FColumnChange> Changing{}; // worked out, and waiting for ChangeColumns()
	};

	// Writes the addresses of the host's functions about records where an app finds them.
	void FillEnvApi(st_host_api& Api) noexcept;
} // namespace Strata::Core
