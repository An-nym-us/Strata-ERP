// Listing and deleting what earlier versions of the apps left (KeptData.h).
#include "mounting/KeptData.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "mounting/AppsTurn.h"
#include "mounting/DataThatGoes.h"
#include "mounting/FieldNotes.h"
#include "models/Registry.h"
#include "mounting/Runtime.h"
#include "mounting/DeclaredDigest.h"
#include "records/CurrentClasses.h"
#include "records/Database.h"
#include "records/Environment.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <iterator>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		// How many records hold something in the place of a note, or how many links there are.
		int64_t CountHeld(IStore& Store, const FFieldNote& Note)
		{
			if (Note.Column.empty())
			{
				return Store.CountLinks(Note.Table); // access: none, as below
			}
			FStoreTerm HasValue; // "is not nothing"; of whole records the id is asked, which each has
			HasValue.Column = Note.Column;
			HasValue.OperatorCode = ST_NE;
			return Store.Count(Note.Table, {HasValue}); // access: none, how much is kept is for the administrator who may delete it
		}

		// `Going`: an app that goes, of whose parts none waits for anything any more; "": none does.
		FPlacesInUse PlacesInUse(FEnv& Env, const std::string& Going = {})
		{
			const FDatabase& Database = RequirePointed(Env.OwningDatabase);
			FGiven Given = Database.Given;
			std::erase_if(Given.LeftOut, [&](const FLeftOut& Part) noexcept
			{ return Part.App == Going; });
			return {*Env.ModelRegistry, Env.Store().LoadFieldNotes(), Database.Off, Given}; // access: none, what fields the apps have
		}

		bool IsWithin(const FStoredParts& Parts, const FFieldNote& Note)
		{
			return std::ranges::find(Parts.Tables, Note.Table) != Parts.Tables.end() || std::ranges::find(Parts.Columns, std::pair(Note.Table, Note.Column)) != Parts.Columns.end();
		}
	} // namespace

	std::vector<FFieldNote> KeptThatGo(const std::vector<FFieldNote>& Notes, const std::string& App, const std::vector<std::string>& Tables)
	{
		std::set<std::string> Going(Tables.begin(), Tables.end());
		std::vector<std::string> OwnTablesOf; // how the models begin whose records are a part of those that go: "x_trip."
		for (const FFieldNote& Note : Notes)
		{
			if (Note.bGone && Note.App == App && Note.Field.empty())
			{
				Going.insert(Note.Table); // it goes by this note alone, as nobody has a class for it any more
				OwnTablesOf.push_back(Note.Model + ".");
			}
		}
		std::vector<FFieldNote> Out;
		std::ranges::copy_if(Notes, std::back_inserter(Out), [&](const FFieldNote& Note)
		{
			const bool bLinksThere = Going.contains(Note.Detail); // no other kind has the name of a table there
			const bool bPartOfOne = std::ranges::any_of(OwnTablesOf, [&](const std::string& Start) noexcept
			{ return Note.Model.starts_with(Start); });
			return Note.bGone && (Note.App == App || bLinksThere || bPartOfOne);
		});
		return Out;
	}

	std::vector<std::string> ModelsKept(const FRegistry& Today, const std::vector<FFieldNote>& Kept)
	{
		std::vector<std::string> Out;
		for (const FFieldNote& Note : Kept)
		{
			if (Note.Field.empty() && Today.Get(FindPermanentName(Note.Model)) == nullptr)
			{
				Out.push_back(Note.Model);
			}
		}
		return Out;
	}

	std::vector<Host::FKeptData> CountKept(FEnv& Env, const std::vector<FFieldNote>& Notes, const std::string& App, const std::vector<std::string>& Tables)
	{
		FPlacesInUse InUse = PlacesInUse(Env, App);
		InUse.StopWaitingFor(Tables);
		std::set<std::string> Whole; // the tables whose records are left with all that is in them
		for (const FFieldNote& Note : Notes)
		{
			if (Note.Field.empty() && InUse.UsedBy(Note).empty())
			{
				Whole.insert(Note.Table);
			}
		}
		InUse.StopWaitingFor({Whole.begin(), Whole.end()}); // they go too, and with them what leads into them
		std::vector<Host::FKeptData> Out;
		for (const FFieldNote& Note : Notes)
		{
			if ((!Note.Field.empty() && Whole.contains(Note.Table)) || !InUse.UsedBy(Note).empty())
			{
				continue; // a part of the records that are listed as a whole; or not left at all
			}
			if (const int64_t Count = CountHeld(Env.Store(), Note); Count > 0)
			{
				Out.push_back({.App = Note.App, .Model = Note.Model, .Field = Note.Field, .Description = Note.Label, .Count = Count});
			}
		}
		return Out;
	}

	namespace
	{
		void RequireUnused(const FPlacesInUse& InUse, const std::string& Table, const std::string& Column)
		{
			if (const std::string Who = InUse.UsedBy(Table, Column); !Who.empty())
			{
				throw FError("'" + Table + (Column.empty() ? "" : "." + Column) + "' in the database would be deleted, and is in use by " + Who);
			}
		}

		// A link that stays, in a place that is in use, into a table that goes: refused here, in place of the database, which
		// would not say why.
		void RequireNoLinkInto(const std::vector<std::string>& Tables, const FFieldNote& Staying, const std::string& Who)
		{
			if (std::ranges::find(Tables, Staying.Detail) != Tables.end())
			{
				throw FError("what is kept in '" + Staying.Model + "." + Staying.Field + "' leads to records that would be deleted, and is in use by " + Who);
			}
		}

		// Deletes the files of fields whose places go: without the field nobody would ever see them again. A file names its model
		// and its field and no table. So they stay where a field of that name is there, which has files of its own, and where the
		// field is kept in another table as well: the files may be those of the records there.
		void UnlinkFilesOf(FEnv& Env, const FPlacesInUse& InUse, const std::vector<FFieldNote>& Going, const std::vector<FFieldNote>& Staying)
		{
			const FRecordset Files = Strata::FEnv(&Env.Abi)["ir.attachment"];
			for (const FFieldNote& Note : Going)
			{
				const bool bKeptElsewhere = std::ranges::any_of(Staying, [&](const FFieldNote& Other)
				{ return Other.Model == Note.Model && Other.Field == Note.Field; });
				if (!bKeptElsewhere && !InUse.HasField(Note.Model, Note.Field))
				{
					UnlinkAll(Files, FilesIn(Env.Store(), Note.Model, Note.Table, Note.Column));
				}
			}
		}
	} // namespace

	// review: that this is the only way from a note to DeleteStored, and that InUse leaves nothing out that anybody keeps
	std::string DeletePlaces(FEnv& Env, FStoredParts Parts, const std::vector<FFieldNote>& Going)
	{
		std::string Why;
		FPlacesInUse InUse = PlacesInUse(Env);
		for (const std::string& Table : Parts.Tables)
		{
			RequireUnused(InUse, Table, "");
		}
		for (const auto& [Table, Column] : Parts.Columns)
		{
			RequireUnused(InUse, Table, Column);
		}
		std::vector<FFieldNote> Unused;
		for (size_t Before = Parts.Tables.size() + 1; Before != Parts.Tables.size();) // a link that waits goes with the table it leads into
		{
			Before = Parts.Tables.size();
			InUse.StopWaitingFor(Parts.Tables);
			Unused.clear();
			std::ranges::copy_if(Going, std::back_inserter(Unused), [&](const FFieldNote& Note)
			{ return InUse.UsedBy(Note).empty(); });
			for (const FFieldNote& Note : Unused)
			{
				if ((Note.Column.empty() || Note.Field.empty()) && !IsWithin(Parts, Note))
				{
					Parts.Tables.push_back(Note.Table);
				}
			}
		}
		for (const FFieldNote& Note : Going)
		{
			if (const std::string Who = InUse.UsedBy(Note); !Who.empty())
			{
				RequireNoLinkInto(Parts.Tables, Note, Who);
				Why = Who;
			}
		}
		for (const FFieldNote& Note : Unused)
		{
			Parts.Counters.push_back(CounterNameStart(Note.Table, Note.Column));
			if (!IsWithin(Parts, Note))
			{
				Parts.Columns.emplace_back(Note.Table, Note.Column);
			}
		}
		std::vector<FFieldNote> Staying = Env.Store().LoadFieldNotes(); // access: none, what fields the apps had; no model reaches it
		std::erase_if(Staying, [&](const FFieldNote& Note)
		{ return IsWithin(Parts, Note); });
		UnlinkFilesOf(Env, InUse, Unused, Staying);
		Env.Store().DeleteStored(Parts);
		Env.Store().KeepFieldNotes(Staying); // access: as above
		return Why;
	}

} // namespace Strata::Core

namespace Strata::Host
{

	using namespace Strata::Core;

	namespace
	{
		// The notes of what the app left of one field, or of a whole model when `Field` is "": then with all that is left in its
		// table, its tables of links once there is no such model, and what is left of links to its records. One may be named
		// twice. Throws when nothing is left.
		std::vector<FFieldNote> NotesLeft(Core::FEnv& Env, const std::string& App, const std::string& Model, const std::string& Field)
		{
			const std::vector<FFieldNote> Notes = Env.Store().LoadFieldNotes(); // access: none, as above
			std::vector<FFieldNote> Out;
			std::ranges::copy_if(Notes, std::back_inserter(Out), [&](const FFieldNote& Note)
			{ return Note.bGone && Note.App == App && Note.Model == Model && Note.Field == Field; });
			if (Out.empty())
			{
				throw FError("no earlier version of '" + App + "' left anything of '" + Model + (Field.empty() ? "" : "." + Field) + "'");
			}
			if (!Field.empty())
			{
				return Out;
			}
			const bool bModelThere = PlacesInUse(Env).HasField(Model, "");
			std::vector<std::string> Tables;
			std::ranges::transform(Out, std::back_inserter(Tables), &FFieldNote::Table);
			std::ranges::copy_if(Notes, std::back_inserter(Out), [&](const FFieldNote& Note)
			{ return std::ranges::find(Tables, Note.Table) != Tables.end() || (Note.Model == Model && !bModelThere); });
			std::ranges::copy(KeptThatGo(Notes, "", Tables), std::back_inserter(Out));
			return Out;
		}
	} // namespace

	std::set<std::string> AppsThatKeepData()
	{
		std::set<std::string> Out;
		AskWithCurrentClasses([&Out]
		{
			FRuntime& Runtime = TheRuntime();
			const std::shared_lock<std::shared_mutex> Lock(Runtime.Mutex);
			FDatabase* const Database = Runtime.OpenDatabase();
			if (Database == nullptr)
			{
				return;
			}
			Core::FEnv Env(Database);
			const FPlacesInUse InUse = PlacesInUse(Env);
			for (const FFieldNote& Note : Env.Store().LoadFieldNotes()) // access: none, as above
			{
				if (InUse.UsedBy(Note).empty()) // so what it notes is gone
				{
					Out.insert(Note.App);
				}
			}
		});
		return Out;
	}

	bool WhatIsKept(const std::string& App, std::vector<FKeptData>& Kept, std::string& ErrorText)
	{
		try
		{
			AskWithCurrentClasses([&]
			{
				FRuntime& Runtime = TheRuntime();
				const std::shared_lock<std::shared_mutex> Lock(Runtime.Mutex);
				Core::FEnv Env(&Runtime.OwningDatabase());
				std::vector<FFieldNote> Notes = Env.Store().LoadFieldNotes(); // access: none, as above
				std::erase_if(Notes, [&App](const FFieldNote& Note)
				{ return !Note.bGone || Note.App != App; });
				Kept = CountKept(Env, Notes, {}, {});
			});
			return true;
		}
		catch (const std::exception& Exception)
		{
			ErrorText = Exception.what();
			return false;
		}
	}

	bool DeleteKept(const std::string& App, const std::string& Model, const std::string& Field, std::string& ErrorText)
	{
		try
		{
			FRuntime& Runtime = TheRuntime();
			const std::scoped_lock<std::timed_mutex> Mine(Runtime.ClassesChange);
			FDatabase& Database = Runtime.OwningDatabase();
			const FAppsTurn Turn(Database.Connections); // no other server brings the field back meanwhile
			const std::unique_lock<std::shared_mutex> Lock(Runtime.Mutex);
			RefuseIfOthersChanged(Runtime, Database);
			Core::FEnv Env(&Database); // whatever stops this takes back what was done: an environment that goes does
			const std::vector<FFieldNote> Going = NotesLeft(Env, App, Model, Field);
			if (Field.empty() && !PlacesInUse(Env).HasField(Model, ""))
			{
				DeleteWhatIsAbout(Strata::FEnv(&Env.Abi), *Env.ModelRegistry, {Model});
				EmptyReferences(Env, *Env.ModelRegistry, {Model});
			}
			if (const std::string Who = DeletePlaces(Env, {}, Going); !Who.empty())
			{
				throw FError("what is left of '" + Model + (Field.empty() ? "" : "." + Field) + "' cannot be deleted: its place in the database is in use by " + Who);
			}
			// review: the digest is of what is in use here. Where the records that declare were edited since, the other servers read another
			// set and stay behind until the next change of apps or start; asking anew here could bring back what was just deleted.
			const int64_t Number = Env.Store().NewClassesNumber(FingerprintOf(Database.Given)); // a server that still has the field finds out
			SaveChangeOfApps(Turn, Env, *Database.ModelRegistry, Number);
			Database.Connections.NoteTablesGone();
			return true;
		}
		catch (const std::exception& Exception)
		{
			ErrorText = Exception.what();
			return false;
		}
	}

} // namespace Strata::Host
